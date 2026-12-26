#pragma once

#include <QObject>
#include <QProcess>

// Event-driven PipeWire/PulseAudio volume monitor using `pactl subscribe`
// and asynchronous `wpctl get-volume` queries (zero polling, no GUI blocking).
class VolumeMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(int volume READ volume NOTIFY volumeUpdated)
    Q_PROPERTY(bool muted READ muted NOTIFY volumeUpdated)

public:
    explicit VolumeMonitor(QObject *parent = nullptr);
    ~VolumeMonitor() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);

    int volume() const { return m_volume; }
    bool muted() const { return m_muted; }

signals:
    void enabledChanged();
    void volumeUpdated(int percent, bool muted);
    void volumeChangedByUser(int percent, bool muted);

private:
    void startSubscriber();
    void stopSubscriber();
    void queryVolume(bool notifyUser);
    void handleSubscriberOutput();
    void handleVolumeReply(int exitCode, QProcess::ExitStatus exitStatus);

    bool m_enabled = false;
    bool m_initialized = false;
    int m_volume = 0;
    bool m_muted = false;
    QProcess *m_subscriber = nullptr;
    QProcess *m_query = nullptr;
    bool m_pendingQuery = false;
};
