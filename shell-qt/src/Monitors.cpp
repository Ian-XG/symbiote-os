#include "Monitors.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QScreen>
#include <functional>

#define s QStringLiteral

static QString tool() { return qEnvironmentVariable("SYMBIOTE_DDCUTIL", s("ddcutil")); }

/** Runs it, and tells what it said, or nothing. */
static void run(QObject *o, const QStringList &args, int ms, const std::function<void(bool, const QString &)> &then)
{
    auto *p = new QProcess(o);
    auto *late = new QTimer(p);
    late->setSingleShot(true);
    QObject::connect(late, &QTimer::timeout, p, &QProcess::kill);
    QObject::connect(p, &QProcess::finished, o, [p, then](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        then(how == QProcess::NormalExit && !code, QString::fromUtf8(p->readAllStandardOutput()));
    });
    QObject::connect(p, &QProcess::errorOccurred, o, [p, then](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        then(false, QString());
    });
    p->start(tool(), args);
    late->start(ms);
}

Monitors::Monitors(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, &Monitors::look);
    // A monitor says its name before it is ready to talk.
    m_soon.start(qEnvironmentVariableIsSet("SYMBIOTE_DDCUTIL") ? 0 : 4000);
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::screenAdded, this, [this] { m_soon.start(4000); });
        connect(app, &QGuiApplication::screenRemoved, this, [this] { m_soon.start(1500); });
    }
}

bool Monitors::outside(const QString &drm)
{
    const QDir d(drm);
    for (const QString &c : d.entryList({s("card*-*")}, QDir::AllEntries | QDir::NoDotAndDotDot)) {
        if (c.contains(s("-eDP-")) || c.contains(s("-LVDS-")) || c.contains(s("-DSI-"))) continue;
        QFile f(d.filePath(c + s("/status")));
        if (f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == "connected") return true;
    }
    return false;
}

QList<Monitors::One> Monitors::read(const QString &said)
{
    QList<One> l;
    bool good = false;
    for (const QString &line : said.split(u'\n')) {
        // "Display 1", and "Invalid display" for one that does not talk
        if (!line.startsWith(u' ')) {
            if (line.trimmed().isEmpty()) continue;
            good = line.startsWith(s("Display "));
            if (good) l << One();
            continue;
        }
        if (!good) continue;
        const QString t = line.trimmed();
        static const QRegularExpression bus(s("^I2C bus:\\s+/dev/i2c-(\\d+)$"));
        if (const auto m = bus.match(t); m.hasMatch()) l.last().bus = m.captured(1);
        // Maker, model and serial number, which is nobody's business.
        else if (t.startsWith(s("Monitor:"))) l.last().name = t.mid(8).trimmed().section(u':', 1, 1).trimmed();
    }
    l.removeIf([](const One &o) { return o.bus.isEmpty(); });
    for (One &o : l) if (o.name.isEmpty()) o.name = s("Monitor");
    return l;
}

bool Monitors::readLight(const QString &said, int &now, int &most)
{
    // "VCP 10 C 75 100"
    static const QRegularExpression re(s("^VCP 10 C (\\d{1,5}) (\\d{1,5})\\s*$"), QRegularExpression::MultilineOption);
    const auto m = re.match(said);
    if (!m.hasMatch() || m.captured(2).toInt() < 1) return false;
    most = m.captured(2).toInt();
    now = qMin(m.captured(1).toInt(), most);
    return true;
}

int Monitors::light(const QString &bus) const
{
    for (const One &o : m_all) if (o.bus == bus) return qRound(100.0 * o.now / o.most);
    return 0;
}

void Monitors::look()
{
    if (m_looking) { m_again = true; return; }
    if (!outside(qEnvironmentVariable("SYMBIOTE_DRM", s("/sys/class/drm")))) {
        if (!m_all.isEmpty()) { m_all.clear(); emit changed(); emit lightChanged(); }
        return;
    }
    m_looking = true;
    run(this, {s("detect"), s("--brief")}, 30000, [this](bool, const QString &said) { ask(read(said), {}); });
}

void Monitors::ask(QList<One> left, QList<One> good)
{
    if (left.isEmpty()) {
        m_looking = false;
        const auto same = [](const One &a, const One &b) { return a.bus == b.bus && a.name == b.name; };
        const bool others = !std::equal(good.begin(), good.end(), m_all.begin(), m_all.end(), same);
        // What somebody is moving at this moment is theirs.
        for (One &o : good) if (m_wanted.contains(o.bus) || m_sending.contains(o.bus)) for (const One &was : std::as_const(m_all)) if (was.bus == o.bus) o.now = was.now;
        m_all = good;
        if (others) emit changed();
        emit lightChanged();
        if (m_again) { m_again = false; m_soon.start(1500); }
        return;
    }
    One o = left.takeFirst();
    run(this, {s("getvcp"), s("10"), s("--brief"), s("--bus"), o.bus}, 10000, [this, o, left, good](bool well, const QString &said) mutable {
        if (well && readLight(said, o.now, o.most)) good << o;
        ask(left, good);
    });
}

void Monitors::setLight(const QString &bus, int percent)
{
    for (One &o : m_all) {
        if (o.bus != bus) continue;
        // As with a laptop: never so dark that what undoes it cannot be found.
        o.now = qRound(qBound(5, percent, 100) * o.most / 100.0);
        m_wanted[bus] = o.now;
        emit lightChanged();
        if (!m_sending.contains(bus)) send(bus);
        return;
    }
}

void Monitors::send(const QString &bus)
{
    const int v = m_wanted.take(bus);
    m_sending[bus] = v;
    run(this, {s("setvcp"), s("10"), QString::number(v), s("--bus"), bus, s("--noverify")}, 6000, [this, bus](bool, const QString &) {
        m_sending.remove(bus);
        if (m_wanted.contains(bus)) send(bus);
    });
}
