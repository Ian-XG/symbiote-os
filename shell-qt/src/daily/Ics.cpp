#include "Ics.h"

#include <QHash>
#include <QRegularExpression>
#include <QTimeZone>

static QString s(const char *t) { return QString::fromLatin1(t); }
static const char *const DAYS[] = {"MO", "TU", "WE", "TH", "FR", "SA", "SU"};

static QString plain(const QString &t)
{
    QString out;
    for (qsizetype i = 0; i < t.size(); ++i) {
        if (t[i] != u'\\' || i + 1 == t.size()) { out += t[i]; continue; }
        const QChar c = t[++i];
        out += c == u'n' || c == u'N' ? u'\n' : c;
    }
    return out;
}

static QString escaped(QString t)
{
    return t.replace(u'\\', s("\\\\")).replace(u';', s("\\;")).replace(u',', s("\\,")).replace(s("\r\n"), s("\\n")).replace(u'\n', s("\\n"));
}

/** "20270131T090000Z", "20270131", with the zone it was said to be in. */
static QDateTime when(const QString &v, const QString &zone, bool *day = nullptr)
{
    const QDate d = QDate::fromString(v.left(8), s("yyyyMMdd"));
    if (day)
        *day = v.size() == 8;
    if (!d.isValid())
        return {};
    if (v.size() < 15)
        return {d, QTime(0, 0)};
    const QTime t = QTime::fromString(v.mid(9, 6), s("HHmmss"));
    if (!t.isValid())
        return {};
    if (v.endsWith(u'Z'))
        return {d, t, QTimeZone::utc()};
    if (!zone.isEmpty()) {
        QTimeZone z(zone.toLatin1());
        if (!z.isValid())       // as Outlook calls them
            z = QTimeZone(QTimeZone::windowsIdToDefaultIanaId(zone.toLatin1()));
        if (z.isValid())
            return {d, t, z};
    }
    return {d, t};
}

/** "-P1DT2H30M" in seconds. */
static qint64 span(const QString &v, bool *ok)
{
    static const QRegularExpression re(s("^([+-]?)P(?:(\\d+)W)?(?:(\\d+)D)?(?:T(?:(\\d+)H)?(?:(\\d+)M)?(?:(\\d+)S)?)?$"));
    const auto m = re.match(v);
    *ok = m.hasMatch();
    const qint64 n = ((m.captured(2).toLongLong() * 7 + m.captured(3).toLongLong()) * 24 + m.captured(4).toLongLong()) * 3600
                     + m.captured(5).toLongLong() * 60 + m.captured(6).toLongLong();
    return m.captured(1) == QLatin1String("-") ? -n : n;
}

static Ics::Rule ruleOf(const QString &v, const QString &zone)
{
    Ics::Rule r;
    r.raw = v;
    for (const QString &part : v.split(u';', Qt::SkipEmptyParts)) {
        const QString k = part.section(u'=', 0, 0).toUpper(), x = part.section(u'=', 1);
        if (k == QLatin1String("FREQ")) {
            r.freq = x.toUpper();
        } else if (k == QLatin1String("INTERVAL")) {
            r.every = qBound(1, x.toInt(), 1000);
        } else if (k == QLatin1String("COUNT")) {
            r.count = qMax(0, x.toInt());
        } else if (k == QLatin1String("UNTIL")) {
            bool day = false;
            r.until = when(x, zone, &day);
            if (day) r.until.setTime(QTime(23, 59, 59));
        } else if (k == QLatin1String("BYDAY")) {
            for (const QString &d : x.split(u',')) {
                const int n = int(std::find_if(std::begin(DAYS), std::end(DAYS), [&](const char *c) { return d.right(2) == QLatin1String(c); }) - std::begin(DAYS));
                const int nth = d.chopped(qMin<qsizetype>(2, d.size())).toInt();
                if (n == 7 || (nth && r.nth && nth != r.nth) || nth < -1) { r.strange = true; continue; }
                r.days.append(n + 1);
                if (nth) r.nth = nth;
            }
        } else if (k != QLatin1String("WKST") && k != QLatin1String("BYMONTHDAY") && k != QLatin1String("BYMONTH")) {
            r.strange = true;
        }
    }
    if (!QStringList{s("DAILY"), s("WEEKLY"), s("MONTHLY"), s("YEARLY")}.contains(r.freq)) {
        r.freq.clear();
        r.strange = true;
    }
    return r;
}

QList<Ics::Event> Ics::parse(const QByteArray &file)
{
    // A long line goes on in the next, after a space.
    QByteArray all = file;
    all.replace("\r\n", "\n").replace('\r', '\n').replace("\n ", "").replace("\n\t", "");
    QList<Event> out, changed;
    QList<QDateTime> which;
    QStringList in;
    Event e;
    QDateTime instead;
    qint64 length = -1;
    bool gone = false;
    for (const QByteArray &bytes : all.split('\n')) {
        const QString line = QString::fromUtf8(bytes);
        // NAME;PARAM=x;PARAM="a:b":value
        qsizetype colon = -1;
        bool quoted = false;
        for (qsizetype i = 0; i < line.size() && colon < 0; ++i) {
            if (line[i] == u'"') quoted = !quoted;
            else if (line[i] == u':' && !quoted) colon = i;
        }
        if (colon < 1)
            continue;
        const QString head = line.left(colon), value = line.mid(colon + 1), name = head.section(u';', 0, 0).toUpper();
        QString zone;
        for (const QString &p : head.split(u';').mid(1))
            if (p.startsWith(QLatin1String("TZID="), Qt::CaseInsensitive))
                zone = p.mid(5).remove(u'"');
        if (name == QLatin1String("BEGIN")) {
            in.append(value.trimmed().toUpper());
            if (in.last() == QLatin1String("VEVENT")) {
                e = Event();
                instead = QDateTime();
                length = -1;
                gone = false;
                continue;
            }
        } else if (name == QLatin1String("END")) {
            const QString what = in.isEmpty() ? QString() : in.takeLast();
            if (what == QLatin1String("VEVENT")) {
                if (!e.start.isValid())
                    continue;
                if (!e.end.isValid() || e.end < e.start)
                    e.end = length >= 0 ? e.start.addSecs(length) : e.allDay ? e.start.addDays(1) : e.start;
                if (e.allDay && e.end <= e.start)
                    e.end = e.start.addDays(1);
                // One time of something that repeats, put somewhere else.
                if (instead.isValid()) {
                    changed.append(e);
                    which.append(instead);
                    if (gone) changed.last().start = QDateTime();
                } else if (!gone) {
                    out.append(e);
                }
                continue;
            }
        }
        if (!in.contains(QLatin1String("VEVENT")))
            continue;
        if (in.last() == QLatin1String("VALARM") || name == QLatin1String("END")) {
            bool ok = false;
            const qint64 t = name == QLatin1String("TRIGGER") && !head.contains(QLatin1String("RELATED=END")) ? span(value, &ok) : 0;
            if (ok && e.alarm == NONE)
                e.alarm = int(-t / 60);
            continue;
        }
        if (in.last() != QLatin1String("VEVENT"))
            continue;
        if (name == QLatin1String("UID")) e.uid = value.trimmed();
        else if (name == QLatin1String("SUMMARY")) e.title = plain(value);
        else if (name == QLatin1String("LOCATION")) e.place = plain(value);
        else if (name == QLatin1String("DESCRIPTION")) e.notes = plain(value);
        else if (name == QLatin1String("DTSTART")) e.start = when(value.trimmed(), zone, &e.allDay);
        else if (name == QLatin1String("DTEND")) e.end = when(value.trimmed(), zone);
        else if (name == QLatin1String("DURATION")) { bool ok; length = qMax<qint64>(0, span(value.trimmed(), &ok)); }
        else if (name == QLatin1String("RRULE")) e.rule = ruleOf(value.trimmed(), zone);
        else if (name == QLatin1String("EXDATE")) { for (const QString &d : value.trimmed().split(u',')) e.except.append(when(d, zone)); }
        else if (name == QLatin1String("RECURRENCE-ID")) instead = when(value.trimmed(), zone);
        else if (name == QLatin1String("STATUS") && value.trimmed() == QLatin1String("CANCELLED")) gone = true;
        else if (name != QLatin1String("DTSTAMP") && name != QLatin1String("SEQUENCE")) e.rest.append(line);
    }
    // Such a time leaves the series and is an event by itself.
    for (qsizetype i = 0; i < changed.size(); ++i) {
        for (Event &m : out)
            if (m.uid == changed[i].uid && !m.rule.freq.isEmpty())
                m.except.append(which[i]);
        if (!changed[i].start.isValid())
            continue;
        changed[i].uid += s("-") + which[i].toUTC().toString(s("yyyyMMddHHmmss"));
        changed[i].rule = Rule();
        out.append(changed[i]);
    }
    return out;
}

QString Ics::text(const Rule &r, bool allDay)
{
    if (!r.raw.isEmpty())
        return r.raw;
    if (r.freq.isEmpty())
        return {};
    QString t = s("FREQ=") + r.freq;
    if (r.every > 1) t += s(";INTERVAL=%1").arg(r.every);
    if (r.count) t += s(";COUNT=%1").arg(r.count);
    if (r.until.isValid())
        t += s(";UNTIL=") + (allDay ? r.until.date().toString(s("yyyyMMdd")) : r.until.toUTC().toString(s("yyyyMMdd'T'HHmmss'Z'")));
    if (!r.days.isEmpty()) {
        QStringList d;
        for (const int n : r.days) d << (r.nth ? QString::number(r.nth) : QString()) + s(DAYS[qBound(1, n, 7) - 1]);
        t += s(";BYDAY=") + d.join(u',');
    }
    return t;
}

QByteArray Ics::write(const QList<Event> &events)
{
    QByteArray out;
    const auto put = [&out](const QString &line) {
        QByteArray b = line.toUtf8();
        // No line has more than 75 bytes, and none is cut inside a letter.
        for (bool first = true; !b.isEmpty(); first = false) {
            qsizetype n = qMin<qsizetype>(b.size(), first ? 75 : 74);
            while (n < b.size() && (uchar(b[n]) & 0xC0) == 0x80) --n;
            out += (first ? "" : " ") + b.left(n) + "\r\n";
            b.remove(0, n);
        }
    };
    const auto time = [](const char *name, const QDateTime &t, const Event &e) {
        if (e.allDay)
            return s(name) + s(";VALUE=DATE:") + t.date().toString(s("yyyyMMdd"));
        // What repeats does so by the clock on the wall, which needs its zone.
        const QByteArray zone = t.timeZone().id();
        if (!e.rule.freq.isEmpty() && zone != "UTC" && QTimeZone::isTimeZoneIdAvailable(zone))
            return s(name) + s(";TZID=") + QString::fromLatin1(zone) + u':' + t.toString(s("yyyyMMdd'T'HHmmss"));
        return s(name) + u':' + t.toUTC().toString(s("yyyyMMdd'T'HHmmss'Z'"));
    };
    put(s("BEGIN:VCALENDAR")); put(s("VERSION:2.0")); put(s("PRODID:-//Symbiote OS//Calendar//EN"));
    const QString now = QDateTime::currentDateTimeUtc().toString(s("yyyyMMdd'T'HHmmss'Z'"));
    for (const Event &e : events) {
        put(s("BEGIN:VEVENT"));
        put(s("UID:") + e.uid);
        put(s("DTSTAMP:") + now);
        put(time("DTSTART", e.start, e));
        put(time("DTEND", e.end, e));
        put(s("SUMMARY:") + escaped(e.title));
        if (!e.place.isEmpty()) put(s("LOCATION:") + escaped(e.place));
        if (!e.notes.isEmpty()) put(s("DESCRIPTION:") + escaped(e.notes));
        const QString rule = text(e.rule, e.allDay);
        if (!rule.isEmpty()) put(s("RRULE:") + rule);
        for (const QDateTime &x : e.except) put(time("EXDATE", x, e));
        for (const QString &r : e.rest) put(r);
        if (e.alarm != NONE) {
            put(s("BEGIN:VALARM")); put(s("ACTION:DISPLAY")); put(s("DESCRIPTION:") + escaped(e.title));
            put(s("TRIGGER:%1PT%2M").arg(e.alarm > 0 ? s("-") : QString()).arg(qAbs(e.alarm)));
            put(s("END:VALARM"));
        }
        put(s("END:VEVENT"));
    }
    put(s("END:VCALENDAR"));
    return out;
}

QList<QDateTime> Ics::times(const Event &e, const QDate &from, const QDate &to)
{
    QList<QDateTime> out;
    if (!e.start.isValid() || from > to)
        return out;
    const QDateTime first(from, QTime(0, 0)), last(to.addDays(1), QTime(0, 0));
    const qint64 long_ = e.start.secsTo(e.end);
    const auto take = [&](const QDateTime &t) {
        // All day is that day wherever one is; the rest is a moment.
        const QDateTime a = e.allDay ? QDateTime(t.date(), QTime(0, 0)) : t, b = a.addSecs(qMax<qint64>(long_, 1));
        if (a >= last || b <= first)
            return;
        for (const QDateTime &x : e.except)
            if (e.allDay ? x.date() == t.date() : x == t)
                return;
        out.append(t);
    };
    const Rule &r = e.rule;
    if (r.freq.isEmpty()) {
        take(e.start);
        return out;
    }
    const QDate day = e.start.date();
    const QDate stop = to.addDays(2);
    int given = 0;
    const auto at = [&](const QDate &d) {       // false: no more after this
        if (d < day) return true;
        QDateTime t = e.start;
        t.setDate(d);
        if (r.until.isValid() && t > r.until) return false;
        if (r.count && given >= r.count) return false;
        ++given;
        take(t);
        return true;
    };
    // Straight to where it is looked for, unless the times have to be counted.
    const QDate near = r.count ? day : qMax(day, from.addDays(-long_ / 86400 - 2));
    if (r.freq == QLatin1String("DAILY")) {
        qint64 skip = day.daysTo(near) / r.every;
        for (QDate d = day.addDays(skip * r.every); d <= stop; d = d.addDays(r.every))
            if ((r.days.isEmpty() || r.days.contains(d.dayOfWeek())) && !at(d)) break;
    } else if (r.freq == QLatin1String("WEEKLY")) {
        QList<int> days = r.days.isEmpty() ? QList<int>{day.dayOfWeek()} : r.days;
        std::sort(days.begin(), days.end());
        const QDate monday = day.addDays(1 - day.dayOfWeek());
        const qint64 skip = monday.daysTo(near) / (7 * r.every);
        for (QDate w = monday.addDays(skip * 7 * r.every); w <= stop; w = w.addDays(7 * r.every))
            for (const int d : days)
                if (!at(w.addDays(d - 1))) return out;
    } else {
        const int step = (r.freq == QLatin1String("YEARLY") ? 12 : 1) * r.every;
        const QDate month(day.year(), day.month(), 1);
        const int skip = ((near.year() - month.year()) * 12 + near.month() - month.month()) / step;
        for (int i = qMax(0, skip); i < 12 * 4000; ++i) {
            const QDate m = month.addMonths(i * step);
            if (!m.isValid() || m > stop) break;
            QDate d(m.year(), m.month(), qMin(day.day(), 31));
            if (!r.days.isEmpty() && r.nth) {
                const int want = r.days.first();
                if (r.nth > 0) {
                    d = m.addDays((want - m.dayOfWeek() + 7) % 7 + 7 * (r.nth - 1));
                    if (d.month() != m.month()) d = QDate();
                } else {
                    const QDate end(m.year(), m.month(), m.daysInMonth());
                    d = end.addDays(-((end.dayOfWeek() - want + 7) % 7));
                }
            }
            // The 31st of a month without one is not a day.
            if (d.isValid() && !at(d)) break;
        }
    }
    return out;
}
