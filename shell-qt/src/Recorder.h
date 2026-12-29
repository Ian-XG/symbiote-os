#pragma once

#include "Awake.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#include <csignal>

/* The screen as a film: started, seen on the bar for as long as it runs, and
 * stopped there. Without sound, because a microphone that is on should have
 * been asked for. */
class Recorder : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool on READ on NOTIFY changed)
    /** "0:42" */
    Q_PROPERTY(QString time READ time NOTIFY changed)

public:
    explicit Recorder(QObject *parent = nullptr) : QObject(parent)
    {
        m_tick.setInterval(1000);
        connect(&m_tick, &QTimer::timeout, this, &Recorder::changed);
        connect(&m_run, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart)
                return;
            m_tick.stop();
            m_awake.release();
            emit changed();
            emit failed(QStringLiteral("The recorder could not be started"));
        });
        connect(&m_run, &QProcess::finished, this, [this] {
            m_tick.stop();
            m_awake.release();
            emit changed();
            if (QFileInfo(m_path).size() > 0)
                emit saved(m_path);
            else
                emit failed(QStringLiteral("Nothing could be recorded"));
        });
    }
    ~Recorder() override
    {
        // Killed, it would leave a film without an end, which nothing plays.
        m_run.disconnect(this);
        if (on()) {
            stop();
            if (!m_run.waitForFinished(3000))
                m_run.kill();
        }
    }

    bool on() const { return m_run.state() != QProcess::NotRunning; }
    QString time() const
    {
        const qint64 s = on() ? m_since.secsTo(QDateTime::currentDateTime()) : 0;
        return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    }

    Q_INVOKABLE void toggle(const QString &screen) { on() ? stop() : start(screen); }
    Q_INVOKABLE void stop()
    {
        if (m_run.processId() > 0)
            ::kill(pid_t(m_run.processId()), SIGINT);
    }

signals:
    void changed();
    void saved(const QString &path);
    void failed(const QString &why);

private:
    void start(const QString &screen)
    {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
        if (dir.isEmpty())
            dir = QDir::homePath() + QStringLiteral("/Videos");
        QDir().mkpath(dir);
        m_path = dir + QStringLiteral("/symbiote-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) + QStringLiteral(".mp4");
        QStringList args{QStringLiteral("-f"), m_path, QStringLiteral("-x"), QStringLiteral("yuv420p")};
        if (!screen.isEmpty())
            args << QStringLiteral("-o") << screen;
        m_run.setStandardOutputFile(QProcess::nullDevice());
        m_run.setStandardErrorFile(QProcess::nullDevice());
        m_since = QDateTime::currentDateTime();
        m_run.start(QStringLiteral("wf-recorder"), args);
        m_tick.start();
        m_awake.hold(QStringLiteral("The screen is being recorded"));
        emit changed();
    }

    QProcess m_run;
    QTimer m_tick;
    QDateTime m_since;
    QString m_path;
    Awake m_awake{QStringLiteral("Symbiote OS")};
};
