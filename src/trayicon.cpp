#include "trayicon.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QStandardPaths>

TrayIcon::TrayIcon(QObject *parent) : QObject(parent) {}

TrayIcon::~TrayIcon() {
    if (m_registered)
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/StatusNotifierItem"));
}

QString TrayIcon::iconThemePath() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QStringLiteral("/icons/hicolor/scalable/apps");
}

bool TrayIcon::registerInTray() {
    if (m_registered)
        return true;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return false;

    const QString path = QStringLiteral("/StatusNotifierItem");
    if (!bus.registerObject(path, this,
                            QDBusConnection::ExportAllProperties
                                | QDBusConnection::ExportAllSlots)) {
        return false;
    }

    QDBusInterface watcher(QStringLiteral("org.kde.StatusNotifierWatcher"),
                           QStringLiteral("/StatusNotifierWatcher"),
                           QStringLiteral("org.kde.StatusNotifierWatcher"),
                           bus);
    if (!watcher.isValid()) {
        bus.unregisterObject(path);
        return false;
    }

    const QDBusMessage reply = watcher.call(QStringLiteral("RegisterStatusNotifierItem"),
                                            bus.baseService());
    if (reply.type() == QDBusMessage::ErrorMessage) {
        bus.unregisterObject(path);
        return false;
    }

    m_registered = true;
    return true;
}

void TrayIcon::Activate(int, int) {
    emit toggleWindowRequested();
}

void TrayIcon::SecondaryActivate(int, int) {
    emit toggleScreensaverRequested();
}

void TrayIcon::ContextMenu(int, int) {
    emit toggleWindowRequested();
}

void TrayIcon::Scroll(int, const QString &) {}
