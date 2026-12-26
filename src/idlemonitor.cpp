#include "idlemonitor.h"

#include "ext-idle-notify-v1-client-protocol.h"

#include <wayland-client.h>

#include <QGuiApplication>
#include <algorithm>
#include <cstring>

namespace {

void registryGlobal(void *data, wl_registry *registry, uint32_t name,
                    const char *interface, uint32_t version) {
    static_cast<IdleMonitor *>(data)->handleGlobal(registry, name, interface, version);
}

void registryGlobalRemove(void *, wl_registry *, uint32_t) {}

const wl_registry_listener kRegistryListener = {
    registryGlobal,
    registryGlobalRemove,
};

void notificationIdled(void *data, ext_idle_notification_v1 *) {
    static_cast<IdleMonitor *>(data)->handleIdled();
}

void notificationResumed(void *data, ext_idle_notification_v1 *) {
    static_cast<IdleMonitor *>(data)->handleResumed();
}

const ext_idle_notification_v1_listener kIdleListener = {
    notificationIdled,
    notificationResumed,
};

} // namespace

IdleMonitor::IdleMonitor(QObject *parent) : QObject(parent) {
    // Only connect when running on a Wayland display (skip offscreen tests).
    if (QGuiApplication::platformName().contains("wayland", Qt::CaseInsensitive)
        || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        if (QGuiApplication::platformName() == "offscreen")
            return;
        m_display = wl_display_connect(nullptr);
        if (!m_display)
            return;
        m_registry = wl_display_get_registry(m_display);
        wl_registry_add_listener(m_registry, &kRegistryListener, this);
        wl_display_roundtrip(m_display);

        const int fd = wl_display_get_fd(m_display);
        m_notifierFd = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_notifierFd, &QSocketNotifier::activated, this, &IdleMonitor::processEvents);

        m_available = (m_seat != nullptr && m_notifier != nullptr);
    }
}

IdleMonitor::~IdleMonitor() {
    teardownNotification();
    if (m_notifier)
        ext_idle_notifier_v1_destroy(m_notifier);
    if (m_seat)
        wl_seat_destroy(m_seat);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_display)
        wl_display_disconnect(m_display);
}

void IdleMonitor::handleGlobal(wl_registry *registry, uint32_t name,
                               const char *interface, uint32_t version) {
    if (std::strcmp(interface, wl_seat_interface.name) == 0 && !m_seat) {
        m_seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
    } else if (std::strcmp(interface, ext_idle_notifier_v1_interface.name) == 0 && !m_notifier) {
        const uint32_t bindVer = std::min<uint32_t>(version, 1);
        m_notifier = static_cast<ext_idle_notifier_v1 *>(
            wl_registry_bind(registry, name, &ext_idle_notifier_v1_interface, bindVer));
    }
}

void IdleMonitor::handleIdled() {
    if (m_idle)
        return;
    m_idle = true;
    emit idleChanged();
    emit becameIdle();
}

void IdleMonitor::handleResumed() {
    if (!m_idle)
        return;
    m_idle = false;
    emit idleChanged();
    emit resumed();
}

void IdleMonitor::configure(bool enabled, int timeoutMinutes) {
    const int clamped = std::clamp(timeoutMinutes, 1, 60);
    if (m_enabled == enabled && m_timeoutMinutes == clamped)
        return;
    m_enabled = enabled;
    m_timeoutMinutes = clamped;
    recreateNotification();
}

void IdleMonitor::teardownNotification() {
    if (m_notification) {
        ext_idle_notification_v1_destroy(m_notification);
        m_notification = nullptr;
    }
    if (m_idle) {
        m_idle = false;
        emit idleChanged();
    }
}

void IdleMonitor::recreateNotification() {
    teardownNotification();
    if (!m_available || !m_enabled || !m_display)
        return;
    const uint32_t ms = static_cast<uint32_t>(m_timeoutMinutes) * 60u * 1000u;
    m_notification = ext_idle_notifier_v1_get_idle_notification(m_notifier, ms, m_seat);
    ext_idle_notification_v1_add_listener(m_notification, &kIdleListener, this);
    wl_display_flush(m_display);
}

void IdleMonitor::processEvents() {
    if (!m_display)
        return;
    if (wl_display_dispatch(m_display) < 0) {
        m_notifierFd->setEnabled(false);
        m_available = false;
        emit availableChanged();
    }
}
