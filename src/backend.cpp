#include "backend.h"
#include "marquee.h"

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
#include <cmath>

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
    m_autostartEnabled = QFileInfo::exists(autostartPath());

    m_idleMonitor = new IdleMonitor(this);
    connect(m_idleMonitor, &IdleMonitor::becameIdle, this, &Backend::enterScreensaver);
    connect(m_idleMonitor, &IdleMonitor::resumed, this, &Backend::exitScreensaver);
    m_idleMonitor->configure(m_screensaverEnabled, m_screensaverTimeout);

    m_liveTimer = new QTimer(this);
    m_liveTimer->setInterval(50); // 20 FPS smooth RAM streaming without saturating USB HID.
    connect(m_liveTimer, &QTimer::timeout, this, &Backend::stepLiveAnimation);

    m_osdTimer = new QTimer(this);
    m_osdTimer->setSingleShot(true);
    m_osdTimer->setInterval(2000);
    connect(m_osdTimer, &QTimer::timeout, this, &Backend::clearVolumeOsd);

    m_volumeMonitor = new VolumeMonitor(this);
    connect(m_volumeMonitor, &VolumeMonitor::volumeUpdated, this, [this](int pct, bool muted) {
        m_currentVolume = pct;
        m_currentMuted = muted;
        emit companionChanged();
    });
    connect(m_volumeMonitor, &VolumeMonitor::volumeChangedByUser, this, &Backend::handleVolumeChanged);
    m_volumeMonitor->setEnabled(m_volumeOsdEnabled);

    // Show F1..F3 language flag briefly as an OSD matching volume OSD duration (2s).
    m_flagOsdTimer = new QTimer(this);
    m_flagOsdTimer->setSingleShot(true);
    m_flagOsdTimer->setInterval(2000);
    connect(m_flagOsdTimer, &QTimer::timeout, this, &Backend::clearLayoutFlagOsd);

    m_layoutMonitor = new LayoutMonitor(this);
    connect(m_layoutMonitor, &LayoutMonitor::layoutChanged, this, [this](const QString &, const QString &) {
        emit companionChanged();
        showLayoutFlagOsd();
    });

    m_audioVisualizer = new AudioVisualizer(this);
    m_audioVisualizer->setSensitivity(static_cast<float>(m_musicSensitivity) / 100.0f);

    refreshDevice();
}

Backend::~Backend() {
    if (m_liveTimer)
        m_liveTimer->stop();
    if (m_audioVisualizer)
        m_audioVisualizer->setRunning(false);
}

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

    root["companion"] = QJsonObject{
        {"screensaverEnabled", m_screensaverEnabled},
        {"screensaverTimeout", m_screensaverTimeout},
        {"screensaverProfile", m_screensaverProfile},
        {"activeWorkProfile", m_activeWorkProfile},
        {"closeToTray", m_closeToTray},
        {"liveAnimPreset", m_liveAnimPreset},
        {"musicMode", m_musicMode},
        {"musicSensitivity", m_musicSensitivity},
        {"musicIntensity", m_musicIntensity},
        {"musicColorMode", m_musicColorMode},
        {"musicColor", m_musicColor.name(QColor::HexRgb)},
        {"volumeOsdEnabled", m_volumeOsdEnabled},
        {"layoutFlagEnabled", m_layoutFlagEnabled},
        {"marqueeText", m_marqueeText},
        {"marqueeRainbow", m_marqueeRainbow},
    };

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

    const QJsonObject comp = root.value("companion").toObject();
    if (!comp.isEmpty()) {
        m_screensaverEnabled = comp.value("screensaverEnabled").toBool(false);
        m_screensaverTimeout = std::clamp(comp.value("screensaverTimeout").toInt(15), 1, 60);
        m_screensaverProfile = std::clamp(comp.value("screensaverProfile").toInt(1), 0, mk170::kProfileCount - 1);
        m_activeWorkProfile = std::clamp(comp.value("activeWorkProfile").toInt(0), 0, mk170::kProfileCount - 1);
        m_closeToTray = comp.value("closeToTray").toBool(true);
        m_liveAnimPreset = std::clamp(comp.value("liveAnimPreset").toInt(0), 0, 5);
        m_musicMode = std::clamp(comp.value("musicMode").toInt(0), 0, AudioVisualizer::kModeCount - 1);
        m_musicSensitivity = std::clamp(comp.value("musicSensitivity").toInt(100), 50, 250);
        m_musicIntensity = std::clamp(comp.value("musicIntensity").toInt(100), 20, 150);
        if (comp.contains("musicColorMode"))
            m_musicColorMode = std::clamp(comp.value("musicColorMode").toInt(0), 0, 2);
        else
            m_musicColorMode = comp.value("musicRainbow").toBool(false) ? 1 : 0;
        if (const QColor mc(comp.value("musicColor").toString()); mc.isValid())
            m_musicColor = mc;
        m_volumeOsdEnabled = comp.value("volumeOsdEnabled").toBool(true);
        m_layoutFlagEnabled = comp.value("layoutFlagEnabled").toBool(true);
        m_marqueeText = comp.value("marqueeText").toString(QStringLiteral("MK170"));
        m_marqueeRainbow = comp.value("marqueeRainbow").toBool(false);
    }
    return true;
}

QString Backend::autostartPath() const {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return base + QStringLiteral("/autostart/mk170.desktop");
}

bool Backend::idleMonitorAvailable() const {
    return m_idleMonitor && m_idleMonitor->available();
}

bool Backend::updateAutostartFile(bool enable) {
    const QString path = autostartPath();
    if (!enable)
        return !QFileInfo::exists(path) || QFile::remove(path);

    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
        return false;

    const QString exe = QCoreApplication::applicationFilePath();
    const QByteArray content = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=MK170\n"
        "Comment=Background companion for Evision MK170 RGB keyboard\n"
        "Exec=\"%1\" --tray\n"
        "Icon=mk170\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n").arg(exe).toUtf8();

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(content);
    return file.commit();
}

void Backend::setScreensaverEnabled(bool on) {
    if (m_screensaverEnabled == on)
        return;
    m_screensaverEnabled = on;
    if (m_idleMonitor)
        m_idleMonitor->configure(m_screensaverEnabled, m_screensaverTimeout);
    if (!on && m_screensaverActive)
        exitScreensaver();
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setScreensaverTimeout(int minutes) {
    const int clamped = std::clamp(minutes, 1, 60);
    if (m_screensaverTimeout == clamped)
        return;
    m_screensaverTimeout = clamped;
    if (m_idleMonitor)
        m_idleMonitor->configure(m_screensaverEnabled, m_screensaverTimeout);
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setScreensaverProfile(int index) {
    const int clamped = std::clamp(index, 0, mk170::kProfileCount - 1);
    if (m_screensaverProfile == clamped)
        return;
    m_screensaverProfile = clamped;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setActiveWorkProfile(int index) {
    const int clamped = std::clamp(index, 0, mk170::kProfileCount - 1);
    if (m_activeWorkProfile == clamped)
        return;
    m_activeWorkProfile = clamped;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setCloseToTray(bool on) {
    if (m_closeToTray == on)
        return;
    m_closeToTray = on;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setAutostartEnabled(bool on) {
    if (m_autostartEnabled == on)
        return;
    if (updateAutostartFile(on)) {
        m_autostartEnabled = on;
        setMessage(on ? tr("Autostart enabled (starts in tray).") : tr("Autostart disabled."), false);
        emit companionChanged();
    } else {
        setMessage(tr("Could not update autostart entry."), true);
    }
}

void Backend::setLiveAnimPreset(int preset) {
    const int clamped = std::clamp(preset, 0, 5);
    if (m_liveAnimPreset == clamped)
        return;
    m_liveAnimPreset = clamped;
    m_marqueeScroll = -18;
    m_marqueeTick = 0;
    if (clamped == 0 && m_liveAnimRunning)
        setLiveAnimRunning(false);
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setVolumeOsdEnabled(bool on) {
    if (m_volumeOsdEnabled == on)
        return;
    m_volumeOsdEnabled = on;
    if (m_volumeMonitor)
        m_volumeMonitor->setEnabled(on);
    if (!on && m_volumeOsdActive)
        clearVolumeOsd();
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMarqueeText(const QString &text) {
    if (m_marqueeText == text)
        return;
    m_marqueeText = text;
    m_marqueeScroll = -18;
    m_marqueeTick = 0;
    saveLocalPresets();
    emit companionChanged();
}

QString Backend::activeLayoutCode() const {
    return m_layoutMonitor ? m_layoutMonitor->languageCode() : QString();
}

QString Backend::activeLayoutName() const {
    return m_layoutMonitor ? m_layoutMonitor->activeKeymap() : QString();
}

void Backend::setLayoutFlagEnabled(bool on) {
    if (m_layoutFlagEnabled == on)
        return;
    m_layoutFlagEnabled = on;
    if (on)
        showLayoutFlagOsd();
    else
        clearLayoutFlagOsd();
    saveLocalPresets();
    emit companionChanged();
}

void Backend::showLayoutFlagOsd() {
    if (!m_layoutFlagEnabled || !connected() || m_screensaverActive
        || m_liveAnimRunning || m_musicRunning || m_volumeOsdActive
        || !m_layoutMonitor || m_layoutMonitor->languageCode().isEmpty()) {
        return;
    }
    m_layoutFlagOsdActive = true;
    applyLayoutFlagFrame();
    if (!m_liveTimer->isActive())
        m_liveTimer->start();
    m_flagOsdTimer->start();
}

void Backend::clearLayoutFlagOsd() {
    if (m_flagOsdTimer)
        m_flagOsdTimer->stop();
    if (!m_layoutFlagOsdActive)
        return;
    m_layoutFlagOsdActive = false;
    if (connected() && !m_screensaverActive && !m_liveAnimRunning && !m_musicRunning && !m_volumeOsdActive) {
        m_liveTimer->stop();
        restoreAfterLiveAnimation();
    }
}

void Backend::applyLayoutFlagFrame() {
    if (!connected() || !m_layoutMonitor || m_layoutMonitor->languageCode().isEmpty())
        return;
    QVector<QColor> frame = m_customColors[m_customGroup];
    frame.resize(mk170::kKeyMatrixCount);
    LayoutMonitor::applyFlagOverlay(frame, m_layoutMonitor->languageCode());
    m_transport->writeLiveRgb(frame);
}

void Backend::setMarqueeRainbow(bool on) {
    if (m_marqueeRainbow == on)
        return;
    m_marqueeRainbow = on;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::previewVolumeOsd() {
    if (!connected())
        return;
    handleVolumeChanged(m_currentVolume, m_currentMuted);
}

void Backend::handleVolumeChanged(int percent, bool muted) {
    m_currentVolume = percent;
    m_currentMuted = muted;
    if (!m_volumeOsdEnabled || !connected() || m_screensaverActive)
        return;
    m_volumeOsdActive = true;
    auto frame = mk170::renderVolumeOsdFrame(m_customColors[m_customGroup], percent, muted, m_livePhase);
    if (m_layoutFlagOsdActive && m_layoutMonitor && !m_layoutMonitor->languageCode().isEmpty())
        LayoutMonitor::applyFlagOverlay(frame, m_layoutMonitor->languageCode());
    m_transport->writeLiveRgb(frame);
    if (!m_liveTimer->isActive())
        m_liveTimer->start();
    m_osdTimer->start();
    emit companionChanged();
}

void Backend::clearVolumeOsd() {
    if (!m_volumeOsdActive)
        return;
    m_volumeOsdActive = false;
    if (!m_liveAnimRunning && !m_musicRunning && !m_layoutFlagOsdActive) {
        m_liveTimer->stop();
        restoreAfterLiveAnimation();
    }
    emit companionChanged();
}

void Backend::setLiveAnimRunning(bool running) {
    if (running && m_liveAnimPreset == 0)
        m_liveAnimPreset = 1;
    if (m_liveAnimRunning == running)
        return;
    m_liveAnimRunning = running;
    if (running && connected()) {
        if (m_musicRunning) {
            m_musicRunning = false;
            if (m_audioVisualizer)
                m_audioVisualizer->setRunning(false);
        }
        clearLayoutFlagOsd();
        m_livePhase = 0.0;
        m_liveTimer->start();
        setMessage(tr("Live per-key animation started (RAM streaming)."), false);
    } else {
        m_liveTimer->stop();
        if (connected())
            restoreAfterLiveAnimation();
        if (running && !connected())
            m_liveAnimRunning = false;
        setMessage(tr("Live per-key animation stopped."), false);
    }
    emit companionChanged();
}

bool Backend::audioAvailable() const {
    return m_audioVisualizer && m_audioVisualizer->available();
}

void Backend::setMusicMode(int mode) {
    const int clamped = std::clamp(mode, 0, AudioVisualizer::kModeCount - 1);
    if (m_musicMode == clamped)
        return;
    m_musicMode = clamped;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMusicSensitivity(int percent) {
    const int clamped = std::clamp(percent, 50, 250);
    if (m_musicSensitivity == clamped)
        return;
    m_musicSensitivity = clamped;
    if (m_audioVisualizer)
        m_audioVisualizer->setSensitivity(static_cast<float>(clamped) / 100.0f);
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMusicIntensity(int percent) {
    const int clamped = std::clamp(percent, 20, 150);
    if (m_musicIntensity == clamped)
        return;
    m_musicIntensity = clamped;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMusicColorMode(int mode) {
    const int clamped = std::clamp(mode, 0, 2);
    if (m_musicColorMode == clamped)
        return;
    m_musicColorMode = clamped;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMusicColor(const QColor &c) {
    if (!c.isValid() || m_musicColor.rgb() == c.rgb())
        return;
    m_musicColor = c;
    saveLocalPresets();
    emit companionChanged();
}

void Backend::setMusicRunning(bool running) {
    if (running && (!audioAvailable() || !connected()))
        return;
    if (m_musicRunning == running)
        return;
    m_musicRunning = running;
    if (running) {
        if (m_liveAnimRunning)
            m_liveAnimRunning = false;
        clearLayoutFlagOsd();
        if (m_audioVisualizer) {
            m_audioVisualizer->setSensitivity(static_cast<float>(m_musicSensitivity) / 100.0f);
            m_audioVisualizer->setRunning(true);
        }
        m_livePhase = 0.0;
        if (!m_liveTimer->isActive())
            m_liveTimer->start();
        setMessage(tr("Music visualizer started (RAM streaming)."), false);
    } else {
        if (m_audioVisualizer)
            m_audioVisualizer->setRunning(false);
        if (!m_liveAnimRunning && !m_volumeOsdActive && !m_layoutFlagOsdActive) {
            m_liveTimer->stop();
            if (connected())
                restoreAfterLiveAnimation();
        }
        setMessage(tr("Music visualizer stopped."), false);
    }
    emit companionChanged();
}

void Backend::toggleScreensaverPreview() {
    if (m_screensaverActive)
        exitScreensaver();
    else
        enterScreensaver();
}

void Backend::enterScreensaver() {
    if (m_screensaverActive || !connected())
        return;
    if (m_liveAnimRunning) {
        m_liveTimer->stop();
        m_liveAnimRunning = false;
    }
    if (m_musicRunning) {
        m_musicRunning = false;
        if (m_audioVisualizer)
            m_audioVisualizer->setRunning(false);
        m_liveTimer->stop();
    }
    clearLayoutFlagOsd();
    m_screensaverActive = true;
    const auto &idleCfg = m_profiles[std::clamp(m_screensaverProfile, 0, mk170::kProfileCount - 1)];
    if (m_transport->writeConfig(idleCfg))
        setMessage(tr("Keyboard screensaver active (Profile %1).").arg(m_screensaverProfile + 1), false);
    emit companionChanged();
}

void Backend::exitScreensaver() {
    if (!m_screensaverActive)
        return;
    m_screensaverActive = false;
    if (connected()) {
        const auto &workCfg = m_profiles[std::clamp(m_activeWorkProfile, 0, mk170::kProfileCount - 1)];
        if (m_transport->writeConfig(workCfg))
            setMessage(tr("Restored active profile %1.").arg(m_activeWorkProfile + 1), false);
    }
    emit companionChanged();
}

void Backend::restoreAfterLiveAnimation() {
    if (!connected())
        return;
    const auto &workCfg = m_profiles[std::clamp(m_activeWorkProfile, 0, mk170::kProfileCount - 1)];
    if (workCfg.lightMode == 20) {
        const int group = std::clamp(workCfg.oldLedMode, 0, mk170::kCustomGroupCount - 1);
        QVector<QColor> frame = m_savedCustomColors[group];
        frame.resize(mk170::kKeyMatrixCount);
        m_transport->writeLiveRgb(frame);
    }
    // Avoid writeConfig() (cmd 0x06) here: it reinitializes the LED controller and
    // causes the entire keyboard to blink dark when an OSD or live frame ends.
    // For hardware effects (lightMode != 20), firmware resumes automatically once
    // cmd 0x12 RAM streaming stops.
}

void Backend::stepLiveAnimation() {
    if (!connected() || (!m_liveAnimRunning && !m_musicRunning && !m_volumeOsdActive && !m_layoutFlagOsdActive) || m_screensaverActive) {
        m_liveTimer->stop();
        return;
    }
    m_livePhase += 0.08;
    const QVector<QColor> &base = m_customColors[m_customGroup];

    // Volume OSD temporarily takes priority over any background animation.
    if (m_volumeOsdActive) {
        auto osdFrame = mk170::renderVolumeOsdFrame(base, m_currentVolume, m_currentMuted, m_livePhase);
        if (m_layoutFlagOsdActive && m_layoutMonitor && !m_layoutMonitor->languageCode().isEmpty())
            LayoutMonitor::applyFlagOverlay(osdFrame, m_layoutMonitor->languageCode());
        if (!m_transport->writeLiveRgb(osdFrame)) {
            m_volumeOsdActive = false;
            m_liveTimer->stop();
        }
        return;
    }

    // Stream music-reactive visualizer frames at 20 FPS while active.
    if (m_musicRunning && m_audioVisualizer) {
        m_audioVisualizer->decayStep();
        m_audioVisualizer->advanceVisuals();
        const auto musicFrame = AudioVisualizer::renderFrame(
            m_musicMode,
            m_audioVisualizer->bands(),
            m_audioVisualizer->energy(),
            m_audioVisualizer->bass(),
            m_audioVisualizer->ripples(),
            m_audioVisualizer->waveHistory(),
            m_audioVisualizer->hueHistory(),
            m_musicColorMode,
            m_musicColor,
            m_livePhase,
            static_cast<float>(m_musicIntensity) / 100.0f);
        if (!m_transport->writeLiveRgb(musicFrame)) {
            m_liveTimer->stop();
            m_musicRunning = false;
            m_audioVisualizer->setRunning(false);
            setMessage(tr("Stopped music visualizer: %1").arg(m_transport->lastError()), true);
            emit companionChanged();
        }
        return;
    }

    // Stream the 2s layout flag OSD through the same 20 FPS RAM loop as volume OSD
    // so firmware never hits a stale single-frame timeout or blinks the whole board.
    if (m_layoutFlagOsdActive && !m_liveAnimRunning) {
        if (!m_layoutMonitor || m_layoutMonitor->languageCode().isEmpty()) {
            clearLayoutFlagOsd();
            return;
        }
        QVector<QColor> flagFrame = base;
        flagFrame.resize(mk170::kKeyMatrixCount);
        LayoutMonitor::applyFlagOverlay(flagFrame, m_layoutMonitor->languageCode());
        if (!m_transport->writeLiveRgb(flagFrame)) {
            m_layoutFlagOsdActive = false;
            if (m_flagOsdTimer)
                m_flagOsdTimer->stop();
            m_liveTimer->stop();
        }
        return;
    }

    QVector<QColor> frame = base;
    frame.resize(mk170::kKeyMatrixCount);

    auto scaleColor = [](const QColor &c, double k) {
        const double clamped = std::clamp(k, 0.0, 1.0);
        return QColor(static_cast<int>(c.red() * clamped),
                      static_cast<int>(c.green() * clamped),
                      static_cast<int>(c.blue() * clamped));
    };

    const auto &defs = mk170::keyDefinitions();
    const double maxW = std::max(1, mk170::layoutWidth());

    switch (m_liveAnimPreset) {
    case 1: { // Pulse WASD & Arrows while preserving rest of custom layout.
        const double pulse = 0.18 + 0.82 * (0.5 + 0.5 * std::sin(m_livePhase * 2.4));
        for (const auto &k : defs) {
            const QString nm = QString::fromUtf8(k.fullName);
            if (nm == "W" || nm == "A" || nm == "S" || nm == "D"
                || nm == "Up" || nm == "Down" || nm == "Left" || nm == "Right") {
                const QColor c = base[k.index].rgb() == qRgb(0, 0, 0) ? QColor(0, 220, 255) : base[k.index];
                frame[k.index] = scaleColor(c, pulse);
            }
        }
        break;
    }
    case 2: { // Breathing across the entire custom per-key RGB layout.
        const double pulse = 0.12 + 0.88 * (0.5 + 0.5 * std::sin(m_livePhase * 1.6));
        for (int i = 0; i < frame.size(); ++i)
            frame[i] = scaleColor(base[i], pulse);
        break;
    }
    case 3: { // Animated rainbow wave on top F-row only; keep typing keys calm & static.
        for (const auto &k : defs) {
            if (k.y < 16) {
                const double nx = static_cast<double>(k.x) / maxW;
                const double hue = std::fmod(nx - m_livePhase * 0.25 + 10.0, 1.0);
                frame[k.index] = QColor::fromHslF(hue, 0.95, 0.52);
            }
        }
        break;
    }
    case 4: { // Subtle starlight shimmer over the custom per-key layout.
        for (const auto &k : defs) {
            const double tw = 0.45 + 0.55 * (0.5 + 0.5 * std::sin(m_livePhase * (1.2 + (k.index % 5) * 0.35) + k.index * 2.17));
            frame[k.index] = scaleColor(base[k.index], tw);
        }
        break;
    }
    case 5: { // Scrolling 3x5 pixel-text marquee across the keyboard.
        const QString text = m_marqueeText.trimmed().isEmpty() ? QStringLiteral("MK170") : m_marqueeText;
        frame = mk170::renderMarqueeFrame(text, m_marqueeScroll, base, QColor(255, 255, 255), m_marqueeRainbow, m_livePhase);
        if (++m_marqueeTick >= 5) { // ~4 cols/sec crisp readable speed
            m_marqueeTick = 0;
            ++m_marqueeScroll;
            if (m_marqueeScroll > mk170::marqueeWidth(text) + 2)
                m_marqueeScroll = -19;
        }
        break;
    }
    default:
        break;
    }

    if (!m_transport->writeLiveRgb(frame)) {
        m_liveTimer->stop();
        m_liveAnimRunning = false;
        setMessage(tr("Stopped live animation: %1").arg(m_transport->lastError()), true);
        emit companionChanged();
    }
}

void Backend::copyUdevCommand() {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(udevInstallCommand());
        setMessage(tr("Copied udev setup command to clipboard."), false);
    }
}
