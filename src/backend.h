#pragma once

#include "audiovisualizer.h"
#include "hidtransport.h"
#include "idlemonitor.h"
#include "layoutmonitor.h"
#include "protocol.h"
#include "volumemonitor.h"

#include <QColor>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <array>
#include <memory>

class Backend : public QObject {
    Q_OBJECT

    // Connection state.
    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged)
    Q_PROPERTY(bool permissionDenied READ permissionDenied NOTIFY connectionChanged)
    Q_PROPERTY(QString devicePath READ devicePath NOTIFY connectionChanged)
    Q_PROPERTY(QString statusCode READ statusCode NOTIFY connectionChanged)
    Q_PROPERTY(QString statusDetail READ statusDetail NOTIFY connectionChanged)
    Q_PROPERTY(QString firmwareVersion READ firmwareVersion NOTIFY connectionChanged)
    Q_PROPERTY(QString udevRule READ udevRule CONSTANT)
    Q_PROPERTY(QString udevInstallCommand READ udevInstallCommand CONSTANT)

    // Dirty/busy feedback.
    Q_PROPERTY(bool dirty READ dirty NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY messageChanged)
    Q_PROPERTY(bool lastMessageError READ lastMessageError NOTIFY messageChanged)

    // Active profile & lighting state.
    Q_PROPERTY(int profileIndex READ profileIndex WRITE setProfileIndex NOTIFY stateChanged)
    Q_PROPERTY(int lightMode READ lightMode WRITE setLightMode NOTIFY stateChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY stateChanged)
    Q_PROPERTY(int speed READ speed WRITE setSpeed NOTIFY stateChanged)
    Q_PROPERTY(int direction READ direction WRITE setDirection NOTIFY stateChanged)
    Q_PROPERTY(bool multicolor READ multicolor WRITE setMulticolor NOTIFY stateChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY stateChanged)

    // System settings.
    Q_PROPERTY(bool nkro READ nkro WRITE setNkro NOTIFY stateChanged)
    Q_PROPERTY(int pollingRate READ pollingRate WRITE setPollingRate NOTIFY stateChanged)
    Q_PROPERTY(bool wasdSwap READ wasdSwap WRITE setWasdSwap NOTIFY stateChanged)
    Q_PROPERTY(bool winLock READ winLock WRITE setWinLock NOTIFY stateChanged)

    // Per-key RGB & key remapping.
    Q_PROPERTY(int customGroup READ customGroup WRITE setCustomGroup NOTIFY stateChanged)
    Q_PROPERTY(QColor paintColor READ paintColor WRITE setPaintColor NOTIFY paintColorChanged)
    Q_PROPERTY(int selectedKey READ selectedKey WRITE setSelectedKey NOTIFY selectedKeyChanged)
    Q_PROPERTY(QString selectedKeyName READ selectedKeyName NOTIFY selectedKeyChanged)
    Q_PROPERTY(QString selectedKeyCurrentLabel READ selectedKeyCurrentLabel NOTIFY stateChanged)
    Q_PROPERTY(QString selectedKeyDefaultLabel READ selectedKeyDefaultLabel NOTIFY selectedKeyChanged)
    Q_PROPERTY(uint selectedKeyCode READ selectedKeyCode NOTIFY stateChanged)
    Q_PROPERTY(bool selectedKeyModified READ selectedKeyModified NOTIFY stateChanged)

    // Models for QML.
    Q_PROPERTY(QVariantList keysModel READ keysModel NOTIFY keysChanged)
    Q_PROPERTY(QVariantList lightModesModel READ lightModesModel CONSTANT)
    Q_PROPERTY(QVariantList keyAssignModel READ keyAssignModel CONSTANT)
    Q_PROPERTY(int keyboardWidth READ keyboardWidth CONSTANT)
    Q_PROPERTY(int keyboardHeight READ keyboardHeight CONSTANT)
    Q_PROPERTY(int modifiedKeyCount READ modifiedKeyCount NOTIFY stateChanged)

    // Current mode metadata.
    Q_PROPERTY(bool modeSupportsColor READ modeSupportsColor NOTIFY stateChanged)
    Q_PROPERTY(bool modeSupportsSpeed READ modeSupportsSpeed NOTIFY stateChanged)
    Q_PROPERTY(bool modeSupportsDirection READ modeSupportsDirection NOTIFY stateChanged)
    Q_PROPERTY(bool modeSupportsRainbow READ modeSupportsRainbow NOTIFY stateChanged)

    // Background companion & idle screensaver.
    Q_PROPERTY(bool screensaverEnabled READ screensaverEnabled WRITE setScreensaverEnabled NOTIFY companionChanged)
    Q_PROPERTY(int screensaverTimeout READ screensaverTimeout WRITE setScreensaverTimeout NOTIFY companionChanged)
    Q_PROPERTY(int screensaverProfile READ screensaverProfile WRITE setScreensaverProfile NOTIFY companionChanged)
    Q_PROPERTY(int activeWorkProfile READ activeWorkProfile WRITE setActiveWorkProfile NOTIFY companionChanged)
    Q_PROPERTY(bool screensaverActive READ screensaverActive NOTIFY companionChanged)
    Q_PROPERTY(bool idleMonitorAvailable READ idleMonitorAvailable NOTIFY companionChanged)
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY companionChanged)
    Q_PROPERTY(bool autostartEnabled READ autostartEnabled WRITE setAutostartEnabled NOTIFY companionChanged)

    // Per-key live RAM animation presets (cmd 0x12).
    Q_PROPERTY(int liveAnimPreset READ liveAnimPreset WRITE setLiveAnimPreset NOTIFY companionChanged)
    Q_PROPERTY(bool liveAnimRunning READ liveAnimRunning NOTIFY companionChanged)

    // Music-reactive audio visualizer (cmd 0x12).
    Q_PROPERTY(bool audioAvailable READ audioAvailable NOTIFY companionChanged)
    Q_PROPERTY(int musicMode READ musicMode WRITE setMusicMode NOTIFY companionChanged)
    Q_PROPERTY(bool musicRunning READ musicRunning NOTIFY companionChanged)
    Q_PROPERTY(int musicSensitivity READ musicSensitivity WRITE setMusicSensitivity NOTIFY companionChanged)
    Q_PROPERTY(int musicIntensity READ musicIntensity WRITE setMusicIntensity NOTIFY companionChanged)
    Q_PROPERTY(int musicColorMode READ musicColorMode WRITE setMusicColorMode NOTIFY companionChanged)
    Q_PROPERTY(QColor musicColor READ musicColor WRITE setMusicColor NOTIFY companionChanged)

    // Volume OSD on number row 1..0 & scrolling pixel marquee.
    Q_PROPERTY(bool volumeOsdEnabled READ volumeOsdEnabled WRITE setVolumeOsdEnabled NOTIFY companionChanged)
    Q_PROPERTY(int currentVolume READ currentVolume NOTIFY companionChanged)
    Q_PROPERTY(bool currentMuted READ currentMuted NOTIFY companionChanged)
    Q_PROPERTY(QString marqueeText READ marqueeText WRITE setMarqueeText NOTIFY companionChanged)
    Q_PROPERTY(bool marqueeRainbow READ marqueeRainbow WRITE setMarqueeRainbow NOTIFY companionChanged)

    // Language flag indicator on F1..F3 (UK: F1 blue, F2 yellow; EN: F1 red, F2 white, F3 blue).
    Q_PROPERTY(bool layoutFlagEnabled READ layoutFlagEnabled WRITE setLayoutFlagEnabled NOTIFY companionChanged)
    Q_PROPERTY(QString activeLayoutCode READ activeLayoutCode NOTIFY companionChanged)
    Q_PROPERTY(QString activeLayoutName READ activeLayoutName NOTIFY companionChanged)

public:
    explicit Backend(std::unique_ptr<mk170::HidTransport> transport = nullptr,
                     const QString &configPath = QString(),
                     QObject *parent = nullptr);
    ~Backend() override;

    bool connected() const { return m_status == mk170::DeviceStatus::Connected; }
    bool permissionDenied() const { return m_status == mk170::DeviceStatus::PermissionDenied; }
    QString devicePath() const { return m_devicePath; }
    QString statusCode() const;
    QString statusDetail() const { return m_statusDetail; }
    QString firmwareVersion() const { return m_firmwareVersion; }
    QString udevRule() const { return mk170::udevRuleText(); }
    QString udevInstallCommand() const;

    bool dirty() const;
    bool busy() const { return m_busy; }
    QString lastMessage() const { return m_lastMessage; }
    bool lastMessageError() const { return m_lastMessageError; }

    int profileIndex() const { return m_current.profileIndex; }
    Q_INVOKABLE void setProfileIndex(int index);

    int lightMode() const { return m_current.lightMode; }
    Q_INVOKABLE void setLightMode(int mode);

    int brightness() const { return m_current.brightness; }
    Q_INVOKABLE void setBrightness(int value);

    int speed() const { return m_current.speed; }
    Q_INVOKABLE void setSpeed(int value);

    int direction() const { return m_current.direction; }
    Q_INVOKABLE void setDirection(int value);

    bool multicolor() const { return m_current.multicolor; }
    Q_INVOKABLE void setMulticolor(bool on);

    QColor color() const { return m_current.color; }
    Q_INVOKABLE void setColor(const QColor &c);

    bool nkro() const { return m_current.nkro; }
    Q_INVOKABLE void setNkro(bool on);

    int pollingRate() const { return m_current.pollingRate; }
    Q_INVOKABLE void setPollingRate(int rate);

    bool wasdSwap() const { return m_current.wasdSwap; }
    Q_INVOKABLE void setWasdSwap(bool on);

    bool winLock() const { return m_current.winLock; }
    Q_INVOKABLE void setWinLock(bool on);

    int customGroup() const { return m_customGroup; }
    Q_INVOKABLE void setCustomGroup(int group);

    QColor paintColor() const { return m_paintColor; }
    Q_INVOKABLE void setPaintColor(const QColor &c);

    int selectedKey() const { return m_selectedKey; }
    Q_INVOKABLE void setSelectedKey(int hwIndex);
    QString selectedKeyName() const;
    QString selectedKeyCurrentLabel() const;
    QString selectedKeyDefaultLabel() const;
    uint selectedKeyCode() const;
    bool selectedKeyModified() const;

    QVariantList keysModel() const;
    QVariantList lightModesModel() const;
    QVariantList keyAssignModel() const;
    int keyboardWidth() const { return mk170::layoutWidth(); }
    int keyboardHeight() const { return mk170::layoutHeight(); }
    int modifiedKeyCount() const;

    bool modeSupportsColor() const;
    bool modeSupportsSpeed() const;
    bool modeSupportsDirection() const;
    bool modeSupportsRainbow() const;

    bool screensaverEnabled() const { return m_screensaverEnabled; }
    Q_INVOKABLE void setScreensaverEnabled(bool on);

    int screensaverTimeout() const { return m_screensaverTimeout; }
    Q_INVOKABLE void setScreensaverTimeout(int minutes);

    int screensaverProfile() const { return m_screensaverProfile; }
    Q_INVOKABLE void setScreensaverProfile(int index);

    int activeWorkProfile() const { return m_activeWorkProfile; }
    Q_INVOKABLE void setActiveWorkProfile(int index);

    bool screensaverActive() const { return m_screensaverActive; }
    bool idleMonitorAvailable() const;

    bool closeToTray() const { return m_closeToTray; }
    Q_INVOKABLE void setCloseToTray(bool on);

    bool autostartEnabled() const { return m_autostartEnabled; }
    Q_INVOKABLE void setAutostartEnabled(bool on);

    int liveAnimPreset() const { return m_liveAnimPreset; }
    Q_INVOKABLE void setLiveAnimPreset(int preset);
    bool liveAnimRunning() const { return m_liveAnimRunning; }

    bool volumeOsdEnabled() const { return m_volumeOsdEnabled; }
    Q_INVOKABLE void setVolumeOsdEnabled(bool on);
    int currentVolume() const { return m_currentVolume; }
    bool currentMuted() const { return m_currentMuted; }

    QString marqueeText() const { return m_marqueeText; }
    Q_INVOKABLE void setMarqueeText(const QString &text);
    bool marqueeRainbow() const { return m_marqueeRainbow; }
    Q_INVOKABLE void setMarqueeRainbow(bool on);

    bool layoutFlagEnabled() const { return m_layoutFlagEnabled; }
    Q_INVOKABLE void setLayoutFlagEnabled(bool on);
    QString activeLayoutCode() const;
    QString activeLayoutName() const;

    bool audioAvailable() const;
    int musicMode() const { return m_musicMode; }
    Q_INVOKABLE void setMusicMode(int mode);
    bool musicRunning() const { return m_musicRunning; }
    Q_INVOKABLE void setMusicRunning(bool running);
    int musicSensitivity() const { return m_musicSensitivity; }
    Q_INVOKABLE void setMusicSensitivity(int percent);
    int musicIntensity() const { return m_musicIntensity; }
    Q_INVOKABLE void setMusicIntensity(int percent);
    int musicColorMode() const { return m_musicColorMode; }
    Q_INVOKABLE void setMusicColorMode(int mode);
    QColor musicColor() const { return m_musicColor; }
    Q_INVOKABLE void setMusicColor(const QColor &c);

    Q_INVOKABLE void previewVolumeOsd();
    Q_INVOKABLE void toggleScreensaverPreview();
    Q_INVOKABLE void setLiveAnimRunning(bool running);
    Q_INVOKABLE void refreshDevice();
    Q_INVOKABLE void applyToKeyboard();
    Q_INVOKABLE void revertChanges();
    Q_INVOKABLE void resetProfileToDefaults();

    // Per-key RGB actions.
    Q_INVOKABLE void paintKey(int hwIndex);
    Q_INVOKABLE void paintKeyWithColor(int hwIndex, const QColor &c);
    Q_INVOKABLE void fillCustomRgb(const QColor &c);
    Q_INVOKABLE void clearCustomRgb();

    // Key remapping actions.
    Q_INVOKABLE void assignKey(int hwIndex, uint code);
    Q_INVOKABLE void resetKey(int hwIndex);
    Q_INVOKABLE void resetAllKeys();

    // Local preset persistence.
    Q_INVOKABLE bool saveLocalPresets();
    Q_INVOKABLE bool loadLocalPresets();

    // Clipboard helper for udev command.
    Q_INVOKABLE void copyUdevCommand();

signals:
    void connectionChanged();
    void stateChanged();
    void keysChanged();
    void busyChanged();
    void paintColorChanged();
    void selectedKeyChanged();
    void messageChanged();
    void companionChanged();

private:
    void syncFromDevice();
    void setMessage(const QString &msg, bool isError = false);
    const mk170::LightModeDef *currentModeDef() const;
    QString defaultConfigPath() const;
    QString autostartPath() const;
    bool updateAutostartFile(bool enable);
    void enterScreensaver();
    void exitScreensaver();
    void stepLiveAnimation();
    void restoreAfterLiveAnimation();
    void handleVolumeChanged(int percent, bool muted);
    void clearVolumeOsd();
    void applyLayoutFlagFrame();
    void showLayoutFlagOsd();
    void clearLayoutFlagOsd();

    std::unique_ptr<mk170::HidTransport> m_transport;
    QString m_configPath;
    IdleMonitor *m_idleMonitor = nullptr;
    VolumeMonitor *m_volumeMonitor = nullptr;
    LayoutMonitor *m_layoutMonitor = nullptr;
    AudioVisualizer *m_audioVisualizer = nullptr;
    QTimer *m_liveTimer = nullptr;
    QTimer *m_osdTimer = nullptr;
    QTimer *m_flagOsdTimer = nullptr;
    double m_livePhase = 0.0;
    int m_marqueeScroll = -19;
    int m_marqueeTick = 0;

    bool m_screensaverEnabled = false;
    int m_screensaverTimeout = 15;
    int m_screensaverProfile = 1; // Profile 2 (Wave)
    int m_activeWorkProfile = 0;  // Profile 1 (Custom)
    bool m_screensaverActive = false;
    bool m_closeToTray = true;
    bool m_autostartEnabled = false;
    int m_liveAnimPreset = 0;
    bool m_liveAnimRunning = false;
    int m_musicMode = 0;
    bool m_musicRunning = false;
    int m_musicSensitivity = 100;
    int m_musicIntensity = 100;
    int m_musicColorMode = 0; // 0=default, 1=rainbow, 2=single color
    QColor m_musicColor = QColor(0, 180, 255);
    bool m_volumeOsdEnabled = true;
    bool m_volumeOsdActive = false;
    bool m_layoutFlagEnabled = true;
    bool m_layoutFlagOsdActive = false;
    int m_currentVolume = 20;
    bool m_currentMuted = false;
    QString m_marqueeText = QStringLiteral("MK170");
    bool m_marqueeRainbow = false;

    mk170::DeviceStatus m_status = mk170::DeviceStatus::NotFound;
    QString m_devicePath;
    QString m_statusDetail;
    QString m_firmwareVersion;

    bool m_busy = false;
    QString m_lastMessage;
    bool m_lastMessageError = false;

    std::array<mk170::KeyboardConfig, mk170::kProfileCount> m_profiles;
    std::array<mk170::KeyboardConfig, mk170::kProfileCount> m_savedProfiles;
    mk170::KeyboardConfig m_current;

    int m_customGroup = 0;
    std::array<QVector<QColor>, mk170::kCustomGroupCount> m_customColors;
    std::array<QVector<QColor>, mk170::kCustomGroupCount> m_savedCustomColors;

    QVector<uint32_t> m_keymap;
    QVector<uint32_t> m_savedKeymap;

    QColor m_paintColor = QColor(0, 180, 255);
    int m_selectedKey = 0; // Esc
};
