#pragma once

#include "Above.h"

#include <QDateTime>
#include <QFile>
#include <QLocale>
#include <QObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

/* When the drive the backups are on is plugged in, and the last one is not of
 * today, it is offered. Only then: about a drive in a drawer there is nothing
 * to be done, and being told so every day teaches people not to read. */
class Reminder : public QObject
{
    Q_OBJECT
public:
    explicit Reminder(Above *above, QObject *parent = nullptr) : QObject(parent), m_above(above)
    {
        connect(&m_look, &QTimer::timeout, this, &Reminder::look);
        m_look.start(10000);
        connect(above, &Above::answered, this, [](const QString &id, int which) {
            if (id == QLatin1String("backup") && which == 1)
                QProcess::startDetached(QStringLiteral("symbiote-app"), {QStringLiteral("backup"), QStringLiteral("--now")});
        });
    }

private:
    void look()
    {
        const QSettings last(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                 + QStringLiteral("/symbiote/backup/last.ini"), QSettings::IniFormat);
        const QString place = last.value(QStringLiteral("place")).toString();
        const bool here = !place.isEmpty() && QFile::exists(place + QStringLiteral("/Symbiote Backup/config"));
        if (here == m_here || !m_above->available())
            return;
        m_here = here;
        if (!here)
            return m_above->withdraw(QStringLiteral("backup"));
        const QDateTime then = QDateTime::fromMSecsSinceEpoch(last.value(QStringLiteral("when")).toLongLong());
        const qint64 days = then.daysTo(QDateTime::currentDateTime());
        if (then.secsTo(QDateTime::currentDateTime()) < 20 * 3600)
            return;
        m_above->ask(QStringLiteral("backup"),
                     QStringLiteral("Your last backup is %1, and “%2” is here.")
                         .arg(days < 2 ? QStringLiteral("from yesterday") : QStringLiteral("%1 days old").arg(days),
                              last.value(QStringLiteral("name")).toString()),
                     {QStringLiteral("Not now"), QStringLiteral("Back up now")});
    }

    Above *m_above;
    QTimer m_look;
    bool m_here = false;
};
