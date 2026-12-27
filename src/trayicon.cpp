#include "trayicon.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QStandardPaths>

QDBusArgument &operator<<(QDBusArgument &arg, const DBusMenuLayoutItem &item) {
    arg.beginStructure();
    arg << item.id << item.properties << item.children;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, DBusMenuLayoutItem &item) {
    arg.beginStructure();
    arg >> item.id >> item.properties >> item.children;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const DBusMenuGroupItem &item) {
    arg.beginStructure();
    arg << item.id << item.properties;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, DBusMenuGroupItem &item) {
    arg.beginStructure();
    arg >> item.id >> item.properties;
    arg.endStructure();
    return arg;
}

// --- TrayMenu ---

TrayMenu::TrayMenu(QObject *parent) : QObject(parent) {
    qDBusRegisterMetaType<DBusMenuLayoutItem>();
    qDBusRegisterMetaType<DBusMenuGroupItem>();
    qDBusRegisterMetaType<DBusMenuGroupList>();
}

QVariantMap TrayMenu::propertiesFor(int id) const {
    switch (id) {
    case 0:
        return {{"children-display", QStringLiteral("submenu")}};
    case 1:
        return {{"label", tr("MK170")}, {"enabled", true}, {"visible", true}};
    case 2:
        return {{"label", tr("Test screensaver")}, {"enabled", true}, {"visible", true}};
    case 3:
        return {{"type", QStringLiteral("separator")}, {"visible", true}};
    case 4:
        return {{"label", tr("Quit")}, {"enabled", true}, {"visible", true}};
    default:
        return {};
    }
}

uint TrayMenu::GetLayout(int parentId, int, const QStringList &, DBusMenuLayoutItem &layout) {
    layout.id = parentId;
    layout.properties = propertiesFor(parentId);
    layout.children.clear();
    if (parentId == 0) {
        for (int childId : {1, 2, 3, 4}) {
            DBusMenuLayoutItem child;
            child.id = childId;
            child.properties = propertiesFor(childId);
            layout.children.append(QDBusVariant(QVariant::fromValue(child)));
        }
    }
    return m_revision;
}

DBusMenuGroupList TrayMenu::GetGroupProperties(const QList<int> &ids, const QStringList &) {
    DBusMenuGroupList out;
    const QList<int> target = ids.isEmpty() ? QList<int>{1, 2, 3, 4} : ids;
    for (int id : target)
        out.append({id, propertiesFor(id)});
    return out;
}

QDBusVariant TrayMenu::GetProperty(int id, const QString &name) {
    return QDBusVariant(propertiesFor(id).value(name));
}

void TrayMenu::Event(int id, const QString &eventId, const QDBusVariant &, uint) {
    if (eventId != QLatin1String("clicked"))
        return;
    switch (id) {
    case 1:
        emit toggleWindowRequested();
        break;
    case 2:
        emit toggleScreensaverRequested();
        break;
    case 4:
        emit quitRequested();
        break;
    default:
        break;
    }
}

QList<int> TrayMenu::EventGroup(const QList<QVariant> &) {
    return {};
}

bool TrayMenu::AboutToShow(int) {
    return false;
}

QList<int> TrayMenu::AboutToShowGroup(const QList<int> &, QList<int> &idErrors) {
    idErrors.clear();
    return {};
}

// --- TrayIcon ---

TrayIcon::TrayIcon(QObject *parent) : QObject(parent), m_menu(new TrayMenu(this)) {
    connect(m_menu, &TrayMenu::toggleWindowRequested, this, &TrayIcon::toggleWindowRequested);
    connect(m_menu, &TrayMenu::toggleScreensaverRequested, this, &TrayIcon::toggleScreensaverRequested);
    connect(m_menu, &TrayMenu::quitRequested, this, &TrayIcon::quitRequested);
}

TrayIcon::~TrayIcon() {
    unregisterObjects();
}

QString TrayIcon::iconThemePath() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QStringLiteral("/icons/hicolor/scalable/apps");
}

void TrayIcon::ensureWatcher(const QDBusConnection &bus) {
    if (m_watcher)
        return;
    const QString watcherService = QStringLiteral("org.kde.StatusNotifierWatcher");
    m_watcher = new QDBusServiceWatcher(watcherService, bus,
                                        QDBusServiceWatcher::WatchForRegistration
                                            | QDBusServiceWatcher::WatchForUnregistration,
                                        this);
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this](const QString &) {
        registerInTray();
    });
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &) {
        setRegistered(false);
    });
}

void TrayIcon::setRegistered(bool registered) {
    if (m_registered == registered)
        return;
    m_registered = registered;
    emit registrationChanged(m_registered);
}

bool TrayIcon::registerObjects(QDBusConnection &bus) {
    if (m_objectsRegistered)
        return true;

    const QString sniPath = QStringLiteral("/StatusNotifierItem");
    const QString menuPath = QStringLiteral("/MenuBar");

    if (!bus.registerObject(menuPath, m_menu,
                            QDBusConnection::ExportAllProperties
                                | QDBusConnection::ExportAllSlots
                                | QDBusConnection::ExportAllSignals)) {
        return false;
    }

    if (!bus.registerObject(sniPath, this,
                            QDBusConnection::ExportAllProperties
                                | QDBusConnection::ExportAllSlots)) {
        bus.unregisterObject(menuPath);
        return false;
    }

    m_objectsRegistered = true;
    return true;
}

void TrayIcon::unregisterObjects() {
    if (!m_objectsRegistered)
        return;
    auto bus = QDBusConnection::sessionBus();
    bus.unregisterObject(QStringLiteral("/MenuBar"));
    bus.unregisterObject(QStringLiteral("/StatusNotifierItem"));
    m_objectsRegistered = false;
}

bool TrayIcon::registerInTray() {
    if (m_registered)
        return true;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return false;

    // Start watching before checking the watcher so there is no gap if it spawns mid-call.
    ensureWatcher(bus);

    if (!registerObjects(bus))
        return false;

    QDBusInterface watcher(QStringLiteral("org.kde.StatusNotifierWatcher"),
                           QStringLiteral("/StatusNotifierWatcher"),
                           QStringLiteral("org.kde.StatusNotifierWatcher"),
                           bus);
    if (!watcher.isValid()) {
        setRegistered(false);
        return false;
    }

    const QDBusMessage reply = watcher.call(QStringLiteral("RegisterStatusNotifierItem"),
                                            bus.baseService());
    if (reply.type() == QDBusMessage::ErrorMessage) {
        setRegistered(false);
        return false;
    }

    setRegistered(true);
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
