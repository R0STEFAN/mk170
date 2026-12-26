#pragma once

#include <QObject>
#include <QSocketNotifier>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct ext_idle_notifier_v1;
struct ext_idle_notification_v1;

// Event-driven Wayland idle detector using ext-idle-notify-v1.
// Uses zero polling and needs no /dev/input permissions.
class IdleMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool idle READ isIdle NOTIFY idleChanged)

public:
    explicit IdleMonitor(QObject *parent = nullptr);
    ~IdleMonitor() override;

    bool available() const { return m_available; }
    bool isIdle() const { return m_idle; }

    void configure(bool enabled, int timeoutMinutes);

    // Public so Wayland C callbacks can reach them.
    void handleGlobal(wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    void handleIdled();
    void handleResumed();

signals:
    void availableChanged();
    void idleChanged();
    void becameIdle();
    void resumed();

private:
    void teardownNotification();
    void recreateNotification();
    void processEvents();

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    ext_idle_notifier_v1 *m_notifier = nullptr;
    ext_idle_notification_v1 *m_notification = nullptr;
    QSocketNotifier *m_notifierFd = nullptr;

    bool m_available = false;
    bool m_enabled = false;
    bool m_idle = false;
    int m_timeoutMinutes = 15;
};
