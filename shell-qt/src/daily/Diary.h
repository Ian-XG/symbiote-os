#pragma once

#include "Ics.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantList>

/* The calendar: one .ics file of somebody's own, in
 * ~/.local/share/symbiote/calendar. The window writes it, and the desktop
 * reads it to remind (Bell.h). */
class Diary : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    /** Monday is 1, as the region has it. */
    Q_PROPERTY(int weekStarts READ weekStarts CONSTANT)

public:
    explicit Diary(QObject *parent = nullptr);

    static QString file();
    int count() const { return int(m_all.size()); }
    int weekStarts() const;

    /* Days are "2027-01-31" and hours are minutes of the day, all here. */
    /** By day: { day: [{ uid, day, began, title, place, allDay, from, to,
        first, last, repeats, start }] }, for `days` days. */
    Q_INVOKABLE QVariantMap days(const QString &from, int days) const;
    /** One of them, as the form has it: uid, title, place, notes, allDay, day,
        endDay, from, to, repeat, alarm (undefined for none). */
    Q_INVOKABLE QVariantMap one(const QString &uid, const QString &began) const;
    /** Keep it. `only` is the day of the one time to change, of many. */
    Q_INVOKABLE QString put(const QVariantMap &event, const QString &only = {});
    Q_INVOKABLE void drop(const QString &uid, const QString &only = {});
    Q_INVOKABLE void move(const QString &uid, const QString &began, const QString &to);
    /** Take back the last thing done. */
    Q_INVOKABLE void undo();
    /** "Lunch with Ana 14:00-15:30" on `day`, as put() takes it. */
    Q_INVOKABLE static QVariantMap understand(const QString &text, const QString &day);
    /** "9", "930", "9:30", "9pm" in minutes, or -1. */
    Q_INVOKABLE static int hour(const QString &text);
    /** What comes next that has `text`. */
    Q_INVOKABLE QVariantList find(const QString &text) const;
    /** { count, fresh, first: [title], no } of a file that may be taken in. */
    Q_INVOKABLE QVariantMap look(const QString &path) const;
    Q_INVOKABLE QString take(const QString &path);
    Q_INVOKABLE QString give(const QString &path) const;

signals:
    void changed();

private:
    void read();
    QString keep();
    Ics::Event *by(const QString &uid);
    QVariantMap seen(const Ics::Event &e, const QDateTime &start) const;

    QList<Ics::Event> m_all, m_before;
    QFileSystemWatcher m_watch;
};
