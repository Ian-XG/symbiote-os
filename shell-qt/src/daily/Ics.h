#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

/* Events, and the iCalendar files (RFC 5545) that every calendar reads and
 * writes. What a file says and nothing here understands is kept with the event
 * and written back. */
namespace Ics {

constexpr int NONE = INT_MIN;

struct Rule {
    QString freq;               // DAILY, WEEKLY, MONTHLY, YEARLY, or nothing
    int every = 1, count = 0;
    QDateTime until;
    QList<int> days;            // Monday is 1
    int nth = 0;                // of the month: the 2nd Monday, or -1 the last
    bool strange = false;       // says more than is followed here
    QString raw;                // as it came
};

struct Event {
    QString uid, title, place, notes;
    QDateTime start, end;       // in the event's own zone; `end` is not part of it
    bool allDay = false;
    Rule rule;
    QList<QDateTime> except;
    int alarm = NONE;           // minutes before the start; less than 0 is after
    QStringList rest;           // what was not understood
};

QList<Event> parse(const QByteArray &file);
QByteArray write(const QList<Event> &events);

/** When it starts, each time that it touches the days from `from` to `to`. */
QList<QDateTime> times(const Event &e, const QDate &from, const QDate &to);

/** A rule's text, for RRULE. */
QString text(const Rule &r, bool allDay);

} // namespace Ics
