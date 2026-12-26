#include "volumemonitor.h"

#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

VolumeMonitor::VolumeMonitor(QObject *parent) : QObject(parent) {}

VolumeMonitor::~VolumeMonitor() {
    stopSubscriber();
    if (m_query) {
        m_query->kill();
        m_query->waitForFinished(300);
    }
}

void VolumeMonitor::setEnabled(bool on) {
    if (m_enabled == on)
        return;
    m_enabled = on;
    if (on) {
        m_initialized = false;
        startSubscriber();
        queryVolume(false);
    } else {
        stopSubscriber();
    }
    emit enabledChanged();
}

void VolumeMonitor::startSubscriber() {
    if (m_subscriber)
        return;
    if (QStandardPaths::findExecutable(QStringLiteral("pactl")).isEmpty()
        || QStandardPaths::findExecutable(QStringLiteral("wpctl")).isEmpty()) {
        return;
    }

    m_subscriber = new QProcess(this);
    connect(m_subscriber, &QProcess::readyReadStandardOutput,
            this, &VolumeMonitor::handleSubscriberOutput);
    m_subscriber->start(QStringLiteral("pactl"), QStringList{QStringLiteral("subscribe")});
}

void VolumeMonitor::stopSubscriber() {
    if (!m_subscriber)
        return;
    disconnect(m_subscriber, nullptr, this, nullptr);
    m_subscriber->terminate();
    if (!m_subscriber->waitForFinished(300))
        m_subscriber->kill();
    m_subscriber->deleteLater();
    m_subscriber = nullptr;
}

void VolumeMonitor::handleSubscriberOutput() {
    if (!m_subscriber)
        return;
    const QString out = QString::fromUtf8(m_subscriber->readAllStandardOutput());
    if (out.contains(QLatin1String("on sink"), Qt::CaseInsensitive))
        queryVolume(true);
}

void VolumeMonitor::queryVolume(bool notifyUser) {
    if (m_query && m_query->state() != QProcess::NotRunning) {
        m_pendingQuery = true;
        return;
    }
    if (QStandardPaths::findExecutable(QStringLiteral("wpctl")).isEmpty())
        return;

    if (!m_query) {
        m_query = new QProcess(this);
        connect(m_query, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &VolumeMonitor::handleVolumeReply);
    }
    m_query->setProperty("notifyUser", notifyUser);
    m_query->start(QStringLiteral("wpctl"),
                   QStringList{QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")});
}

void VolumeMonitor::handleVolumeReply(int exitCode, QProcess::ExitStatus exitStatus) {
    const bool notifyUser = m_query->property("notifyUser").toBool();
    const QString out = QString::fromUtf8(m_query->readAllStandardOutput()).trimmed();

    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        static const QRegularExpression re(QStringLiteral("Volume:\\s*([0-9]+(?:\\.[0-9]+)?)"));
        const auto m = re.match(out);
        if (m.hasMatch()) {
            const int pct = std::clamp(static_cast<int>(std::lround(m.captured(1).toDouble() * 100.0)), 0, 100);
            const bool muted = out.contains(QLatin1String("[MUTED]"), Qt::CaseInsensitive);
            const bool changed = (!m_initialized || pct != m_volume || muted != m_muted);
            m_volume = pct;
            m_muted = muted;
            if (changed) {
                emit volumeUpdated(m_volume, m_muted);
                if (m_initialized && notifyUser)
                    emit volumeChangedByUser(m_volume, m_muted);
            }
            m_initialized = true;
        }
    }

    if (m_pendingQuery && m_enabled) {
        m_pendingQuery = false;
        queryVolume(true);
    }
}
