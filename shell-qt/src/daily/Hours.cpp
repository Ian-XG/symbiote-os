#include "Hours.h"

#include "Tones.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUuid>

namespace Hours {

QString file()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/symbiote/clock/clock.json");
}

QVariantMap read()
{
    QFile f(file());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1 << 20)
        return {};
    return QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
}

bool write(const QVariantMap &all)
{
    QDir().mkpath(QFileInfo(file()).path());
    QSaveFile f(file());
    const QByteArray b = QJsonDocument(QJsonObject::fromVariantMap(all)).toJson();
    return f.open(QIODevice::WriteOnly) && f.write(b) == b.size() && f.commit();
}

qint64 once(int h, int m, const QDateTime &now)
{
    for (int d = 0; d < 3; ++d) {
        const QDateTime t(now.date().addDays(d), QTime(h, m));
        if (t > now)
            return t.toMSecsSinceEpoch();
    }
    return 0;
}

qint64 next(const QVariantMap &a, const QDateTime &now)
{
    if (!a.value(QStringLiteral("on")).toBool())
        return 0;
    const QVariantList days = a.value(QStringLiteral("days")).toList();
    if (days.isEmpty()) {
        const qint64 at = a.value(QStringLiteral("at")).toLongLong();
        return at > now.toMSecsSinceEpoch() ? at : 0;
    }
    const QTime when(qBound(0, a.value(QStringLiteral("h")).toInt(), 23), qBound(0, a.value(QStringLiteral("m")).toInt(), 59));
    // Eight: today's may have rung already, and be for this day only.
    for (int d = 0; d < 8; ++d) {
        const QDate day = now.date().addDays(d);
        const bool wanted = std::any_of(days.begin(), days.end(), [&](const QVariant &v) { return v.toInt() == day.dayOfWeek(); });
        const QDateTime t(day, when);
        if (wanted && t > now)
            return t.toMSecsSinceEpoch();
    }
    return 0;
}

} // namespace Hours

static QString fresh() { return QUuid::createUuid().toString(QUuid::Id128).left(12); }

Clock::Clock(QObject *parent) : QObject(parent), m_all(Hours::read())
{
    if (!m_all.contains(QStringLiteral("zones")))
        m_all.insert(QStringLiteral("zones"), QStringList{QStringLiteral("America/New_York"), QStringLiteral("Europe/London"), QStringLiteral("Asia/Tokyo")});
    // For once, and that has been: off, so that it can be turned on again.
    QVariantList list = alarms();
    for (QVariant &v : list) {
        QVariantMap a = v.toMap();
        if (a.value(QStringLiteral("on")).toBool() && !Hours::next(a, QDateTime::currentDateTime())) {
            a.insert(QStringLiteral("on"), false);
            v = a;
        }
    }
    m_all.insert(QStringLiteral("alarms"), list);
}

QStringList Clock::tones() const { return Tones::names(); }
QString Clock::here() const { return QString::fromUtf8(QTimeZone::systemTimeZoneId()); }

void Clock::put(const QString &key, const QVariant &v)
{
    m_all.insert(key, v);
    if (!Hours::write(m_all))
        emit failed(QStringLiteral("It could not be kept: there is no room, or the folder is not yours."));
    emit changed();
}

int Clock::find(const QVariantList &in, const QString &id) const
{
    for (int i = 0; i < in.size(); ++i)
        if (in[i].toMap().value(QStringLiteral("id")).toString() == id)
            return i;
    return -1;
}

void Clock::setAlarm(const QVariantMap &alarm)
{
    QVariantMap a = alarm;
    if (a.value(QStringLiteral("id")).toString().isEmpty())
        a.insert(QStringLiteral("id"), fresh());
    a.insert(QStringLiteral("on"), true);
    a.insert(QStringLiteral("at"), Hours::once(a.value(QStringLiteral("h")).toInt(), a.value(QStringLiteral("m")).toInt(), QDateTime::currentDateTime()));
    QVariantList list = alarms();
    if (const int i = find(list, a.value(QStringLiteral("id")).toString()); i >= 0)
        list[i] = a;
    else
        list.append(a);
    const auto minute = [](const QVariant &v) { return v.toMap().value(QStringLiteral("h")).toInt() * 60 + v.toMap().value(QStringLiteral("m")).toInt(); };
    std::stable_sort(list.begin(), list.end(), [&](const QVariant &x, const QVariant &y) { return minute(x) < minute(y); });
    put(QStringLiteral("alarms"), list);
}

void Clock::turn(const QString &id, bool on)
{
    QVariantList list = alarms();
    const int i = find(list, id);
    if (i < 0)
        return;
    QVariantMap a = list[i].toMap();
    if (on)
        return setAlarm(a);
    a.insert(QStringLiteral("on"), false);
    list[i] = a;
    put(QStringLiteral("alarms"), list);
}

void Clock::dropAlarm(const QString &id)
{
    QVariantList list = alarms();
    if (const int i = find(list, id); i >= 0) {
        list.removeAt(i);
        put(QStringLiteral("alarms"), list);
    }
}

double Clock::rings(const QVariantMap &a) const { return double(Hours::next(a, QDateTime::currentDateTime())); }

void Clock::startTimer(double ms, const QString &name, const QString &tone)
{
    if (ms < 1000)
        return;
    QVariantList list = timers();
    list.append(QVariantMap{{"id", fresh()}, {"name", name}, {"length", ms}, {"tone", tone},
                            {"ends", double(QDateTime::currentMSecsSinceEpoch()) + ms}, {"left", 0}});
    put(QStringLiteral("timers"), list);
}

void Clock::holdTimer(const QString &id)
{
    QVariantList list = timers();
    const int i = find(list, id);
    if (i < 0)
        return;
    QVariantMap t = list[i].toMap();
    const double now = double(QDateTime::currentMSecsSinceEpoch());
    const double left = t.value(QStringLiteral("left")).toDouble();
    if (left > 0) {
        t.insert(QStringLiteral("ends"), now + left);
        t.insert(QStringLiteral("left"), 0);
    } else if (t.value(QStringLiteral("ends")).toDouble() > now) {
        t.insert(QStringLiteral("left"), t.value(QStringLiteral("ends")).toDouble() - now);
    } else {
        return;
    }
    list[i] = t;
    put(QStringLiteral("timers"), list);
}

void Clock::again(const QString &id)
{
    QVariantList list = timers();
    const int i = find(list, id);
    if (i < 0)
        return;
    QVariantMap t = list[i].toMap();
    t.insert(QStringLiteral("id"), fresh());        // what is ringing is the old one
    t.insert(QStringLiteral("left"), 0);
    t.insert(QStringLiteral("ends"), double(QDateTime::currentMSecsSinceEpoch()) + t.value(QStringLiteral("length")).toDouble());
    list[i] = t;
    put(QStringLiteral("timers"), list);
}

void Clock::dropTimer(const QString &id)
{
    QVariantList list = timers();
    if (const int i = find(list, id); i >= 0) {
        list.removeAt(i);
        put(QStringLiteral("timers"), list);
    }
}

// ── the world ──────────────────────────────────────────────────

void Clock::addZone(const QString &zone)
{
    QStringList z = zones();
    if (!QTimeZone::isTimeZoneIdAvailable(zone.toUtf8()) || z.contains(zone))
        return;
    z.append(zone);
    put(QStringLiteral("zones"), z);
}

void Clock::dropZone(const QString &zone)
{
    QStringList z = zones();
    if (z.removeAll(zone))
        put(QStringLiteral("zones"), z);
}

static QString cityOf(const QString &zone) { return zone.section(u'/', -1).replace(u'_', u' '); }
static QString landOf(const QTimeZone &z)
{
    const QLocale::Territory t = z.territory();
    return t == QLocale::AnyTerritory || t == QLocale::World ? QString() : QLocale::territoryToString(t);
}

QVariantMap Clock::about(const QString &zone, double ms) const
{
    const QTimeZone z(zone.toUtf8());
    if (!z.isValid())
        return {};
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(qint64(ms), Qt::UTC);
    const int off = z.offsetFromUtc(at) / 60;
    return {{"zone", zone}, {"city", cityOf(zone)}, {"land", landOf(z)}, {"offset", off},
            {"ahead", off - QTimeZone::systemTimeZone().offsetFromUtc(at) / 60}};
}

QVariantList Clock::find(const QString &text) const
{
    const QString t = text.trimmed();
    QList<QPair<int, QVariantMap>> hits;
    if (t.size() < 2)
        return {};
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const QByteArray &id : QTimeZone::availableTimeZoneIds()) {
        const QString zone = QString::fromUtf8(id);
        // The rest are other names for these, and UTC+3 and its like.
        if (!zone.contains(u'/') || zone.startsWith(QLatin1String("Etc/")) || zone.startsWith(QLatin1String("SystemV/")))
            continue;
        const QTimeZone z(id);
        const QString city = cityOf(zone), land = landOf(z);
        if (land.isEmpty())
            continue;
        const int rank = city.startsWith(t, Qt::CaseInsensitive) ? 0 : land.startsWith(t, Qt::CaseInsensitive) ? 1
            : city.contains(t, Qt::CaseInsensitive) || land.contains(t, Qt::CaseInsensitive) ? 2 : -1;
        if (rank >= 0)
            hits.append({rank, {{"zone", zone}, {"city", city}, {"land", land}, {"offset", z.offsetFromUtc(now) / 60}}});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QVariantList out;
    for (const auto &h : std::as_const(hits))
        if (out.size() < 40)
            out.append(h.second);
    return out;
}

// ── the stopwatch ──────────────────────────────────────────────

static double passed(const QVariantMap &w)
{
    const double began = w.value(QStringLiteral("began")).toDouble();
    return w.value(QStringLiteral("kept")).toDouble() + (began > 0 ? double(QDateTime::currentMSecsSinceEpoch()) - began : 0);
}

void Clock::startWatch()
{
    QVariantMap w = watch();
    if (w.value(QStringLiteral("began")).toDouble() > 0)
        return;
    w.insert(QStringLiteral("began"), double(QDateTime::currentMSecsSinceEpoch()));
    put(QStringLiteral("watch"), w);
}

void Clock::stopWatch()
{
    QVariantMap w = watch();
    w.insert(QStringLiteral("kept"), passed(w));
    w.insert(QStringLiteral("began"), 0);
    put(QStringLiteral("watch"), w);
}

void Clock::lap()
{
    QVariantMap w = watch();
    QVariantList l = w.value(QStringLiteral("laps")).toList();
    l.append(passed(w));
    w.insert(QStringLiteral("laps"), l);
    put(QStringLiteral("watch"), w);
}

void Clock::clearWatch() { put(QStringLiteral("watch"), QVariantMap()); }

void Clock::play(const QString &tone)
{
    hush();
    m_player.start(QStringLiteral("pw-play"), {Tones::file(tone)});
}

void Clock::hush()
{
    if (m_player.state() == QProcess::NotRunning)
        return;
    m_player.terminate();
    m_player.waitForFinished(300);
}
