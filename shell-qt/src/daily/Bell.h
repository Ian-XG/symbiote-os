#pragma once

#include "../Above.h"
#include "Diary.h"
#include "Tones.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

/* Reminds of what is in the calendar, with its window closed. */
class Bell : public QObject
{
    Q_OBJECT
public:
    explicit Bell(Above *above, QObject *parent = nullptr) : QObject(parent), m_above(above)
    {
        // Since when: what fell due with the computer off is told on coming back.
        const QDateTime now = QDateTime::currentDateTime();
        QFile f(mark());
        m_looked = f.open(QIODevice::ReadOnly) ? QDateTime::fromMSecsSinceEpoch(f.readAll().trimmed().toLongLong()) : now;
        if (m_looked > now || m_looked < now.addDays(-2)) m_looked = now;
        connect(&m_tick, &QTimer::timeout, this, &Bell::look);
        connect(above, &Above::answered, this, [this](const QString &id, int which) {
            if (!id.startsWith(QLatin1String("day:"))) return;
            const QString text = m_open.take(id);
            if (which == 0)
                m_later.append({id, text, QDateTime::currentDateTime().addSecs(600)});
        });
        m_tick.start(15000);
        QTimer::singleShot(4000, this, &Bell::look);
    }
    ~Bell() override { remember(true); }

private:
    struct Later { QString id, text; QDateTime at; };
    static QString mark()
    {
        return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/symbiote/reminded");
    }
    void remember(bool now = false)
    {
        if (!now && m_kept.isValid() && m_kept.secsTo(m_looked) < 300) return;
        QDir().mkpath(QFileInfo(mark()).path());
        QFile f(mark());
        if (f.open(QIODevice::WriteOnly)) f.write(QByteArray::number(m_looked.toMSecsSinceEpoch()));
        m_kept = m_looked;
    }
    void look()
    {
        const QDateTime now = QDateTime::currentDateTime(), since = qMin(m_looked, now);
        const QFileInfo f(Diary::file());
        if (f.exists() && f.lastModified() != m_read) {
            QFile in(f.filePath());
            if (in.open(QIODevice::ReadOnly)) {
                m_all = Ics::parse(in.readAll());
                m_read = f.lastModified();
            }
        }
        for (const Ics::Event &e : std::as_const(m_all)) {
            if (e.alarm == Ics::NONE) continue;
            const QDate around = since.addSecs(qint64(e.alarm) * 60).date();
            for (const QDateTime &t : Ics::times(e, around.addDays(-1), now.addSecs(qint64(e.alarm) * 60).date().addDays(1))) {
                const QDateTime start = e.allDay ? QDateTime(t.date(), QTime(0, 0)) : t.toLocalTime(), due = start.addSecs(-qint64(e.alarm) * 60);
                if (due <= since || due > now || start.addSecs(e.start.secsTo(e.end)) < now) continue;
                const qint64 off = now.date().daysTo(start.date());
                const QString day = off == 0 ? QStringLiteral("today") : off == 1 ? QStringLiteral("tomorrow") : start.toString(QStringLiteral("ddd d MMM"));
                tell(QStringLiteral("day:%1:%2").arg(e.uid, start.toString(Qt::ISODate)),
                     e.title + (e.allDay ? QStringLiteral(", ") + day : QStringLiteral(", %1 at %2").arg(day, start.toString(QStringLiteral("HH:mm"))))
                         + (e.place.isEmpty() ? QString() : QStringLiteral(", ") + e.place));
            }
        }
        for (qsizetype i = m_later.size() - 1; i >= 0; --i)
            if (m_later[i].at <= now) {
                const Later l = m_later.takeAt(i);
                tell(l.id, l.text);
            }
        m_looked = now;
        remember();
    }
    void tell(const QString &id, const QString &text)
    {
        m_open.insert(id, text);
        m_above->ask(id, text, {QStringLiteral("In 10 minutes"), QStringLiteral("Done")});
        QProcess::startDetached(QStringLiteral("pw-play"), {Tones::file(QStringLiteral("Glass"))});
        remember(true);
    }

    Above *m_above;
    QTimer m_tick;
    QDateTime m_looked, m_kept, m_read;
    QList<Ics::Event> m_all;
    QHash<QString, QString> m_open;
    QList<Later> m_later;
};
