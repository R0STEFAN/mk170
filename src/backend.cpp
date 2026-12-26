#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

Backend::Backend(std::unique_ptr<mk170::HidTransport> transport,
                 const QString &configPath,
                 QObject *parent)
    : QObject(parent),
      m_transport(transport ? std::move(transport) : std::make_unique<mk170::RealHidTransport>()),
      m_configPath(configPath.isEmpty() ? defaultConfigPath() : configPath) {
    for (int i = 0; i < mk170::kProfileCount; ++i) {
        m_profiles[i].profileIndex = i;
        m_savedProfiles[i].profileIndex = i;
    }
    // Give empty software profiles distinct starter presets (Wave / Cloud).
    m_profiles[1].lightMode = 1;
    m_profiles[1].multicolor = true;
    m_savedProfiles[1] = m_profiles[1];
    m_profiles[2].lightMode = 2;
    m_profiles[2].multicolor = true;
    m_savedProfiles[2] = m_profiles[2];
    m_current = m_profiles[0];

    for (int g = 0; g < mk170::kCustomGroupCount; ++g) {
        m_customColors[g] = mk170::defaultCustomRgb();
        m_savedCustomColors[g] = m_customColors[g];
    }
    m_keymap = mk170::defaultKeymap();
    m_savedKeymap = m_keymap;

    loadLocalPresets();
    refreshDevice();
}

Backend::~Backend() = default;

QString Backend::defaultConfigPath() const {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return base + QStringLiteral("/mk170/profiles.json");
}

QString Backend::statusCode() const {
    switch (m_status) {
    case mk170::DeviceStatus::Connected:
        return QStringLiteral("connected");
    case mk170::DeviceStatus::PermissionDenied:
        return QStringLiteral("permission_denied");
    case mk170::DeviceStatus::IoError:
        return QStringLiteral("io_error");
    case mk170::DeviceStatus::NotFound:
    default:
        return QStringLiteral("not_found");
    }
}

QString Backend::udevInstallCommand() const {
    return QStringLiteral(
        "echo 'KERNEL==\"hidraw*\", ATTRS{idVendor}==\"320f\", ATTRS{idProduct}==\"505b\", "
        "MODE=\"0660\", TAG+=\"uaccess\"' | sudo tee /etc/udev/rules.d/70-evision-mk170.rules "
        "&& sudo udevadm control --reload-rules && sudo udevadm trigger --action=change --subsystem-match=hidraw");
}

bool Backend::dirty() const {
    if (m_current != m_savedProfiles[m_current.profileIndex])
        return true;
    for (int g = 0; g < mk170::kCustomGroupCount; ++g) {
        if (m_customColors[g] != m_savedCustomColors[g])
            return true;
    }
    if (m_keymap != m_savedKeymap)
        return true;
    return false;
}

void Backend::setMessage(const QString &msg, bool isError) {
    if (m_lastMessage == msg && m_lastMessageError == isError)
        return;
    m_lastMessage = msg;
    m_lastMessageError = isError;
    emit messageChanged();
}

void Backend::refreshDevice() {
    if (m_busy)
        return;
    const mk170::DeviceProbeResult probe = m_transport->probeAndOpen();
    m_status = probe.status;
    m_devicePath = probe.path;
    m_statusDetail = probe.detail;
    m_firmwareVersion.clear();

    if (m_status == mk170::DeviceStatus::Connected) {
        syncFromDevice();
    } else if (m_status == mk170::DeviceStatus::PermissionDenied) {
        setMessage(tr("Permission denied for %1. Install the udev rule to configure the keyboard.").arg(m_devicePath), true);
    } else if (m_status == mk170::DeviceStatus::IoError) {
        setMessage(tr("Could not open keyboard: %1").arg(m_statusDetail), true);
    } else {
        setMessage(tr("MK170 not connected. Changes are saved locally until you connect."), false);
    }
    emit connectionChanged();
    emit stateChanged();
    emit keysChanged();
}

void Backend::syncFromDevice() {
    QByteArray info;
    if (m_transport->readDeviceInfo(info) && info.size() >= 10
        && static_cast<uint8_t>(info[0]) == 0xaa && static_cast<uint8_t>(info[1]) == 0x55) {
        m_firmwareVersion = QStringLiteral("%1.%2")
                                .arg(static_cast<uint8_t>(info[8]))
                                .arg(static_cast<uint8_t>(info[9]));
    }

    // Keep user's local software profiles intact; read the live active config from slot 0.
    const bool hadLocalFile = QFileInfo::exists(m_configPath);
    mk170::KeyboardConfig liveCfg;
    if (m_transport->readConfig(0, liveCfg)) {
        if (!hadLocalFile) {
            liveCfg.profileIndex = 0;
            m_profiles[0] = liveCfg;
            m_savedProfiles[0] = liveCfg;
            m_current = m_profiles[0];
        } else {
            // Match live active hardware config against local profile when opening fresh.
            m_profiles[m_current.profileIndex] = liveCfg;
            m_profiles[m_current.profileIndex].profileIndex = m_current.profileIndex;
            m_savedProfiles[m_current.profileIndex] = m_profiles[m_current.profileIndex];
            m_current = m_profiles[m_current.profileIndex];
        }
    }

    for (int g = 0; g < mk170::kCustomGroupCount; ++g) {
        QVector<QColor> colors;
        if (m_transport->readCustomRgb(g, colors)) {
            m_customColors[g] = colors;
            m_savedCustomColors[g] = colors;
        }
    }

    // Profile byte [25] (oldLedMode) holds the active custom RGB group (0..2) on MK170.
    if (m_current.lightMode == 20 && m_current.oldLedMode >= 0 && m_current.oldLedMode < mk170::kCustomGroupCount)
        m_customGroup = m_current.oldLedMode;

    QVector<uint32_t> km;
    if (m_transport->readKeymap(km)) {
        m_keymap = km;
        m_savedKeymap = km;
    }

    setMessage(tr("Connected to MK170 at %1").arg(m_devicePath), false);
}

void Backend::setProfileIndex(int index) {
    const int clamped = std::clamp(index, 0, mk170::kProfileCount - 1);
    if (m_current.profileIndex == clamped)
        return;
    m_profiles[m_current.profileIndex] = m_current;
    m_current = m_profiles[clamped];
    m_current.profileIndex = clamped;
    emit stateChanged();
    emit keysChanged();
}

void Backend::setLightMode(int mode) {
    const int clamped = std::clamp(mode, 0, 29);
    if (m_current.lightMode == clamped)
        return;
    m_current.lightMode = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setBrightness(int value) {
    const int clamped = std::clamp(value, 0, 4);
    if (m_current.brightness == clamped)
        return;
    m_current.brightness = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setSpeed(int value) {
    const int clamped = std::clamp(value, 0, 4);
    if (m_current.speed == clamped)
        return;
    m_current.speed = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setDirection(int value) {
    const int clamped = std::clamp(value, 0, 3);
    if (m_current.direction == clamped)
        return;
    m_current.direction = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setMulticolor(bool on) {
    if (m_current.multicolor == on)
        return;
    m_current.multicolor = on;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setColor(const QColor &c) {
    if (!c.isValid() || m_current.color.rgb() == c.rgb())
        return;
    m_current.color = c;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setNkro(bool on) {
    if (m_current.nkro == on)
        return;
    m_current.nkro = on;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setPollingRate(int rate) {
    const int clamped = std::clamp(rate, 0, 3);
    if (m_current.pollingRate == clamped)
        return;
    m_current.pollingRate = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setWasdSwap(bool on) {
    if (m_current.wasdSwap == on)
        return;
    m_current.wasdSwap = on;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setWinLock(bool on) {
    if (m_current.winLock == on)
        return;
    m_current.winLock = on;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
}

void Backend::setCustomGroup(int group) {
    const int clamped = std::clamp(group, 0, mk170::kCustomGroupCount - 1);
    if (m_customGroup == clamped)
        return;
    m_customGroup = clamped;
    m_current.oldLedMode = clamped;
    m_profiles[m_current.profileIndex] = m_current;
    emit stateChanged();
    emit keysChanged();
}

void Backend::setPaintColor(const QColor &c) {
    if (!c.isValid() || m_paintColor.rgb() == c.rgb())
        return;
    m_paintColor = c;
    emit paintColorChanged();
}

void Backend::setSelectedKey(int hwIndex) {
    if (!mk170::findKeyDef(hwIndex) || m_selectedKey == hwIndex)
        return;
    m_selectedKey = hwIndex;
    emit selectedKeyChanged();
    emit stateChanged();
}

QString Backend::selectedKeyName() const {
    if (const auto *def = mk170::findKeyDef(m_selectedKey))
        return QString::fromLatin1(def->fullName);
    return QString();
}

QString Backend::selectedKeyCurrentLabel() const {
    return mk170::labelForAssignment(selectedKeyCode());
}

QString Backend::selectedKeyDefaultLabel() const {
    if (const auto *def = mk170::findKeyDef(m_selectedKey))
        return mk170::labelForAssignment(def->defaultCode);
    return QString();
}

uint Backend::selectedKeyCode() const {
    if (m_selectedKey >= 0 && m_selectedKey < m_keymap.size())
        return m_keymap[m_selectedKey];
    return 0;
}

bool Backend::selectedKeyModified() const {
    const auto *def = mk170::findKeyDef(m_selectedKey);
    if (!def || m_selectedKey >= m_keymap.size())
        return false;
    return m_keymap[m_selectedKey] != def->defaultCode;
}

int Backend::modifiedKeyCount() const {
    int count = 0;
    for (const auto &def : mk170::keyDefinitions()) {
        if (def.index < m_keymap.size() && m_keymap[def.index] != def.defaultCode)
            ++count;
    }
    return count;
}

const mk170::LightModeDef *Backend::currentModeDef() const {
    for (const auto &m : mk170::lightModes()) {
        if (m.id == m_current.lightMode)
            return &m;
    }
    return nullptr;
}

bool Backend::modeSupportsColor() const {
    const auto *m = currentModeDef();
    return m && m->supportsColor;
}

bool Backend::modeSupportsSpeed() const {
    const auto *m = currentModeDef();
    return m && m->supportsSpeed;
}

bool Backend::modeSupportsDirection() const {
    const auto *m = currentModeDef();
    return m && m->supportsDirection;
}

bool Backend::modeSupportsRainbow() const {
    const auto *m = currentModeDef();
    return m && m->supportsRainbow;
}

QVariantList Backend::keysModel() const {
    QVariantList out;
    const auto &defs = mk170::keyDefinitions();
    const auto &colors = m_customColors[m_customGroup];
    out.reserve(defs.size());
    for (const auto &k : defs) {
        const uint32_t code = (k.index < m_keymap.size()) ? m_keymap[k.index] : k.defaultCode;
        const QColor col = (k.index < colors.size()) ? colors[k.index] : QColor(0, 0, 0);
        const bool modified = (code != k.defaultCode);
        out.push_back(QVariantMap{
            {"hwIndex", k.index},
            {"x", k.x},
            {"y", k.y},
            {"w", k.width},
            {"h", k.height},
            {"label", QString::fromUtf8(k.shortName)},
            {"fullName", QString::fromUtf8(k.fullName)},
            {"assignedLabel", mk170::labelForAssignment(code)},
            {"assignedCode", code},
            {"defaultCode", k.defaultCode},
            {"modified", modified},
            {"color", col},
        });
    }
    return out;
}

QVariantList Backend::lightModesModel() const {
    QVariantList out;
    for (const auto &m : mk170::lightModes()) {
        out.push_back(QVariantMap{
            {"id", m.id},
            {"name", QString::fromLatin1(m.nameEn)},
            {"supportsColor", m.supportsColor},
            {"supportsSpeed", m.supportsSpeed},
            {"supportsDirection", m.supportsDirection},
            {"supportsRainbow", m.supportsRainbow},
        });
    }
    return out;
}

QVariantList Backend::keyAssignModel() const {
    QVariantList out;
    for (const auto &opt : mk170::keyAssignOptions()) {
        out.push_back(QVariantMap{
            {"code", opt.code},
            {"group", QString::fromLatin1(opt.group)},
            {"label", QString::fromLatin1(opt.label)},
        });
    }
    return out;
}

void Backend::paintKey(int hwIndex) {
    paintKeyWithColor(hwIndex, m_paintColor);
}

void Backend::paintKeyWithColor(int hwIndex, const QColor &c) {
    if (!c.isValid() || hwIndex < 0 || hwIndex >= mk170::kKeyMatrixCount)
        return;
    if (m_customColors[m_customGroup][hwIndex].rgb() == c.rgb())
        return;
    m_customColors[m_customGroup][hwIndex] = c;
    emit keysChanged();
    emit stateChanged();
}

void Backend::fillCustomRgb(const QColor &c) {
    if (!c.isValid())
        return;
    m_customColors[m_customGroup].fill(c);
    emit keysChanged();
    emit stateChanged();
}

void Backend::clearCustomRgb() {
    fillCustomRgb(QColor(0, 0, 0));
}

void Backend::assignKey(int hwIndex, uint code) {
    if (hwIndex < 0 || hwIndex >= m_keymap.size())
        return;
    if (m_keymap[hwIndex] == code)
        return;
    m_keymap[hwIndex] = code;
    emit keysChanged();
    emit stateChanged();
}

void Backend::resetKey(int hwIndex) {
    if (const auto *def = mk170::findKeyDef(hwIndex))
        assignKey(hwIndex, def->defaultCode);
}

void Backend::resetAllKeys() {
    m_keymap = mk170::defaultKeymap();
    emit keysChanged();
    emit stateChanged();
}

void Backend::applyToKeyboard() {
    if (m_busy)
        return;
    QEventLoopLocker locker;
    m_busy = true;
    emit busyChanged();

    m_profiles[m_current.profileIndex] = m_current;
    bool ok = saveLocalPresets();

    if (connected()) {
        bool hwOk = true;
        for (int g = 0; hwOk && g < mk170::kCustomGroupCount; ++g) {
            if (m_customColors[g] != m_savedCustomColors[g]) {
                hwOk = m_transport->writeCustomRgb(g, m_customColors[g]);
                if (hwOk)
                    m_savedCustomColors[g] = m_customColors[g];
            }
        }
        if (hwOk && m_keymap != m_savedKeymap) {
            hwOk = m_transport->writeKeymap(m_keymap);
            if (hwOk)
                m_savedKeymap = m_keymap;
        }
        if (hwOk) {
            hwOk = m_transport->writeConfig(m_current);
            if (hwOk)
                m_savedProfiles = m_profiles;
        }
        if (hwOk) {
            saveLocalPresets();
            setMessage(tr("Applied settings to MK170."), false);
        } else {
            setMessage(tr("Failed to write to MK170: %1").arg(m_transport->lastError()), true);
        }
    } else if (ok) {
        m_savedProfiles[m_current.profileIndex] = m_current;
        m_savedCustomColors = m_customColors;
        m_savedKeymap = m_keymap;
        setMessage(tr("Saved locally (connect keyboard to apply)."), false);
    } else {
        setMessage(tr("Could not save local configuration."), true);
    }

    m_busy = false;
    emit busyChanged();
    emit stateChanged();
}

void Backend::revertChanges() {
    m_profiles = m_savedProfiles;
    m_current = m_profiles[m_current.profileIndex];
    m_customColors = m_savedCustomColors;
    m_keymap = m_savedKeymap;
    setMessage(tr("Reverted unsaved changes."), false);
    emit stateChanged();
    emit keysChanged();
}

void Backend::resetProfileToDefaults() {
    const int idx = m_current.profileIndex;
    m_current = mk170::KeyboardConfig{};
    m_current.profileIndex = idx;
    m_profiles[idx] = m_current;
    m_customColors[m_customGroup] = mk170::defaultCustomRgb();
    m_keymap = mk170::defaultKeymap();
    setMessage(tr("Reset profile %1 to defaults. Click Apply to write.").arg(idx + 1), false);
    emit stateChanged();
    emit keysChanged();
}

bool Backend::saveLocalPresets() {
    const QFileInfo info(m_configPath);
    if (!QDir().mkpath(info.absolutePath()))
        return false;

    QJsonObject root;
    root["activeProfile"] = m_current.profileIndex;
    root["customGroup"] = m_customGroup;

    QJsonArray profilesArr;
    for (int i = 0; i < mk170::kProfileCount; ++i)
        profilesArr.append(m_profiles[i].toJson());
    root["profiles"] = profilesArr;

    QJsonArray customArr;
    for (int g = 0; g < mk170::kCustomGroupCount; ++g) {
        QJsonArray groupArr;
        for (const QColor &c : m_customColors[g])
            groupArr.append(c.name(QColor::HexRgb));
        customArr.append(groupArr);
    }
    root["customColors"] = customArr;

    QJsonArray kmArr;
    for (uint32_t code : m_keymap)
        kmArr.append(static_cast<double>(code));
    root["keymap"] = kmArr;

    QSaveFile file(m_configPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool Backend::loadLocalPresets() {
    QFile file(m_configPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();

    const QJsonArray profilesArr = root.value("profiles").toArray();
    for (int i = 0; i < std::min<int>(profilesArr.size(), mk170::kProfileCount); ++i) {
        auto cfg = mk170::KeyboardConfig::fromJson(profilesArr[i].toObject());
        cfg.profileIndex = i;
        m_profiles[i] = cfg;
        m_savedProfiles[i] = cfg;
    }

    const int active = std::clamp(root.value("activeProfile").toInt(0), 0, mk170::kProfileCount - 1);
    m_current = m_profiles[active];
    m_customGroup = std::clamp(root.value("customGroup").toInt(0), 0, mk170::kCustomGroupCount - 1);

    const QJsonArray customArr = root.value("customColors").toArray();
    for (int g = 0; g < std::min<int>(customArr.size(), mk170::kCustomGroupCount); ++g) {
        const QJsonArray groupArr = customArr[g].toArray();
        for (int i = 0; i < std::min<int>(groupArr.size(), mk170::kKeyMatrixCount); ++i) {
            const QColor c(groupArr[i].toString());
            if (c.isValid())
                m_customColors[g][i] = c;
        }
        m_savedCustomColors[g] = m_customColors[g];
    }

    const QJsonArray kmArr = root.value("keymap").toArray();
    if (!kmArr.isEmpty()) {
        for (int i = 0; i < std::min<int>(kmArr.size(), mk170::kKeyMatrixCount); ++i)
            m_keymap[i] = static_cast<uint32_t>(kmArr[i].toDouble(0x00200000));
        m_savedKeymap = m_keymap;
    }
    return true;
}

void Backend::copyUdevCommand() {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(udevInstallCommand());
        setMessage(tr("Copied udev setup command to clipboard."), false);
    }
}
