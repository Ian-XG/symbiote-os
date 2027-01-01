#include "Diary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUuid>

static QString s(const char *t) { return QString::fromLatin1(t); }
static QString name(const QDate &d) { return d.toString(Qt::ISODate); }
static QDate date(const QString &t) { return QDate::fromString(t, Qt::ISODate); }

QString Diary::file() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + s("/symbiote/calendar/calendar.ics"); }

Diary::Diary(QObject *parent) : QObject(parent)
{
    const QString dir = QFileInfo(file()).path();
    QDir().mkpath(dir);
    m_watch.addPath(dir);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &Diary::read);
    read();
}

int Diary::weekStarts() const { return QLocale().firstDayOfWeek(); }

void Diary::read()
{
    QFile f(file());
    if (f.open(QIODevice::ReadOnly))
        m_all = Ics::parse(f.readAll());
    emit changed();
}

QString Diary::keep()
{
    QSaveFile f(file());
    const QByteArray b = Ics::write(m_all);
    if (!f.open(QIODevice::WriteOnly) || f.write(b) != b.size() || !f.commit())
        return s("The calendar could not be saved: %1").arg(f.errorString());
    emit changed();
    return {};
}

Ics::Event *Diary::by(const QString &uid)
{
    for (Ics::Event &e : m_all)
        if (e.uid == uid) return &e;
    return nullptr;
}

/** Which of its times began on that day, here. */
static QDateTime timeOn(const Ics::Event &e, const QString &began)
{
    const QDate d = date(began);
    for (const QDateTime &t : Ics::times(e, d, d))
        if ((e.allDay ? t.date() : t.toLocalTime().date()) == d) return t;
    return {};
}

QVariantMap Diary::seen(const Ics::Event &e, const QDateTime &t) const
{
    const QDateTime a = e.allDay ? t : t.toLocalTime();
    return {{"uid", e.uid}, {"began", name(a.date())}, {"title", e.title}, {"place", e.place}, {"notes", e.notes}, {"allDay", e.allDay},
            {"repeats", !e.rule.freq.isEmpty()}, {"start", double(a.toMSecsSinceEpoch())}};
}

QVariantMap Diary::days(const QString &fromDay, int n) const
{
    const QDate from = date(fromDay), to = from.addDays(qBound(1, n, 400) - 1);
    QMap<QDate, QVariantList> by;
    for (const Ics::Event &e : m_all) {
        for (const QDateTime &t : Ics::times(e, from, to)) {
            const QDateTime a = e.allDay ? t : t.toLocalTime(), b = a.addSecs(e.start.secsTo(e.end));
            // One that ends at midnight is not in the day that begins then.
            const QDate last = b > a ? b.addMSecs(-1).date() : a.date();
            QVariantMap it = seen(e, t);
            for (QDate d = qMax(from, a.date()); d <= qMin(to, last); d = d.addDays(1)) {
                it[s("day")] = name(d);
                it[s("first")] = d == a.date();
                it[s("last")] = d == last;
                it[s("from")] = d == a.date() ? a.time().msecsSinceStartOfDay() / 60000 : 0;
                it[s("to")] = d == b.date() ? b.time().msecsSinceStartOfDay() / 60000 : 1440;
                by[d].append(it);
            }
        }
    }
    QVariantMap out;
    for (auto i = by.begin(); i != by.end(); ++i) {
        std::stable_sort(i->begin(), i->end(), [](const QVariant &x, const QVariant &y) {
            const QVariantMap a = x.toMap(), b = y.toMap();
            const bool fa = a[s("allDay")].toBool() || !a[s("first")].toBool(), fb = b[s("allDay")].toBool() || !b[s("first")].toBool();
            return fa != fb ? fa : a[s("start")].toDouble() < b[s("start")].toDouble();
        });
        out.insert(name(i.key()), *i);
    }
    return out;
}

static QString repeatOf(const Ics::Event &e)
{
    const Ics::Rule &r = e.rule;
    if (r.freq.isEmpty()) return r.strange ? s("other") : QString();
    const int own = e.start.date().dayOfWeek();
    if (!r.strange && !r.count && !r.until.isValid()) {
        if (r.freq == QLatin1String("DAILY") && r.every == 1 && r.days.isEmpty()) return s("daily");
        if (r.freq == QLatin1String("WEEKLY") && r.every == 1 && r.days == QList<int>{1, 2, 3, 4, 5}) return s("weekdays");
        if (r.freq == QLatin1String("WEEKLY") && r.every <= 2 && (r.days.isEmpty() || r.days == QList<int>{own})) return r.every == 1 ? s("weekly") : s("fortnight");
        if (r.freq == QLatin1String("MONTHLY") && r.every == 1 && !r.nth) return s("monthly");
        if (r.freq == QLatin1String("YEARLY") && r.every == 1 && !r.nth) return s("yearly");
    }
    return s("other");
}

static Ics::Rule ruleFor(const QString &repeat)
{
    Ics::Rule r;
    if (repeat == QLatin1String("daily")) r.freq = s("DAILY");
    else if (repeat == QLatin1String("weekdays")) { r.freq = s("WEEKLY"); r.days = {1, 2, 3, 4, 5}; }
    else if (repeat == QLatin1String("weekly") || repeat == QLatin1String("fortnight")) { r.freq = s("WEEKLY"); r.every = repeat == QLatin1String("weekly") ? 1 : 2; }
    else if (repeat == QLatin1String("monthly")) r.freq = s("MONTHLY");
    else if (repeat == QLatin1String("yearly")) r.freq = s("YEARLY");
    return r;
}

QVariantMap Diary::one(const QString &uid, const QString &began) const
{
    for (const Ics::Event &e : m_all) {
        if (e.uid != uid) continue;
        QDateTime t = timeOn(e, began);
        if (!t.isValid()) t = e.start;
        const QDateTime a = e.allDay ? t : t.toLocalTime(), b = a.addSecs(e.start.secsTo(e.end));
        QVariantMap m = seen(e, t);
        m[s("day")] = name(a.date());
        m[s("endDay")] = name(e.allDay ? b.date().addDays(-1) : b.date());
        m[s("from")] = a.time().msecsSinceStartOfDay() / 60000;
        m[s("to")] = b.time().msecsSinceStartOfDay() / 60000;
        m[s("repeat")] = repeatOf(e);
        m[s("alarm")] = e.alarm == Ics::NONE ? QVariant() : QVariant(e.alarm);
        return m;
    }
    return {};
}

QString Diary::put(const QVariantMap &m, const QString &only)
{
    const QDate day = date(m.value(s("day")).toString());
    if (!day.isValid())
        return s("That day does not exist.");
    const QString uid = m.value(s("uid")).toString(), fresh = QUuid::createUuid().toString(QUuid::WithoutBraces) + s("@symbiote");
    m_before = m_all;
    Ics::Event *was = uid.isEmpty() ? nullptr : by(uid), e = was ? *was : Ics::Event();
    const bool many = was && !was->rule.freq.isEmpty();
    e.title = m.value(s("title")).toString().simplified();
    if (e.title.isEmpty()) e.title = s("No name");
    e.place = m.value(s("place")).toString().simplified();
    e.notes = m.value(s("notes")).toString();
    const bool whole = m.value(s("allDay")).toBool();
    const QVariant alarm = m.value(s("alarm"));
    e.alarm = alarm.isValid() && !alarm.isNull() ? alarm.toInt() : Ics::NONE;

    QDate end = date(m.value(s("endDay")).toString());
    if (!end.isValid() || end < day) end = day;
    const int from = qBound(0, m.value(s("from")).toInt(), 1439), to = qBound(0, m.value(s("to")).toInt(), 1440);
    QDateTime a(day, whole ? QTime(0, 0) : QTime(from / 60, from % 60)), b(end, whole ? QTime(0, 0) : QTime(to / 60 % 24, to % 60));
    if (whole || to == 1440) b = b.addDays(1);
    if (b < a) b = b.addDays(1);            // from 23:00 to 1:00
    a.setTimeZone(QTimeZone::systemTimeZone());
    b.setTimeZone(QTimeZone::systemTimeZone());

    const QString repeat = m.value(s("repeat")).toString();
    if (many && !only.isEmpty()) {
        // This time leaves the rest and is an event by itself.
        was->except.append(timeOn(*was, only));
        e.uid = fresh;
        e.rule = Ics::Rule();
        e.except.clear();
    } else {
        if (many) {
            // All of them move by as much as the one in the form did.
            const QDateTime t = timeOn(*was, m.value(s("began")).toString());
            if (t.isValid()) {
                const QDate began = was->allDay ? t.date() : t.toLocalTime().date();
                const QDate base = was->allDay ? was->start.date() : was->start.toLocalTime().date();
                const qint64 off = began.daysTo(base);
                const qint64 shift = a.secsTo(b);
                a = a.addDays(off);
                b = a.addSecs(shift);
            }
            if (a.toLocalTime() != was->start.toLocalTime())
                e.except.clear();
        }
        if (repeat != QLatin1String("other") && (!was || repeat != repeatOf(*was)))
            e.rule = ruleFor(repeat);
        // Every Monday, moved to a Tuesday, is every Tuesday.
        else if (was && e.rule.days.size() == 1 && !e.rule.nth && a.date() != was->start.date())
            e.rule = ruleFor(repeat);
    }
    e.start = a;
    e.end = b;
    e.allDay = whole;
    if (e.uid.isEmpty()) e.uid = fresh;
    if (was && e.uid == uid) *was = e; else m_all.append(e);
    return keep();
}

void Diary::drop(const QString &uid, const QString &only)
{
    Ics::Event *e = by(uid);
    if (!e) return;
    m_before = m_all;
    if (!only.isEmpty() && !e->rule.freq.isEmpty())
        e->except.append(timeOn(*e, only));
    else
        m_all.removeIf([&uid](const Ics::Event &x) { return x.uid == uid; });
    keep();
}

void Diary::move(const QString &uid, const QString &began, const QString &to)
{
    QVariantMap m = one(uid, began);
    const qint64 by_ = date(began).daysTo(date(to));
    if (m.isEmpty() || !by_) return;
    m[s("day")] = to;
    m[s("endDay")] = name(date(m[s("endDay")].toString()).addDays(by_));
    put(m, m[s("repeats")].toBool() ? began : QString());
}

void Diary::undo()
{
    std::swap(m_all, m_before);
    keep();
}

int Diary::hour(const QString &text)
{
    static const QRegularExpression re(s("^(\\d{1,2})(?:[:.h]?(\\d{2}))?\\s*(am|pm|a|p|h)?$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text.trimmed());
    if (!m.hasMatch()) return -1;
    int h = m.captured(1).toInt();
    const int min = m.captured(2).toInt();
    const QString half = m.captured(3).toLower();
    if (half.startsWith(u'p') || half.startsWith(u'a')) {
        if (h < 1 || h > 12) return -1;
        h = h % 12 + (half.startsWith(u'p') ? 12 : 0);
    }
    return h > 24 || min > 59 || (h == 24 && min) ? -1 : h * 60 + min;
}

QVariantMap Diary::understand(const QString &text, const QString &day)
{
    QVariantMap m{{"title", text.simplified()}, {"day", day}, {"endDay", day}, {"allDay", true}, {"from", 540}, {"to", 600}, {"repeat", QString()}};
    // A number by itself is not an hour: "Room 12" is a place.
    static const QRegularExpression re(s("(?:^|\\s)(?:at |from |a las |@ ?)?"
        "(\\d{1,2}(?:[:.]\\d{2})(?:\\s?[ap]m)?|\\d{1,2}\\s?[ap]m|(?<=at )\\d{1,2}|(?<=las )\\d{1,2}|(?<=@)\\d{1,2})"
        "(?:\\s?(?:-|\\x{2013}|to|a)\\s?(\\d{1,2}(?:[:.]\\d{2})?(?:\\s?[ap]m)?))?(?=\\s|$|,)"), QRegularExpression::CaseInsensitiveOption);
    const auto x = re.match(m[s("title")].toString());
    const int from = x.hasMatch() ? hour(x.captured(1)) : -1;
    if (from < 0 || from >= 1440) return m;
    const int to = x.captured(2).isEmpty() ? -1 : hour(x.captured(2));
    const QString t = m[s("title")].toString();
    const QString rest = (t.left(x.capturedStart()) + u' ' + t.mid(x.capturedEnd())).simplified();
    if (!rest.isEmpty()) m[s("title")] = rest;
    m[s("allDay")] = false;
    m[s("from")] = from;
    m[s("to")] = to >= 0 ? to : (from + 60) % 1440;
    m[s("alarm")] = 15;
    return m;
}

QVariantList Diary::find(const QString &text) const
{
    const QStringList words = text.simplified().split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return {};
    QVariantList out;
    const QDate today = QDate::currentDate();
    for (const Ics::Event &e : m_all) {
        const QString all = e.title + u'\n' + e.place + u'\n' + e.notes;
        if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return all.contains(w, Qt::CaseInsensitive); }))
            continue;
        // The next time, or the last one there was.
        const QList<QDateTime> next = Ics::times(e, today, today.addDays(400));
        QVariantMap m = seen(e, next.isEmpty() ? e.start : next.first());
        m[s("past")] = next.isEmpty();
        out.append(m);
    }
    std::sort(out.begin(), out.end(), [](const QVariant &x, const QVariant &y) {
        const QVariantMap a = x.toMap(), b = y.toMap();
        const bool pa = a[s("past")].toBool(), pb = b[s("past")].toBool();
        const double da = a[s("start")].toDouble(), db = b[s("start")].toDouble();
        return pa != pb ? pb : pa ? da > db : da < db;
    });
    return out.mid(0, 60);
}

static QList<Ics::Event> from(const QString &path, QString *no)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (20 << 20)) {
        *no = s("That file could not be read.");
        return {};
    }
    QList<Ics::Event> got = Ics::parse(f.readAll());
    if (got.isEmpty()) *no = s("There are no events in that file.");
    return got;
}

QVariantMap Diary::look(const QString &path) const
{
    QString no;
    const QList<Ics::Event> got = from(path, &no);
    int fresh = 0;
    QStringList first;
    for (const Ics::Event &e : got) {
        fresh += std::none_of(m_all.begin(), m_all.end(), [&e](const Ics::Event &x) { return !e.uid.isEmpty() && x.uid == e.uid; });
        if (first.size() < 4) first << e.title + s(", ") + QLocale(QLocale::English).toString((e.allDay ? e.start : e.start.toLocalTime()).date(), s("d MMMM yyyy"));
    }
    return {{"count", got.size()}, {"fresh", fresh}, {"first", first}, {"no", no}};
}

QString Diary::take(const QString &path)
{
    QString no;
    QList<Ics::Event> got = from(path, &no);
    if (got.isEmpty()) return no;
    m_before = m_all;
    for (Ics::Event &e : got) {
        if (e.uid.isEmpty()) e.uid = QUuid::createUuid().toString(QUuid::WithoutBraces) + s("@symbiote");
        // The same one again is a newer telling of it.
        if (Ics::Event *was = by(e.uid)) *was = e; else m_all.append(e);
    }
    return keep();
}

QString Diary::give(const QString &path) const
{
    QSaveFile f(path);
    const QByteArray b = Ics::write(m_all);
    return f.open(QIODevice::WriteOnly) && f.write(b) == b.size() && f.commit() ? QString() : f.errorString();
}
