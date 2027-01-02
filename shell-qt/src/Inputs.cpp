#include "Inputs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

#define s QStringLiteral

static QString home(const char *what) { return QDir::homePath() + QLatin1String(what); }
static QString kept() { return home("/.config/symbiote/input.json"); }
static const QString FROM = s("<!-- symbiote: written by Settings, and written over -->"), TO = s("<!-- symbiote: end -->");

QVariantMap Inputs::defaults()
{
    return {{s("mouseSpeed"), 0}, {s("padSpeed"), 0}, {s("mouseScroll"), 100}, {s("padScroll"), 100}, {s("mouseNatural"), false}, {s("padNatural"), false},
            {s("left"), false}, {s("steady"), false}, {s("tap"), true}, {s("corners"), false}, {s("typing"), true}, {s("alone"), false},
            {s("delay"), 600}, {s("rate"), 25}, {s("mac"), false}, {s("caps"), QString()}, {s("also"), QString()}};
}

/** As the kind of thing that it is, and within what the compositor takes. */
static QVariant sane(const QString &what, const QVariant &v, const QVariant &usual)
{
    const auto within = [&](int a, int b) { bool ok; const int n = qRound(v.toDouble(&ok)); return ok ? QVariant(qBound(a, n, b)) : usual; };
    if (usual.typeId() == QMetaType::Bool) return v.toBool();
    if (what.endsWith(s("Speed"))) return within(-100, 100);
    if (what.endsWith(s("Scroll"))) return within(20, 300);
    if (what == s("delay")) return within(150, 1500);
    if (what == s("rate")) return within(5, 80);
    if (what == s("caps")) return v.toString() == s("escape") || v.toString() == s("ctrl") ? v.toString() : QString();
    static const QRegularExpression layout(s("\\A[a-z]{2,8}\\z"));
    return layout.match(v.toString()).hasMatch() ? v.toString() : QString();
}

Inputs::Inputs(QObject *parent) : QObject(parent), m_now(defaults())
{
    QFile f(kept());
    if (f.open(QIODevice::ReadOnly)) {
        const QVariantMap was = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        for (auto i = m_now.begin(); i != m_now.end(); ++i) if (was.contains(i.key())) i.value() = sane(i.key(), was.value(i.key()), i.value());
    }
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, &Inputs::write);
    look();
}

void Inputs::look()
{
    QFile f(qEnvironmentVariable("SYMBIOTE_INPUTS", s("/proc/bus/input/devices")));
    const bool has = f.open(QIODevice::ReadOnly) && hasPad(f.readAll());
    if (has == m_pad) return;
    m_pad = has;
    emit changed();
}

bool Inputs::hasPad(const QByteArray &devices)
{
    for (const QString &one : QString::fromLatin1(devices).split(s("\n\n"))) {
        quint64 prop = 0, ev = 0;
        for (const QString &l : one.split(u'\n')) {
            if (l.startsWith(s("B: PROP="))) prop = l.mid(8).trimmed().section(u' ', -1).toULongLong(nullptr, 16);
            if (l.startsWith(s("B: EV="))) ev = l.mid(6).trimmed().toULongLong(nullptr, 16);
        }
        // It points, and says where the finger is; a stick in a keyboard says only how far.
        if ((prop & 1) && (ev & (1 << 3))) return true;
    }
    return false;
}

void Inputs::set(const QString &what, const QVariant &value)
{
    if (!m_now.contains(what)) return;
    const QVariant v = sane(what, value, defaults().value(what));
    if (m_now.value(what) == v) return;
    m_now[what] = v;
    emit changed();
    m_soon.start();
}

QString Inputs::options(const QVariantMap &now)
{
    QStringList l;
    if (now.value(s("mac")).toBool()) l << s("ctrl:swap_lwin_lctl") << s("ctrl:swap_rwin_rctl");
    if (const QString c = now.value(s("caps")).toString(); !c.isEmpty()) l << (c == s("escape") ? s("caps:escape") : s("ctrl:nocaps"));
    if (!now.value(s("also")).toString().isEmpty()) l << s("grp:alt_shift_toggle");
    return l.join(u',');
}

QString Inputs::block(const QVariantMap &now)
{
    const auto yes = [&](const char *k) { return now.value(QLatin1String(k)).toBool() ? s("yes") : s("no"); };
    const auto part = [&](const char *k, double by) { return QString::number(now.value(QLatin1String(k)).toDouble() / by, 'f', 2); };
    QString t = s("  <keyboard>\n    <repeatDelay>%1</repeatDelay>\n    <repeatRate>%2</repeatRate>\n").arg(now.value(s("delay")).toInt()).arg(now.value(s("rate")).toInt());
    if (now.value(s("mac")).toBool()) {
        // Command is Control by now. These are the ones that are not the program's own.
        const auto key = [&](const char *k, const QString &a) { t += s("    <keybind key=\"%1\">%2</keybind>\n").arg(QLatin1String(k), a); };
        const auto run = [](const char *c) { return s("<action name=\"Execute\"><command>%1</command></action>").arg(QLatin1String(c)); };
        key("C-Tab", s("<action name=\"NextWindow\"/>"));
        key("C-S-Tab", s("<action name=\"PreviousWindow\"/>"));
        key("C-space", run("busctl --user call org.symbiote.Shell /windows org.symbiote.Windows Open s applications"));
        key("C-S-3", run("symbiote-shot full"));
        key("C-S-4", run("symbiote-shot region"));
        key("C-S-5", run("busctl --user call org.symbiote.Shell /windows org.symbiote.Windows Open s record"));
        // Control itself is Super by now, and in a terminal it has to be Control: see terminal().
        for (const char *k : {"W-a", "W-b", "W-d", "W-e", "W-i", "W-l", "W-v", "W-w"}) key(k, s("<action name=\"None\"/>"));
        t += s("    <keybind key=\"Super_L\" onRelease=\"yes\"><action name=\"None\"/></keybind>\n");
        key("C-W-q", run("symbiote-lock"));
    }
    t += s("  </keyboard>\n  <libinput>\n");
    t += s("    <device category=\"non-touch\">\n      <pointerSpeed>%1</pointerSpeed>\n      <accelProfile>%2</accelProfile>\n      <naturalScroll>%3</naturalScroll>\n      <leftHanded>%4</leftHanded>\n      <scrollFactor>%5</scrollFactor>\n    </device>\n")
             .arg(part("mouseSpeed", 100), now.value(s("steady")).toBool() ? s("flat") : s("adaptive"), yes("mouseNatural"), yes("left"), part("mouseScroll", 100));
    t += s("    <device category=\"touchpad\">\n      <pointerSpeed>%1</pointerSpeed>\n      <naturalScroll>%2</naturalScroll>\n      <tap>%3</tap>\n      <clickMethod>%4</clickMethod>\n      <disableWhileTyping>%5</disableWhileTyping>\n      <sendEventsMode>%6</sendEventsMode>\n      <scrollFactor>%7</scrollFactor>\n    </device>\n  </libinput>\n")
             .arg(part("padSpeed", 100), yes("padNatural"), yes("tap"), now.value(s("corners")).toBool() ? s("buttonAreas") : s("clickfinger"), yes("typing"),
                  now.value(s("alone")).toBool() ? s("disabledOnExternalMouse") : s("yes"), part("padScroll", 100));
    return t;
}

QString Inputs::put(const QString &file, const QString &block)
{
    const QString mine = FROM + u'\n' + block + s("  ") + TO;
    if (file.trimmed().isEmpty()) return s("<?xml version=\"1.0\"?>\n<!-- Yours: what is here goes over /etc/xdg/labwc/rc.xml. -->\n<labwc_config>\n  ") + mine + s("\n</labwc_config>\n");
    const qsizetype a = file.indexOf(FROM), b = a < 0 ? -1 : file.indexOf(TO, a);
    if (b > 0) return file.left(a) + mine + file.mid(b + TO.size());
    // It may be by another name: openbox's is read too.
    static const QRegularExpression last(s("</(labwc_config|openbox_config)>\\s*$"));
    const auto m = last.match(file);
    if (a >= 0 || !m.hasMatch()) return {};
    return file.left(m.capturedStart()) + s("  ") + mine + u'\n' + file.mid(m.capturedStart());
}

QString Inputs::terminal(const QString &file, bool mac)
{
    static const QString a = s("# symbiote: keys as on a Mac, from Settings"), b = s("# symbiote: end");
    QString t = file;
    if (const qsizetype i = t.indexOf(a), j = i < 0 ? -1 : t.indexOf(b, i); j > 0) t.remove(i, j + b.size() - i);
    while (t.endsWith(u'\n')) t.chop(1);
    if (!mac) return t + u'\n';
    t += s("\n\n") + a + s("\n[key-bindings]\nclipboard-copy=Control+c Control+Shift+c\nclipboard-paste=Control+v Control+Shift+v\nsearch-start=Control+f Control+Shift+r\n\n[text-bindings]\n");
    for (char c = 'a'; c <= 'z'; ++c) t += s("\\x%1=Mod4+%2\n").arg(c - 'a' + 1, 2, 16, QChar(u'0')).arg(QLatin1Char(c));
    return t + b + u'\n';
}

static bool save(const QString &path, const QByteArray &what)
{
    QDir().mkpath(QFileInfo(path).path());
    // Somebody may keep theirs elsewhere, and only point to it from here.
    const QString real = QFileInfo(path).isSymLink() ? QFileInfo(path).symLinkTarget() : path;
    QSaveFile f(real);
    return f.open(QIODevice::WriteOnly) && f.write(what) == what.size() && f.commit();
}
static QString text(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); }

bool Inputs::environment(const QMap<QString, QString> &lines)
{
    const QString path = home("/.config/labwc/environment");
    QStringList l;
    for (const QString &was : text(path).split(u'\n')) if (!lines.contains(was.section(u'=', 0, 0).trimmed())) l << was;
    while (!l.isEmpty() && l.last().trimmed().isEmpty()) l.removeLast();
    for (auto i = lines.cbegin(); i != lines.cend(); ++i) l << i.key() + u'=' + i.value();
    return save(path, (l.join(u'\n') + u'\n').toUtf8());
}

void Inputs::write()
{
    save(kept(), QJsonDocument(QJsonObject::fromVariantMap(m_now)).toJson());
    const QString rc = home("/.config/labwc/rc.xml"), made = put(text(rc), block(m_now));
    if (made.isEmpty()) return emit refused(s("~/.config/labwc/rc.xml is not one that can be added to"));
    if (!save(rc, made.toUtf8())) return emit refused(s("It could not be written"));

    const QString foot = home("/.config/foot/foot.ini"), was = text(foot), is = terminal(was, m_now.value(s("mac")).toBool());
    if (!was.isEmpty() && is.trimmed() != was.trimmed()) save(foot, is.toUtf8());

    // The layout is the first; another one goes after it.
    const QString env = text(home("/.config/labwc/environment"));
    static const QRegularExpression re(s("^XKB_DEFAULT_LAYOUT=(.*)$"), QRegularExpression::MultilineOption);
    QString first = re.match(env).captured(1).trimmed().section(u',', 0, 0);
    if (first.isEmpty()) first = qEnvironmentVariable("XKB_DEFAULT_LAYOUT", s("us")).section(u',', 0, 0);
    static const QRegularExpression rv(s("^XKB_DEFAULT_VARIANT=(.*)$"), QRegularExpression::MultilineOption);
    const auto v = rv.match(env);
    const QString variant = (v.hasMatch() ? v.captured(1) : qEnvironmentVariable("XKB_DEFAULT_VARIANT")).trimmed().section(u',', 0, 0), also = m_now.value(s("also")).toString();
    const bool two = !also.isEmpty() && also != first;
    environment({{s("XKB_DEFAULT_LAYOUT"), two ? first + u',' + also : first}, {s("XKB_DEFAULT_VARIANT"), two && !variant.isEmpty() ? variant + u',' : variant}, {s("XKB_DEFAULT_OPTIONS"), options(m_now)}});
    if (qEnvironmentVariableIsSet("LABWC_PID") && !qEnvironmentVariableIsSet("SYMBIOTE_TESTING")) QProcess::startDetached(s("labwc"), {s("--reconfigure")});
}
