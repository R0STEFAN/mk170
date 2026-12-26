#include "layoutmonitor.h"
#include "protocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <cstring>

LayoutMonitor::LayoutMonitor(QObject *parent) : QObject(parent) {
    if (QStandardPaths::findExecutable(QStringLiteral("hyprctl")).isEmpty())
        return;
    if (qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
        return;

    m_available = true;
    queryInitialLayout();
    connectEventSocket();
}

LayoutMonitor::~LayoutMonitor() {
    if (m_query) {
        m_query->kill();
        m_query->waitForFinished(300);
    }
}

QString LayoutMonitor::classifyLayout(const QString &keymap) {
    const QString k = keymap.toLower();
    if (k.contains(QLatin1String("ukrain")) || k == QLatin1String("ua")
        || k.contains(QStringLiteral("укра"))) {
        return QStringLiteral("uk");
    }
    if (k.contains(QLatin1String("english")) || k == QLatin1String("us")
        || k.contains(QLatin1String("us)")) || k.contains(QLatin1String("gb"))) {
        return QStringLiteral("en");
    }
    return QStringLiteral("other");
}

void LayoutMonitor::applyFlagOverlay(QVector<QColor> &frame, const QString &languageCode) {
    if (frame.size() < mk170::kKeyMatrixCount)
        frame.resize(mk170::kKeyMatrixCount);

    QColor f1(0, 200, 255);
    QColor f2(255, 255, 255);
    QColor f3(0, 200, 255);

    if (languageCode == QLatin1String("uk")) {
        // Ukrainian flag: only F1 (blue) and F2 (yellow), F3 turned off.
        f1 = QColor(0, 87, 255);
        f2 = QColor(255, 215, 0);
        f3 = QColor(0, 0, 0);
    } else if (languageCode == QLatin1String("en")) {
        // English flag: red, white, blue across F1..F3.
        f1 = QColor(255, 24, 38);
        f2 = QColor(255, 255, 255);
        f3 = QColor(0, 68, 255);
    }

    for (const auto &k : mk170::keyDefinitions()) {
        if (std::strcmp(k.fullName, "F1") == 0)
            frame[k.index] = f1;
        else if (std::strcmp(k.fullName, "F2") == 0)
            frame[k.index] = f2;
        else if (std::strcmp(k.fullName, "F3") == 0)
            frame[k.index] = f3;
    }
}

void LayoutMonitor::queryInitialLayout() {
    m_query = new QProcess(this);
    connect(m_query, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &LayoutMonitor::handleQueryFinished);
    m_query->start(QStringLiteral("hyprctl"), QStringList{QStringLiteral("devices"), QStringLiteral("-j")});
}

void LayoutMonitor::handleQueryFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    if (exitStatus != QProcess::NormalExit || exitCode != 0)
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(m_query->readAllStandardOutput());
    if (!doc.isObject())
        return;

    const QJsonArray kbs = doc.object().value(QStringLiteral("keyboards")).toArray();
    QString evisionMap;
    QString mainMap;
    for (const QJsonValue &v : kbs) {
        const QJsonObject kb = v.toObject();
        const QString name = kb.value(QStringLiteral("name")).toString();
        const QString map = kb.value(QStringLiteral("active_keymap")).toString();
        if (kb.value(QStringLiteral("main")).toBool()) {
            m_mainKeyboardName = name;
            mainMap = map;
        }
        if (name == QLatin1String("evision-rgb-keyboard"))
            evisionMap = map;
    }
    if (!mainMap.isEmpty())
        setKeymap(mainMap);
    else if (!evisionMap.isEmpty())
        setKeymap(evisionMap);
}

void LayoutMonitor::connectEventSocket() {
    const QString sig = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString path = runtime + QStringLiteral("/hypr/") + sig + QStringLiteral("/.socket2.sock");

    m_socket = new QLocalSocket(this);
    connect(m_socket, &QLocalSocket::readyRead, this, &LayoutMonitor::handleSocketData);
    m_socket->connectToServer(path);
}

void LayoutMonitor::handleSocketData() {
    m_buffer.append(m_socket->readAll());
    while (true) {
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl < 0)
            break;
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);

        if (!line.startsWith("activelayout>>"))
            continue;
        const QString payload = QString::fromUtf8(line.mid(14));
        const qsizetype comma = payload.indexOf(',');
        if (comma < 0)
            continue;
        const QString kbName = payload.left(comma);
        const QString keymap = payload.mid(comma + 1).trimmed();

        if (m_mainKeyboardName.isEmpty()
                ? kbName == QLatin1String("evision-rgb-keyboard")
                : kbName == m_mainKeyboardName) {
            setKeymap(keymap);
        }
    }
}

void LayoutMonitor::setKeymap(const QString &keymap) {
    if (keymap.isEmpty())
        return;
    const QString code = classifyLayout(keymap);
    if (m_activeKeymap == keymap && m_languageCode == code)
        return;
    m_activeKeymap = keymap;
    m_languageCode = code;
    emit layoutChanged(m_languageCode, m_activeKeymap);
}
