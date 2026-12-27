#pragma once

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>

struct DBusMenuLayoutItem {
    int id = 0;
    QVariantMap properties;
    QList<QDBusVariant> children;
};
Q_DECLARE_METATYPE(DBusMenuLayoutItem)

struct DBusMenuGroupItem {
    int id = 0;
    QVariantMap properties;
};
Q_DECLARE_METATYPE(DBusMenuGroupItem)
using DBusMenuGroupList = QList<DBusMenuGroupItem>;
Q_DECLARE_METATYPE(DBusMenuGroupList)

QDBusArgument &operator<<(QDBusArgument &arg, const DBusMenuLayoutItem &item);
const QDBusArgument &operator>>(const QDBusArgument &arg, DBusMenuLayoutItem &item);
QDBusArgument &operator<<(QDBusArgument &arg, const DBusMenuGroupItem &item);
const QDBusArgument &operator>>(const QDBusArgument &arg, DBusMenuGroupItem &item);

// Minimal com.canonical.dbusmenu server mounted at /MenuBar for StatusNotifierItem hosts.
class TrayMenu : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.dbusmenu")

    Q_PROPERTY(uint Version READ version CONSTANT)
    Q_PROPERTY(QString TextDirection READ textDirection CONSTANT)
    Q_PROPERTY(QString Status READ status CONSTANT)
    Q_PROPERTY(QStringList IconThemePath READ iconThemePath CONSTANT)

public:
    explicit TrayMenu(QObject *parent = nullptr);

    uint version() const { return 3; }
    QString textDirection() const { return QStringLiteral("ltr"); }
    QString status() const { return QStringLiteral("normal"); }
    QStringList iconThemePath() const { return {}; }

public slots:
    uint GetLayout(int parentId, int recursionDepth, const QStringList &propertyNames,
                   DBusMenuLayoutItem &layout);
    DBusMenuGroupList GetGroupProperties(const QList<int> &ids, const QStringList &propertyNames);
    QDBusVariant GetProperty(int id, const QString &name);
    void Event(int id, const QString &eventId, const QDBusVariant &data, uint timestamp);
    QList<int> EventGroup(const QList<QVariant> &events);
    bool AboutToShow(int id);
    QList<int> AboutToShowGroup(const QList<int> &ids, QList<int> &idErrors);

signals:
    void LayoutUpdated(uint revision, int parent);
    void ItemsPropertiesUpdated(const DBusMenuGroupList &updatedProps,
                                const DBusMenuGroupList &removedProps);

    void toggleWindowRequested();
    void toggleScreensaverRequested();
    void quitRequested();

private:
    QVariantMap propertiesFor(int id) const;
    uint m_revision = 1;
};

// Minimal org.kde.StatusNotifierItem implementation over Qt6::DBus so the app
// stays on QGuiApplication without pulling in QtWidgets.
class TrayIcon : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")

    Q_PROPERTY(QString Category READ category CONSTANT)
    Q_PROPERTY(QString Id READ id CONSTANT)
    Q_PROPERTY(QString Title READ title CONSTANT)
    Q_PROPERTY(QString Status READ status CONSTANT)
    Q_PROPERTY(QString IconName READ iconName CONSTANT)
    Q_PROPERTY(QString IconThemePath READ iconThemePath CONSTANT)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu CONSTANT)
    Q_PROPERTY(QDBusObjectPath Menu READ menu CONSTANT)
    Q_PROPERTY(bool registered READ isRegistered NOTIFY registrationChanged)

public:
    explicit TrayIcon(QObject *parent = nullptr);
    ~TrayIcon() override;

    bool registerInTray();
    bool isRegistered() const { return m_registered; }

    QString category() const { return QStringLiteral("Hardware"); }
    QString id() const { return QStringLiteral("mk170"); }
    QString title() const { return QStringLiteral("MK170"); }
    QString status() const { return QStringLiteral("Active"); }
    QString iconName() const { return QStringLiteral("mk170"); }
    QString iconThemePath() const;
    bool itemIsMenu() const { return false; }
    QDBusObjectPath menu() const { return QDBusObjectPath(QStringLiteral("/MenuBar")); }

public slots:
    void Activate(int x, int y);
    void SecondaryActivate(int x, int y);
    void ContextMenu(int x, int y);
    void Scroll(int delta, const QString &orientation);

signals:
    void registrationChanged(bool registered);
    void toggleWindowRequested();
    void toggleScreensaverRequested();
    void quitRequested();

private:
    void ensureWatcher(const QDBusConnection &bus);
    void setRegistered(bool registered);
    bool registerObjects(QDBusConnection &bus);
    void unregisterObjects();

    bool m_registered = false;
    bool m_objectsRegistered = false;
    TrayMenu *m_menu = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;
};
