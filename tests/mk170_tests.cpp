#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <array>
#include <cstring>
#include <memory>

#include "audiovisualizer.h"
#include "backend.h"
#include "cli.h"
#include "hidtransport.h"
#include "layoutmonitor.h"
#include "marquee.h"
#include "protocol.h"
#include "theme.h"
#include "translator.h"
#include "trayicon.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakeHidTransport final : public mk170::HidTransport {
public:
    mk170::DeviceStatus probeStatus = mk170::DeviceStatus::Connected;
    QByteArray configMem = QByteArray(256, '\0');
    QByteArray keymapMem = mk170::encodeKeymap(mk170::defaultKeymap());
    QByteArray customRgbMem = QByteArray(mk170::kCustomGroupCount * 512, '\0');
    int beginCalls = 0;
    int endCalls = 0;
    int writeConfigCalls = 0;
    int writeKeymapCalls = 0;
    int writeCustomCalls = 0;
    bool opened = false;

    FakeHidTransport() {
        mk170::KeyboardConfig def;
        def.profileIndex = 0;
        def.lightMode = 6; // Static
        def.brightness = 3;
        def.speed = 4;
        def.multicolor = false;
        def.color = QColor(255, 64, 32);
        def.pollingRate = 1; // 500 Hz
        def.nkro = true;
        const auto enc = mk170::encodeProfile(def);
        std::memcpy(configMem.data(), enc.data(), enc.size());
    }

    mk170::DeviceProbeResult probeAndOpen() override {
        mk170::DeviceProbeResult res;
        res.status = probeStatus;
        res.path = QStringLiteral("/dev/hidraw-fake");
        opened = (probeStatus == mk170::DeviceStatus::Connected);
        if (probeStatus == mk170::DeviceStatus::PermissionDenied)
            res.detail = QStringLiteral("permission denied");
        return res;
    }

    void close() override { opened = false; }
    bool isOpen() const override { return opened; }
    QString devicePath() const override { return QStringLiteral("/dev/hidraw-fake"); }

    bool exchange(const std::array<uint8_t, mk170::kPacketSize> &req,
                  std::array<uint8_t, mk170::kPacketSize> *resp,
                  int) override {
        if (!mk170::verifyChecksum(req.data(), mk170::kPacketSize))
            return false;
        if (req[0] != mk170::kReportId)
            return false;

        const auto cmd = static_cast<mk170::Cmd>(req[3]);
        const uint8_t len = req[4];
        const uint16_t addr = static_cast<uint16_t>(req[5] | (req[6] << 8));

        if (resp) {
            resp->fill(0);
            (*resp)[0] = mk170::kReportId;
            (*resp)[3] = req[3];
            (*resp)[4] = req[4];
            (*resp)[5] = req[5];
            (*resp)[6] = req[6];
        }

        switch (cmd) {
        case mk170::Cmd::Begin:
            ++beginCalls;
            break;
        case mk170::Cmd::End:
            ++endCalls;
            break;
        case mk170::Cmd::GetInfoBlock:
            if (resp && len >= 10) {
                (*resp)[8] = 0xaa;
                (*resp)[9] = 0x55;
                (*resp)[8 + 8] = 2;
                (*resp)[8 + 9] = 0;
            }
            break;
        case mk170::Cmd::ReadCustomRgb:
            if (resp && addr + len <= customRgbMem.size())
                std::memcpy(resp->data() + 8, customRgbMem.constData() + addr, len);
            break;
        case mk170::Cmd::ReadConfig:
            if (resp && addr + len <= configMem.size())
                std::memcpy(resp->data() + 8, configMem.constData() + addr, len);
            break;
        case mk170::Cmd::WriteConfig:
            ++writeConfigCalls;
            if (addr + len <= configMem.size())
                std::memcpy(configMem.data() + addr, req.data() + 8, len);
            break;
        case mk170::Cmd::ReadKeymap:
            if (resp && addr + len <= keymapMem.size())
                std::memcpy(resp->data() + 8, keymapMem.constData() + addr, len);
            break;
        case mk170::Cmd::WriteKeymap:
            ++writeKeymapCalls;
            if (addr + len <= keymapMem.size())
                std::memcpy(keymapMem.data() + addr, req.data() + 8, len);
            break;
        case mk170::Cmd::WriteCustomRgb:
            ++writeCustomCalls;
            if (addr + len <= customRgbMem.size())
                std::memcpy(customRgbMem.data() + addr, req.data() + 8, len);
            break;
        default:
            break;
        }
        return true;
    }
};

} // namespace

class MK170Tests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void packetFramingAndChecksum() {
        const uint8_t payload[] = {0x11, 0x22, 0x33};
        const auto pkt = mk170::buildPacket(mk170::Cmd::WriteConfig, 3, 0x0042, 0, payload);
        QCOMPARE(pkt[0], mk170::kReportId);
        QCOMPARE(pkt[3], static_cast<uint8_t>(mk170::Cmd::WriteConfig));
        QCOMPARE(pkt[4], uint8_t(3));
        QCOMPARE(pkt[5], uint8_t(0x42));
        QCOMPARE(pkt[6], uint8_t(0x00));
        QCOMPARE(pkt[8], uint8_t(0x11));
        QCOMPARE(pkt[9], uint8_t(0x22));
        QCOMPARE(pkt[10], uint8_t(0x33));
        QVERIFY(mk170::verifyChecksum(pkt.data()));

        auto corrupted = pkt;
        corrupted[8] ^= 0x01;
        QVERIFY(!mk170::verifyChecksum(corrupted.data()));
    }

    void profileRoundTripAndSpeedInversion() {
        mk170::KeyboardConfig cfg;
        cfg.profileIndex = 2;
        cfg.lightMode = 5;
        cfg.brightness = 3;
        cfg.speed = 1; // Wire byte must be 4 - 1 = 3.
        cfg.multicolor = false;
        cfg.color = QColor(12, 34, 56);
        cfg.nkro = false;
        cfg.pollingRate = 2;
        cfg.wasdSwap = true;
        cfg.winLock = true;

        const auto encoded = mk170::encodeProfile(cfg);
        QCOMPARE(encoded[0], uint8_t(2));
        QCOMPARE(encoded[1], uint8_t(5));
        QCOMPARE(encoded[2], uint8_t(3));
        QCOMPARE(encoded[3], uint8_t(3));
        QCOMPARE(encoded[5], uint8_t(0));
        QCOMPARE(encoded[6], uint8_t(12));
        QCOMPARE(encoded[7], uint8_t(34));
        QCOMPARE(encoded[8], uint8_t(56));
        QCOMPARE(encoded[19], uint8_t(0));
        QCOMPARE(encoded[20], uint8_t(2));
        QCOMPARE(encoded[21], uint8_t(1));
        QCOMPARE(encoded[22], uint8_t(1));

        mk170::KeyboardConfig decoded;
        QVERIFY(mk170::decodeProfile(encoded.data(), static_cast<int>(encoded.size()), decoded));
        QCOMPARE(decoded, cfg);
    }

    void keymapAndCustomRgbRoundTrip() {
        QCOMPARE(mk170::keyDefinitions().size(), 97);
        auto km = mk170::defaultKeymap();
        QCOMPARE(km[0], 0x00200029u); // Esc
        km[0] = 0x00200004u; // Remap Esc -> A
        const QByteArray rawKm = mk170::encodeKeymap(km);
        QCOMPARE(rawKm.size(), mk170::kKeymapByteSize);
        QCOMPARE(static_cast<uint8_t>(rawKm[0]), uint8_t(0x20));
        QCOMPARE(static_cast<uint8_t>(rawKm[1]), uint8_t(0x00));
        QCOMPARE(static_cast<uint8_t>(rawKm[2]), uint8_t(0x04));
        QCOMPARE(mk170::decodeKeymap(rawKm)[0], 0x00200004u);

        auto rgb = mk170::defaultCustomRgb();
        rgb[0] = QColor(255, 10, 20);
        const QByteArray rawRgb = mk170::encodeCustomRgb(rgb);
        QCOMPARE(rawRgb.size(), mk170::kCustomRgbByteSize);
        QCOMPARE(mk170::decodeCustomRgb(rawRgb)[0], QColor(255, 10, 20));
    }

    void volumeOsdAndMarqueeRender() {
        const QVector<QColor> base(mk170::kKeyMatrixCount, QColor(0, 0, 80));

        // 50% volume lights keys 1..5 brightly and keeps 6..0 dim.
        const auto osd50 = mk170::renderVolumeOsdFrame(base, 50, false, 0.0);
        int key1 = -1, key5 = -1, key6 = -1, key0 = -1;
        for (const auto &k : mk170::keyDefinitions()) {
            if (qstrcmp(k.fullName, "1") == 0) key1 = k.index;
            if (qstrcmp(k.fullName, "5") == 0) key5 = k.index;
            if (qstrcmp(k.fullName, "6") == 0) key6 = k.index;
            if (qstrcmp(k.fullName, "0") == 0) key0 = k.index;
        }
        QVERIFY(key1 >= 0 && key5 >= 0 && key6 >= 0 && key0 >= 0);
        QVERIFY(osd50[key1].green() > 150);
        QVERIFY(osd50[key5].green() > 150);
        QVERIFY(osd50[key6].red() < 40 && osd50[key6].green() < 40);
        QVERIFY(osd50[key0].red() < 40 && osd50[key0].green() < 40);

        // Muted renders red on 1..0.
        const auto osdMute = mk170::renderVolumeOsdFrame(base, 80, true, 0.5);
        QVERIFY(osdMute[key1].red() > 50 && osdMute[key1].green() == 0);
        QVERIFY(osdMute[key0].red() > 50 && osdMute[key0].green() == 0);

        // Marquee renders lit pixels for both Latin and Ukrainian Cyrillic text (3x5 compact font).
        QVERIFY(mk170::marqueeWidth(QStringLiteral("HI")) == 10);
        const auto mLatin = mk170::renderMarqueeFrame(QStringLiteral("HI"), 0, base, QColor(255, 0, 255), false, 0.0);
        int litLatin = 0;
        for (const auto &c : mLatin)
            if (c.red() > 200 && c.blue() > 200) ++litLatin;
        QVERIFY(litLatin > 5);

        const auto mUkr = mk170::renderMarqueeFrame(QStringLiteral("ПРИВІТ"), 0, base, QColor(0, 255, 255), false, 0.0);
        int litUkr = 0;
        for (const auto &c : mUkr)
            if (c.green() > 200 && c.blue() > 200) ++litUkr;
        QVERIFY(litUkr > 5);
    }

    void layoutFlagColors() {
        QCOMPARE(LayoutMonitor::classifyLayout(QStringLiteral("Ukrainian")), QString("uk"));
        QCOMPARE(LayoutMonitor::classifyLayout(QStringLiteral("English (US)")), QString("en"));

        int f1 = -1, f2 = -1, f3 = -1;
        for (const auto &k : mk170::keyDefinitions()) {
            if (qstrcmp(k.fullName, "F1") == 0) f1 = k.index;
            if (qstrcmp(k.fullName, "F2") == 0) f2 = k.index;
            if (qstrcmp(k.fullName, "F3") == 0) f3 = k.index;
        }
        QVERIFY(f1 >= 0 && f2 >= 0 && f3 >= 0);

        QVector<QColor> frame(mk170::kKeyMatrixCount, QColor(10, 10, 10));
        LayoutMonitor::applyFlagOverlay(frame, QStringLiteral("uk"));
        QCOMPARE(frame[f1], QColor(0, 87, 255));   // blue
        QCOMPARE(frame[f2], QColor(255, 215, 0));  // yellow
        QCOMPARE(frame[f3], QColor(0, 0, 0));      // off

        LayoutMonitor::applyFlagOverlay(frame, QStringLiteral("en"));
        QCOMPARE(frame[f1], QColor(255, 24, 38));  // red
        QCOMPARE(frame[f2], QColor(255, 255, 255));// white
        QCOMPARE(frame[f3], QColor(0, 68, 255));   // blue
    }

    void backendSyncsAndWritesViaTransport() {
        QTemporaryDir dir;
        auto fake = std::make_unique<FakeHidTransport>();
        auto *fakePtr = fake.get();
        Backend backend(std::move(fake), dir.filePath("profiles.json"));

        QVERIFY(backend.connected());
        QCOMPARE(backend.firmwareVersion(), QString("2.0"));
        QCOMPARE(backend.lightMode(), 6);
        QCOMPARE(backend.brightness(), 3);
        QCOMPARE(backend.pollingRate(), 1);
        QVERIFY(!backend.dirty());

        backend.setLightMode(20);
        backend.paintKeyWithColor(0, QColor(255, 0, 0));
        backend.assignKey(0, 0x00200004u);
        backend.setWinLock(true);
        QVERIFY(backend.dirty());
        QCOMPARE(backend.modifiedKeyCount(), 1);

        backend.applyToKeyboard();
        QVERIFY(!backend.dirty());
        QVERIFY(fakePtr->writeCustomCalls > 0);
        QVERIFY(fakePtr->writeKeymapCalls > 0);
        QVERIFY(fakePtr->writeConfigCalls > 0);
        QVERIFY(QFile::exists(dir.filePath("profiles.json")));
    }

    void backendReportsPermissionDeniedExplicitly() {
        QTemporaryDir dir;
        auto fake = std::make_unique<FakeHidTransport>();
        fake->probeStatus = mk170::DeviceStatus::PermissionDenied;
        Backend backend(std::move(fake), dir.filePath("profiles.json"));

        QVERIFY(!backend.connected());
        QVERIFY(backend.permissionDenied());
        QCOMPARE(backend.statusCode(), QString("permission_denied"));
        QVERIFY(backend.lastMessageError());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        hyprland->write("configreloaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "uk\n"));
        QVERIFY(write(dir.path() + "/uk.json", R"({"Lighting": "Підсвітка"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("uk"));
        QCOMPARE(translator.translate("Main", "Lighting"), QString("Підсвітка"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined())
                    problems << where + "not in en.json";
                else if (!it.value().isString() || it.value().toString().isEmpty())
                    problems << where + "needs a translation";
                else if (placeholders(it.value().toString()) != placeholders(it.key()))
                    problems << where + "has other placeholders than the English";
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        auto fake = std::make_unique<FakeHidTransport>();
        Backend backend(std::move(fake), dir.filePath("profiles.json"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("trayAvailable", true);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *apply = item(window->contentItem(), "applyButton");
        QVERIFY(apply);
        QCOMPARE(apply->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Switch tabs via keyboard shortcuts 2, 3, 4, 1.
        QTest::keyClick(window, '2');
        QCOMPARE(window->property("activeTab").toInt(), 1);
        QTest::keyClick(window, '3');
        QCOMPARE(window->property("activeTab").toInt(), 2);
        QTest::keyClick(window, '4');
        QCOMPARE(window->property("activeTab").toInt(), 3);
        QTest::keyClick(window, '1');
        QCOMPARE(window->property("activeTab").toInt(), 0);

        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Verify every QML-callable setter is actually invokable via the meta-object (regression test).
        const QStringList setters = {
            "setProfileIndex", "setLightMode", "setBrightness", "setSpeed",
            "setDirection", "setMulticolor", "setColor", "setNkro",
            "setPollingRate", "setWasdSwap", "setWinLock", "setCustomGroup",
            "setPaintColor", "setSelectedKey",
            "setScreensaverEnabled", "setScreensaverTimeout", "setScreensaverProfile",
            "setActiveWorkProfile", "setCloseToTray", "setAutostartEnabled",
            "setLiveAnimPreset", "setLiveAnimRunning", "toggleScreensaverPreview",
            "setVolumeOsdEnabled", "setMarqueeText", "setMarqueeRainbow", "previewVolumeOsd",
            "setLayoutFlagEnabled",
            "setMusicMode", "setMusicRunning", "setMusicSensitivity", "setMusicIntensity", "setMusicColorMode", "setMusicColor"
        };
        for (const QString &name : setters) {
            bool found = false;
            const auto *mo = backend.metaObject();
            for (int i = 0; i < mo->methodCount(); ++i) {
                if (mo->method(i).name() == name.toLatin1()) {
                    found = true;
                    break;
                }
            }
            QVERIFY2(found, qPrintable("Missing Q_INVOKABLE on Backend::" + name));
        }

        // Exercise switching profile and lighting mode from QML context directly.
        QMetaObject::invokeMethod(&backend, "setProfileIndex", Q_ARG(int, 1));
        QCOMPARE(backend.profileIndex(), 1);
        QMetaObject::invokeMethod(&backend, "setLightMode", Q_ARG(int, 5));
        QCOMPARE(backend.lightMode(), 5);

        // Regression: normal close hides to tray when closeToTray is true, while tray Quit
        // sets win.quitting = true and must be accepted even when dirty & closeToTray are set.
        backend.setCloseToTray(true);
        QVERIFY(backend.dirty());
        QVERIFY(window->isVisible());
        QVERIFY(!window->close());
        QVERIFY(!window->isVisible());

        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->setProperty("quitting", true);
        QVERIFY(window->close());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void trayMenuQuitAndTrayFlag() {
        // Regression: --tray must be handed off to the GUI instead of failing CLI parsing.
        char prog[] = "mk170";
        char flag[] = "--tray";
        char *argv[] = {prog, flag};
        QCOMPARE(mk170::maybeRunCli(2, argv), -1);

        TrayMenu menu;
        QSignalSpy quitSpy(&menu, &TrayMenu::quitRequested);
        menu.Event(4, QStringLiteral("clicked"), QDBusVariant(), 0);
        QCOMPARE(quitSpy.count(), 1);
    }

    void startInTrayKeepsWindowHidden() {
        // Regression: --tray must keep the window hidden even before StatusNotifierWatcher appears.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        Theme theme(dir.path());
        auto fake = std::make_unique<FakeHidTransport>();
        Backend backend(std::move(fake), dir.filePath("profiles.json"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("trayAvailable", false);
        engine.rootContext()->setContextProperty("startInTray", true);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(!window->isVisible());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void audioVisualizerFftAndModes() {
        // Feed a 100 Hz bass sine wave at 48 kHz and confirm low bands dominate high bands.
        AudioVisualizer viz;
        QByteArray pcm;
        pcm.resize(AudioVisualizer::kFftSize * 2);
        auto *dst = reinterpret_cast<int16_t *>(pcm.data());
        constexpr double twoPi = 6.283185307179586;
        for (int i = 0; i < AudioVisualizer::kFftSize; ++i)
            dst[i] = static_cast<int16_t>(16000.0 * std::sin(twoPi * 100.0 * i / AudioVisualizer::kSampleRate));
        viz.processPcmChunk(pcm, 1.0f);

        const auto &bands = viz.bands();
        QCOMPARE(bands.size(), AudioVisualizer::kBandCount);
        QVERIFY(viz.bass() > 0.3f);
        QVERIFY(viz.energy() > 0.1f);
        QVERIFY(bands[1] > bands[14] * 2.0f);

        // Advance visuals so beat ripples and scrolling wave history populate.
        for (int i = 0; i < 6; ++i)
            viz.advanceVisuals();
        QVERIFY(!viz.ripples().isEmpty());

        // Ensure all 7 modes and all 3 color modes render full 128-slot frames with lit keys.
        const QColor pick(255, 40, 120);
        for (int mode = 0; mode < AudioVisualizer::kModeCount; ++mode) {
            for (int cm = 0; cm < 3; ++cm) {
                const auto frame = AudioVisualizer::renderFrame(
                    mode, bands, viz.energy(), viz.bass(),
                    viz.ripples(), viz.waveHistory(), viz.hueHistory(),
                    cm, pick, 0.5, 1.0f);
                QCOMPARE(frame.size(), mk170::kKeyMatrixCount);
                int lit = 0;
                for (const auto &c : frame)
                    if (c.red() > 15 || c.green() > 15 || c.blue() > 15)
                        ++lit;
                QVERIFY2(lit > 3, qPrintable(QString("Mode %1 cm %2 lit too few keys: %3").arg(mode).arg(cm).arg(lit)));
            }
        }
    }
};

QTEST_MAIN(MK170Tests)
#include "mk170_tests.moc"
