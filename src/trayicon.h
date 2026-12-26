#pragma once

#include <QDBusObjectPath>
#include <QObject>
#include <QString>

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
    void toggleWindowRequested();
    void toggleScreensaverRequested();
    void quitRequested();

private:
    bool m_registered = false;
};
