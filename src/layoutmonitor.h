#pragma once

#include <QColor>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QVector>

// Event-driven Hyprland keyboard layout monitor using .socket2.sock
// (activelayout>> events) and an initial async `hyprctl devices -j` query.
class LayoutMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString activeKeymap READ activeKeymap NOTIFY layoutChanged)
    Q_PROPERTY(QString languageCode READ languageCode NOTIFY layoutChanged)
    Q_PROPERTY(bool available READ available NOTIFY layoutChanged)

public:
    explicit LayoutMonitor(QObject *parent = nullptr);
    ~LayoutMonitor() override;

    QString activeKeymap() const { return m_activeKeymap; }
    QString languageCode() const { return m_languageCode; }
    bool available() const { return m_available; }

    static QString classifyLayout(const QString &keymap);
    static void applyFlagOverlay(QVector<QColor> &frame, const QString &languageCode);

signals:
    void layoutChanged(const QString &languageCode, const QString &keymap);

private:
    void queryInitialLayout();
    void handleQueryFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void connectEventSocket();
    void handleSocketData();
    void setKeymap(const QString &keymap);

    QProcess *m_query = nullptr;
    QLocalSocket *m_socket = nullptr;
    QByteArray m_buffer;
    QString m_mainKeyboardName;
    QString m_activeKeymap;
    QString m_languageCode;
    bool m_available = false;
};
