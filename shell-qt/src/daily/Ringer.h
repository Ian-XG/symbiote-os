#pragma once

#include "../Above.h"
#include "Hours.h"
#include "Tones.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLocale>
#include <QProcess>
#include <QTimer>

/* Rings what the clock was told to ring. In the desktop, which is there as long
 * as somebody is, and not in the window, which they may have closed. */
class Ringer : public QObject
{
    Q_OBJECT
public:
    explicit Ringer(Above *above, QObject *parent = nullptr) : QObject(parent), m_above(above), m_looked(QDateTime::currentDateTime())
    {
        m_look.setSingleShot(true);
        m_look.setTimerType(Qt::PreciseTimer);
        connect(&m_look, &QTimer::timeout, this, &Ringer::look);
        m_enough.setSingleShot(true);
        connect(&m_enough, &QTimer::timeout, this, &Ringer::giveUp);
        const auto again = [this] { watch(); m_look.start(50); };
        connect(&m_files, &QFileSystemWatcher::fileChanged, this, again);
        connect(&m_files, &QFileSystemWatcher::directoryChanged, this, again);
        connect(&m_player, &QProcess::finished, this, [this](int, QProcess::ExitStatus how) {
            if (!m_ringing.isEmpty() && how == QProcess::NormalExit)
                QTimer::singleShot(300, this, &Ringer::sound);
        });
        connect(above, &Above::answered, this, &Ringer::answered);
        watch();
        look();
    }
    ~Ringer() override { m_ringing.clear(); quiet(); }

private:
    struct Rung { QString id, text, tone; bool timer = false; qint64 due = 0; };
    static constexpr int SNOOZE = 9 * 60000, LATE = 10 * 60000, ENOUGH = 5 * 60000;

    void watch()
    {
        const QString f = Hours::file(), dir = QFileInfo(f).path();
        QDir().mkpath(dir);
        if (!m_files.directories().contains(dir))
            m_files.addPath(dir);
        if (QFile::exists(f) && !m_files.files().contains(f))
            m_files.addPath(f);
    }

    /* Everything that fell due since the last time it looked. After a sleep that
       is a long while, and what was missed is said instead of rung. */
    void look()
    {
        const QDateTime now = QDateTime::currentDateTime();
        if (now < m_looked)                     // the clock was put back
            m_looked = now;
        qint64 soonest = now.toMSecsSinceEpoch() + 20000;
        const auto due = [&](qint64 at, const Rung &r) {
            if (at <= 0)
                return;
            if (at <= now.toMSecsSinceEpoch())
                ring(r, at, now.toMSecsSinceEpoch() - at > LATE);
            else
                soonest = qMin(soonest, at);
        };
        const QVariantMap all = Hours::read();
        for (const QVariant &v : all.value(QStringLiteral("alarms")).toList()) {
            const QVariantMap a = v.toMap();
            const qint64 at = Hours::next(a, m_looked);
            const QString name = a.value(QStringLiteral("name")).toString();
            due(at, {a.value(QStringLiteral("id")).toString(),
                     hour(at) + QStringLiteral("  ") + (name.isEmpty() ? QStringLiteral("Alarm") : name),
                     a.value(QStringLiteral("tone")).toString(), false, at});
        }
        for (const QVariant &v : all.value(QStringLiteral("timers")).toList()) {
            const QVariantMap t = v.toMap();
            const qint64 at = qint64(t.value(QStringLiteral("ends")).toDouble());
            const QString name = t.value(QStringLiteral("name")).toString();
            if (t.value(QStringLiteral("left")).toDouble() <= 0 && at > m_looked.toMSecsSinceEpoch())
                due(at, {t.value(QStringLiteral("id")).toString(),
                         name.isEmpty() ? QStringLiteral("The timer is done") : QStringLiteral("%1: time is up").arg(name),
                         t.value(QStringLiteral("tone")).toString(), true, at});
        }
        for (qsizetype i = m_later.size() - 1; i >= 0; --i) {
            const Rung r = m_later[i];
            if (r.due <= now.toMSecsSinceEpoch())
                m_later.removeAt(i);
            due(r.due, r);
        }
        m_looked = now;
        m_look.start(int(qBound(qint64(20), soonest - QDateTime::currentMSecsSinceEpoch(), qint64(20000))));
    }

    static QString hour(qint64 at) { return QDateTime::fromMSecsSinceEpoch(at).toString(QStringLiteral("HH:mm")); }

    void ring(const Rung &r, qint64 at, bool missed)
    {
        if (missed) {
            m_above->message(QStringLiteral("Missed at %1 while the computer slept: %2").arg(hour(at), r.text), true);
            return;
        }
        m_ringing.insert(r.id, r);
        m_above->ask(QStringLiteral("ring:") + r.id, r.text,
                     {r.timer ? QStringLiteral("One more minute") : QStringLiteral("Snooze"), QStringLiteral("Stop")});
        m_enough.start(ENOUGH);
        sound();
    }

    void sound()
    {
        if (m_ringing.isEmpty() || m_player.state() != QProcess::NotRunning)
            return;
        m_player.start(QStringLiteral("pw-play"), {Tones::file(m_ringing.cbegin().value().tone)});
    }

    void quiet()
    {
        if (!m_ringing.isEmpty())
            return;
        m_enough.stop();
        if (m_player.state() != QProcess::NotRunning) {
            m_player.terminate();
            m_player.waitForFinished(300);
        }
    }

    void answered(const QString &id, int which)
    {
        if (!id.startsWith(QLatin1String("ring:")) || !m_ringing.contains(id.mid(5)))
            return;
        Rung r = m_ringing.take(id.mid(5));
        quiet();
        if (which == 0) {
            r.due = QDateTime::currentMSecsSinceEpoch() + (r.timer ? 60000 : SNOOZE);
            m_later.append(r);
            m_look.start(20);
        }
    }

    void giveUp()
    {
        for (const Rung &r : std::as_const(m_ringing)) {
            m_above->withdraw(QStringLiteral("ring:") + r.id);
            m_above->message(QStringLiteral("Nobody answered: %1").arg(r.text), true);
        }
        m_ringing.clear();
        quiet();
    }

    Above *m_above;
    QFileSystemWatcher m_files;
    QTimer m_look, m_enough;
    QDateTime m_looked;
    QHash<QString, Rung> m_ringing;
    QList<Rung> m_later;
    QProcess m_player;
};
