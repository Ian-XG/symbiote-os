#include "Survive.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QtEndian>
#include <QtMath>

static QString s(const char *t) { return QString::fromLatin1(t); }

Survive::Survive(QObject *parent) : QObject(parent)
{
    look();
    connect(&m_tick, &QTimer::timeout, this, &Survive::look);
    m_tick.start(5000);
    connect(&m_player, &QProcess::stateChanged, this, &Survive::soundingChanged);
    connect(&m_player, &QProcess::finished, this, [this](int code) {
        if (m_again && !code) m_player.start();
    });
}

void Survive::look()
{
    const QDir all(qEnvironmentVariable("SYMBIOTE_SYS", s("/sys")) + s("/class/power_supply"));
    double now = 0, full = 0, made = 0, watts = 0, percent = 0;
    int packs = 0;
    bool mains = false, filling = false;
    for (const QString &name : all.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto text = [&](const char *what) {
            QFile f(all.filePath(name + u'/' + s(what)));
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
        };
        const auto number = [&](const char *what) { return text(what).toDouble() / 1e6; };
        const QString type = text("type");
        if (type != s("Battery")) { mains |= text("online") == s("1"); continue; }
        // That of a mouse says so; one that is not in its place says that.
        if (text("scope") == s("Device") || text("present") == s("0")) continue;
        ++packs;
        percent += text("capacity").toDouble();
        filling |= text("status") == s("Charging") || text("status") == s("Full");
        const double volts = number("voltage_min_design") > 0 ? number("voltage_min_design") : number("voltage_now");
        const bool energy = !text("energy_full").isEmpty();
        now += energy ? number("energy_now") : number("charge_now") * volts;
        full += energy ? number("energy_full") : number("charge_full") * volts;
        made += energy ? number("energy_full_design") : number("charge_full_design") * volts;
        // Some drivers count what goes out as less than nothing.
        watts += qAbs(text("power_now").isEmpty() ? number("current_now") * number("voltage_now") : number("power_now"));
    }
    QVariantMap b{{s("there"), packs > 0}, {s("mains"), mains || filling || !packs}};
    if (packs) {
        b[s("percent")] = full > 0 ? qRound(100 * qMin(1.0, now / full)) : qRound(percent / packs);
        b[s("wh")] = now;
        b[s("full")] = full;
        b[s("watts")] = watts;
        b[s("left")] = !b[s("mains")].toBool() && watts > 0.3 ? qRound(now / watts * 60) : 0;
        b[s("health")] = made > 0 && full > 0 ? qRound(100 * qMin(1.0, full / made)) : 0;
    }
    if (b != m_battery) { m_battery = b; emit batteryChanged(); }
}

// ── the sky ────────────────────────────────────────────────────

namespace {
double turn(double d) { d = std::fmod(d, 360); return d < 0 ? d + 360 : d; }
struct Sun { double decl, equation; };      // degrees; minutes the sundial is ahead
/* The low-precision formulas of the Astronomical Almanac: to a minute or so
 * for two centuries round 2000, which is nearer than any horizon is flat. */
Sun sunAt(double jd)
{
    const double t = (jd - 2451545.0) / 36525;
    const double mean = turn(280.46646 + t * (36000.76983 + t * 0.0003032)), anomaly = qDegreesToRadians(357.52911 + t * (35999.05029 - 0.0001537 * t));
    const double e = 0.016708634 - t * (0.000042037 + 0.0000001267 * t);
    const double c = std::sin(anomaly) * (1.914602 - t * (0.004817 + 0.000014 * t)) + std::sin(2 * anomaly) * (0.019993 - 0.000101 * t) + std::sin(3 * anomaly) * 0.000289;
    const double omega = qDegreesToRadians(125.04 - 1934.136 * t);
    const double lon = qDegreesToRadians(mean + c - 0.00569 - 0.00478 * std::sin(omega));
    const double tilt = qDegreesToRadians(23.439291 - 0.0130042 * t + 0.00256 * std::cos(omega));
    const double y = std::pow(std::tan(tilt / 2), 2), l0 = qDegreesToRadians(mean);
    const double eq = y * std::sin(2 * l0) - 2 * e * std::sin(anomaly) + 4 * e * y * std::sin(anomaly) * std::cos(2 * l0)
        - 0.5 * y * y * std::sin(4 * l0) - 1.25 * e * e * std::sin(2 * anomaly);
    return {qRadiansToDegrees(std::asin(std::sin(tilt) * std::sin(lon))), 4 * qRadiansToDegrees(eq)};
}
double julian(double ms) { return ms / 86400000.0 + 2440587.5; }
} // namespace

QVariantMap Survive::sky(double lat, double lon, const QDateTime &when)
{
    const double la = qDegreesToRadians(qBound(-89.9, lat, 89.9));
    // The day there is there: midnight UTC of the calendar day that `when` is in.
    const double day = double(QDateTime(when.date(), QTime(0, 0), Qt::UTC).toMSecsSinceEpoch());
    const auto noon = [&] {
        double m = 720 - 4 * lon;
        for (int i = 0; i < 2; ++i) m = 720 - 4 * lon - sunAt(julian(day + m * 60000)).equation;
        return m;
    }();
    /** When its middle is `below` degrees under the horizon, before (-1) or after (1) noon. */
    const auto cross = [&](double below, int side) {
        double m = noon + side * 360;
        for (int i = 0; i < 4; ++i) {
            const Sun u = sunAt(julian(day + m * 60000));
            const double d = qDegreesToRadians(u.decl);
            const double c = (std::sin(qDegreesToRadians(-below)) - std::sin(la) * std::sin(d)) / (std::cos(la) * std::cos(d));
            if (c < -1 || c > 1) return qQNaN();
            m = 720 - 4 * lon - u.equation + side * 4 * qRadiansToDegrees(std::acos(c));
        }
        return day + m * 60000;
    };
    const double now = double(when.toMSecsSinceEpoch());
    const Sun u = sunAt(julian(now));
    const double minutes = std::fmod(now / 60000, 1440) + u.equation + 4 * lon;
    const double hour = qDegreesToRadians(minutes / 4 - 180), d = qDegreesToRadians(u.decl);
    const double up = std::asin(qBound(-1.0, std::sin(la) * std::sin(d) + std::cos(la) * std::cos(d) * std::cos(hour), 1.0));
    const double side = std::atan2(-std::sin(hour), std::tan(d) * std::cos(la) - std::sin(la) * std::cos(hour));

    // The moon, from one that was new: within half a day, which is what a phase is.
    const double days = std::fmod(std::fmod(julian(now) - 2451550.26, 29.530588853) + 29.530588853, 29.530588853);
    static const char *const names[] = {"New moon", "Waxing crescent", "First quarter", "Waxing gibbous", "Full moon", "Waning gibbous", "Last quarter", "Waning crescent"};
    return {{s("rise"), cross(0.833, -1)}, {s("set"), cross(0.833, 1)}, {s("dawn"), cross(6, -1)}, {s("dusk"), cross(6, 1)}, {s("noon"), day + noon * 60000},
            {s("up"), qRadiansToDegrees(up)}, {s("at"), turn(qRadiansToDegrees(side))},
            {s("day"), days}, {s("lit"), (1 - std::cos(2 * M_PI * days / 29.530588853)) / 2}, {s("moon"), s(names[int(days / 29.530588853 * 8 + 0.5) % 8])}};
}

// ── Morse ──────────────────────────────────────────────────────

static const QHash<QChar, QString> &signsOf()
{
    static const QHash<QChar, QString> all = [] {
        QHash<QChar, QString> h;
        const char *const letters[] = {".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--",
                                       "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
        const char *const digits[] = {"-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----."};
        for (int i = 0; i < 26; ++i) h.insert(QChar('A' + i), s(letters[i]));
        for (int i = 0; i < 10; ++i) h.insert(QChar('0' + i), s(digits[i]));
        const std::pair<char, const char *> others[] = {{'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'\'', ".----."}, {'!', "-.-.--"}, {'/', "-..-."}, {'(', "-.--."},
            {')', "-.--.-"}, {':', "---..."}, {';', "-.-.-."}, {'=', "-...-"}, {'+', ".-.-."}, {'-', "-....-"}, {'"', ".-..-."}, {'@', ".--.-."}};
        for (const auto &[c, m] : others) h.insert(QLatin1Char(c), s(m));
        h.insert(QChar(0xd1), s("--.--"));      // Ñ
        return h;
    }();
    return all;
}

QString Survive::toMorse(const QString &text)
{
    QStringList words;
    for (const QString &w : text.toUpper().simplified().split(u' ', Qt::SkipEmptyParts)) {
        QStringList l;
        for (const QChar c : w) {
            QString m = signsOf().value(c);
            if (m.isEmpty() && c.decompositionTag() != QChar::NoDecomposition) m = signsOf().value(c.decomposition().at(0));
            if (!m.isEmpty()) l << m;
        }
        if (!l.isEmpty()) words << l.join(u' ');
    }
    return words.join(s(" / "));
}

QString Survive::fromMorse(const QString &signs)
{
    QString out, t = signs;
    t.replace(QChar(0xb7), u'.').replace(QChar(0x2022), u'.').replace(u'_', u'-').replace(QChar(0x2013), u'-').replace(QChar(0x2014), u'-').replace(u'|', u'/').replace(u'/', s(" / "));
    for (const QString &m : t.split(u' ', Qt::SkipEmptyParts)) {
        if (m == u'/') { if (!out.isEmpty() && !out.endsWith(u' ')) out += u' '; continue; }
        const QChar c = signsOf().key(m);
        out += c.isNull() ? QChar(u'?') : c;
    }
    return out.trimmed();
}

QVariantList Survive::beats(const QString &signs)
{
    QVariantList out;
    for (const QString &w : signs.split(u'/', Qt::SkipEmptyParts)) {
        for (const QString &l : w.split(u' ', Qt::SkipEmptyParts)) {
            for (const QChar c : l) out << (c == u'-' ? 3 : 1) << 1;
            if (!out.isEmpty()) out.last() = 3;
        }
        if (!out.isEmpty()) out.last() = 7;
    }
    return out;
}

QByteArray Survive::wav(const QVariantList &beats, int unit, int pause)
{
    constexpr int RATE = 22050, HZ = 700;
    QByteArray pcm;
    for (qsizetype i = 0; i < beats.size(); ++i) {
        const int n = int(qint64(i + 1 == beats.size() ? pause : beats[i].toDouble() * unit) * RATE / 1000);
        const int edge = qMin(n / 4, RATE / 200);       // or it would click
        for (int k = 0; k < n; ++k) {
            const double loud = i % 2 ? 0 : 0.6 * qMin(1.0, qMin(k, n - k) / double(qMax(1, edge)));
            const qint16 v = qToLittleEndian(qint16(32000 * loud * std::sin(2 * M_PI * HZ * k / RATE)));
            pcm.append(reinterpret_cast<const char *>(&v), 2);
        }
    }
    QByteArray head;
    const auto put = [&head](quint32 v, int bytes) { for (int i = 0; i < bytes; ++i) head.append(char(v >> (8 * i))); };
    head += "RIFF"; put(quint32(36 + pcm.size()), 4); head += "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2);
    put(RATE, 4); put(RATE * 2, 4); put(2, 2); put(16, 2); head += "data"; put(quint32(pcm.size()), 4);
    return head + pcm;
}

QString Survive::sound(const QString &signs, int unit, bool again)
{
    const QVariantList b = beats(signs);
    return b.isEmpty() ? s("There is nothing to play") : play(wav(b.mid(0, 4000), qBound(40, unit, 1000), again ? 1500 : 200), again);
}

QString Survive::beat()
{
    QVariantList b;     // a minute and a bit at a time, for the player pauses between two
    for (int i = 0; i < 330; ++i) b << 1 << (60000.0 / 110 - 70) / 70;
    return play(wav(b, 70, 60000 / 110 - 70), true);
}

QString Survive::play(const QByteArray &sound, bool again)
{
    hush();
    QFile f(m_room.filePath(s("sound.wav")));
    if (!f.open(QIODevice::WriteOnly) || f.write(sound) != sound.size()) return s("There is no room for the sound");
    f.close();
    m_again = again;
    m_player.start(s("pw-play"), {f.fileName()});
    return m_player.waitForStarted(2000) ? QString() : s("There is no sound here");
}

void Survive::hush()
{
    m_again = false;
    if (m_player.state() == QProcess::NotRunning) return;
    m_player.kill();
    m_player.waitForFinished(1000);
}
