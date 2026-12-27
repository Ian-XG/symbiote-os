#include "DeckModel.h"
#include "Zip.h"

#include <QSet>
#include <QTemporaryFile>
#include <QXmlStreamReader>

/* Reading .pptx, after ECMA-376. A file is taken for hostile: no entities, no
 * more of anything than a deck can sensibly have, and nothing fetched from
 * outside it. What it has and we would not write back is named in `losses`. */
namespace deck {

namespace {

constexpr double EMU = 12700;

struct Node {
    QString name, text;
    QVector<QPair<QString, QString>> attrs;
    QVector<Node> kids;
    explicit operator bool() const { return !name.isEmpty(); }
    const Node &kid(const char *n) const
    {
        static const Node none;
        for (const Node &k : kids)
            if (k.name == QLatin1String(n))
                return k;
        return none;
    }
    const Node &at(std::initializer_list<const char *> path) const
    {
        const Node *n = this;
        for (const char *p : path)
            n = &n->kid(p);
        return *n;
    }
    bool has(const char *n) const
    {
        for (const auto &a : attrs)
            if (a.first == QLatin1String(n))
                return true;
        return false;
    }
    QString attr(const char *n, const QString &otherwise = {}) const
    {
        for (const auto &a : attrs)
            if (a.first == QLatin1String(n))
                return a.second;
        return otherwise;
    }
    double num(const char *n, double otherwise = 0) const
    {
        QString v = attr(n);
        const bool per = v.endsWith(u'%');      // the strict kind writes "50%" where the usual one writes 50000
        if (per)
            v.chop(1);
        bool good = false;
        const double d = v.toDouble(&good);
        return good && std::isfinite(d) ? qBound(-1e12, per ? d * 1000 : d, 1e12) : otherwise;
    }
    bool yes(const char *n, bool otherwise = false) const
    {
        const QString v = attr(n);
        return v.isEmpty() ? otherwise : v == QLatin1String("1") || v == QLatin1String("true") || v == QLatin1String("on");
    }
    bool deep(const char *n) const
    {
        for (const Node &k : kids)
            if (k.name == QLatin1String(n) || k.deep(n))
                return true;
        return false;
    }
};

QString prefix(const QString &ns)
{
    if (ns.isEmpty())
        return {};
    static const QPair<QLatin1String, QString> known[] = {
        {QLatin1String("/drawingml/main"), QStringLiteral("a:")},         {QLatin1String("/drawingml/2006/main"), QStringLiteral("a:")},
        {QLatin1String("/presentationml/main"), QStringLiteral("p:")},    {QLatin1String("/presentationml/2006/main"), QStringLiteral("p:")},
        {QLatin1String("/officeDocument/relationships"), QStringLiteral("r:")}, {QLatin1String("/officeDocument/2006/relationships"), QStringLiteral("r:")},
        {QLatin1String("/drawingml/chart"), QStringLiteral("c:")},        {QLatin1String("/drawingml/2006/chart"), QStringLiteral("c:")},
        {QLatin1String("/markup-compatibility/2006"), QStringLiteral("mc:")}, {QLatin1String("/powerpoint/2010/main"), QStringLiteral("p14:")},
        {QLatin1String("/powerpoint/2015/09/main"), QStringLiteral("p159:")}, {QLatin1String("/drawing/2008/diagram"), QStringLiteral("dsp:")},
        {QLatin1String("/drawingml/2006/diagram"), QStringLiteral("dgm:")}, {QLatin1String("/dc/elements/1.1/"), QStringLiteral("dc:")}};
    for (const auto &k : known)
        if (ns.endsWith(k.first))
            return k.second;
    return QStringLiteral("x:");
}

/** The whole part as a tree, or nothing if it is not to be trusted. */
Node tree(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > 60 * 1024 * 1024)
        return {};
    QXmlStreamReader x(bytes);
    QVector<Node> open;
    int count = 0;
    while (!x.atEnd()) {
        switch (x.readNext()) {
        case QXmlStreamReader::DTD:
            return {};                          // no office program writes one
        case QXmlStreamReader::StartElement: {
            if (++count > 1500000 || open.size() > 120)
                return {};
            Node n;
            n.name = prefix(x.namespaceUri().toString()) + x.name().toString();
            const auto attrs = x.attributes();
            for (const auto &a : attrs)
                n.attrs.append({prefix(a.namespaceUri().toString()) + a.name().toString(), a.value().toString()});
            open << n;
            break;
        }
        case QXmlStreamReader::Characters:
            if (!open.isEmpty() && (!x.isWhitespace() || open.last().name == QLatin1String("a:t")))
                open.last().text += x.text();
            break;
        case QXmlStreamReader::EndElement: {
            Node n = open.takeLast();
            if (open.isEmpty())
                return n;
            if (n.name == QLatin1String("mc:AlternateContent")) {
                // Of what newer programs say in two ways, the one understood here.
                const Node *take = nullptr;
                for (const Node &k : n.kids)
                    if (!take && k.name == QLatin1String("mc:Choice") && (k.attr("Requires") == QLatin1String("p14") || k.attr("Requires") == QLatin1String("p159")))
                        take = &k;
                if (!take)
                    take = n.kid("mc:Fallback") ? &n.kid("mc:Fallback") : &n.kid("mc:Choice");
                open.last().kids += take->kids;
            } else {
                open.last().kids.append(n);
            }
            break;
        }
        default:
            break;
        }
    }
    return {};
}

/** Lengths and angles that are worked out from others. */
class Guides
{
public:
    Guides(double w, double h) { m_v = {{"w", w}, {"h", h}, {"l", 0}, {"t", 0}, {"r", w}, {"b", h}, {"hc", w / 2}, {"vc", h / 2}, {"ss", qMin(w, h)}, {"ls", qMax(w, h)},
                                        {"cd2", 10800000}, {"cd4", 5400000}, {"cd8", 2700000}, {"3cd4", 16200000}, {"3cd8", 8100000}, {"5cd8", 13500000}, {"7cd8", 18900000}};
        for (int i = 2; i <= 32; ++i) { m_v.insert(QStringLiteral("wd%1").arg(i), w / i); m_v.insert(QStringLiteral("hd%1").arg(i), h / i); m_v.insert(QStringLiteral("ssd%1").arg(i), qMin(w, h) / i); } }
    void add(const Node &list)
    {
        int n = 0;
        for (const Node &g : list.kids)
            if (++n < 2000)
                m_v.insert(g.attr("name"), work(g.attr("fmla")));
    }
    double of(const QString &s) const
    {
        bool good = false;
        const double d = s.toDouble(&good);
        return good ? d : m_v.value(s, 0);
    }

private:
    double work(const QString &f) const
    {
        const QStringList p = f.simplified().split(u' ');
        const QString o = p.value(0);
        const double a = of(p.value(1)), b = of(p.value(2)), c = of(p.value(3)), rad = 3.14159265358979 / 10800000;
        double r = 0;
        if (o == QLatin1String("val")) r = a;
        else if (o == QLatin1String("*/")) r = c != 0 ? a * b / c : 0;
        else if (o == QLatin1String("+-")) r = a + b - c;
        else if (o == QLatin1String("+/")) r = c != 0 ? (a + b) / c : 0;
        else if (o == QLatin1String("?:")) r = a > 0 ? b : c;
        else if (o == QLatin1String("abs")) r = std::fabs(a);
        else if (o == QLatin1String("sqrt")) r = std::sqrt(qMax(0., a));
        else if (o == QLatin1String("max")) r = qMax(a, b);
        else if (o == QLatin1String("min")) r = qMin(a, b);
        else if (o == QLatin1String("pin")) r = b < a ? a : b > c ? c : b;
        else if (o == QLatin1String("mod")) r = std::sqrt(a * a + b * b + c * c);
        else if (o == QLatin1String("sin")) r = a * std::sin(b * rad);
        else if (o == QLatin1String("cos")) r = a * std::cos(b * rad);
        else if (o == QLatin1String("tan")) r = a * std::tan(b * rad);
        else if (o == QLatin1String("at2")) r = std::atan2(b, a) / rad;
        else if (o == QLatin1String("sat2")) r = a * std::sin(std::atan2(c, b));
        else if (o == QLatin1String("cat2")) r = a * std::cos(std::atan2(c, b));
        return std::isfinite(r) ? r : 0;
    }
    QHash<QString, double> m_v;
};

struct Theme {
    std::array<QRgb, 12> raw{};                 // dk1 lt1 dk2 lt2 accent1..6 hlink folHlink
    QString head = QStringLiteral("Inter"), body = QStringLiteral("Inter"), name;
    Node fills, lines, effects, grounds;
};
const char *const RAW[] = {"dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
const char *const MAPPED[SLOTS] = {"bg1", "tx1", "bg2", "tx2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};

class Reader
{
public:
    Reader(State *s, QStringList *l) : out(*s), losses(l) {}
    QString read(const QString &path);

private:
    struct Part { QString name; QHash<QString, Rel> rels; };
    void lose(const char *what) { const QString w = QString::fromLatin1(what); if (losses && !losses->contains(w)) *losses << w; }

    // Which master a map of colours made of this one, by the map.
    struct Base { QString part; Part at; Theme theme; Node root; QHash<QString, int> made; QHash<QString, QPair<int, int>> layouts; };

    Theme theme(const QString &part);
    int masterFor(Base &b, const Node &map);
    QPair<int, int> layoutFor(const QString &part, const Node &over);
    void setMap(const Node &map);

    MediaP media(const Part &at, const QString &rel);
    Ink ink(const Node &holder) const;
    Ink inkOf(const Node &colour) const;
    static Ink given(const Ink &style, const Ink &with);
    static void give(Fill &f, const Ink &with);
    bool fill(const Node &pr, const Part &at, Fill *f, const Fill *group = nullptr);
    bool line(const Node &ln, Line *l);
    bool shadow(const Node &effects, Shadow *s);
    void look(const Node &pr, const Part &at, Look *l);
    void stance(const Node &pr, const Part &at, Stance *s, Look *look);
    Levels levels(const Node &list, const Part &at);
    void words(const Node &body, const Part &at, Words *w);
    void place(const Node &xfrm, Element *e);
    void shape(const Node &pr, const Part &at, Element *e, const Fill *group);
    void style(const Node &st, const Node &pr, Element *e);
    void ground(const Node &bg, const Part &at, bool *has, Fill *f);
    void elements(const Node &tree, const Part &at, QVector<Element> *to, int deep, const Fill *group = nullptr);
    bool element(const Node &n, const Part &at, Element *e, int deep, const Fill *group);
    bool table(const Node &tbl, const Part &at, Element *e);
    bool chart(const QString &part, Element *e);
    void transition(const Node &t, Transition *to);
    QString link(const Node &click, const Part &at);
    Part part(const QString &name) const { return {name, relsOf(zip, name)}; }

    Zip zip;
    State &out;
    QStringList *losses;
    QVector<Base> bases;
    int base = -1;                              // whose theme is being used
    QHash<QString, int> slotOf;                 // by name, both "bg1" and "dk1"
    QHash<QString, MediaP> pictures;
    QHash<QString, quint64> uids;               // slide parts
    Node tableStyles, plainStyle;
    int count = 0;
};

Theme Reader::theme(const QString &p)
{
    Theme t;
    const Node root = tree(zip.file(p));
    t.name = root.attr("name");
    const Node &el = root.kid("a:themeElements"), &c = el.kid("a:clrScheme");
    static const QRgb plain[12] = {0xff000000, 0xffffffff, 0xff44546a, 0xffe7e6e6, 0xff4472c4, 0xffed7d31, 0xffa5a5a5, 0xffffc000, 0xff5b9bd5, 0xff70ad47, 0xff0563c1, 0xff954f72};
    for (size_t i = 0; i < 12; ++i) {
        t.raw[i] = plain[i];
        const Node &k = c.kid((QByteArray("a:") + RAW[i]).constData());
        const QString v = k.kid("a:srgbClr").attr("val", k.kid("a:sysClr").attr("lastClr"));
        bool good = false;
        const QRgb rgb = v.toUInt(&good, 16);
        if (good && v.size() == 6)
            t.raw[i] = rgb | 0xff000000;
        else if (k.kid("a:sysClr"))
            t.raw[i] = k.kid("a:sysClr").attr("val") == QLatin1String("window") ? 0xffffffff : 0xff000000;
    }
    t.head = el.at({"a:fontScheme", "a:majorFont", "a:latin"}).attr("typeface", t.head);
    t.body = el.at({"a:fontScheme", "a:minorFont", "a:latin"}).attr("typeface", t.body);
    const Node &f = el.kid("a:fmtScheme");
    t.fills = f.kid("a:fillStyleLst");
    t.lines = f.kid("a:lnStyleLst");
    t.effects = f.kid("a:effectStyleLst");
    t.grounds = f.kid("a:bgFillStyleLst");
    return t;
}

void Reader::setMap(const Node &map)
{
    slotOf.clear();
    static const char *usual[SLOTS] = {"lt1", "dk1", "lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
    for (int i = SLOTS - 1; i >= 0; --i)        // the first to use a colour is its name
        slotOf.insert(map.attr(MAPPED[i], QString::fromLatin1(usual[i])), i);
    for (int i = 0; i < SLOTS; ++i)
        slotOf.insert(QString::fromLatin1(MAPPED[i]), i);
    // Both names of a colour nothing is mapped to: as good as its neighbour.
    for (int i = 0; i < SLOTS; ++i)
        if (!slotOf.contains(QString::fromLatin1(usual[i])))
            slotOf.insert(QString::fromLatin1(usual[i]), i);
}

int Reader::masterFor(Base &b, const Node &map)
{
    QString key;
    for (const char *m : MAPPED)
        key += map.attr(m) + u' ';
    setMap(map);
    if (const auto it = b.made.constFind(key); it != b.made.constEnd())
        return *it;
    MasterP mp(new Master);
    Master &m = *mp;
    m.name = b.theme.name.isEmpty() ? QStringLiteral("Theme") : b.theme.name;
    m.headFont = b.theme.head;
    m.bodyFont = b.theme.body;
    static const char *usual[SLOTS] = {"lt1", "dk1", "lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
    for (size_t i = 0; i < SLOTS; ++i) {
        const QString raw = map.attr(MAPPED[i], QString::fromLatin1(usual[i]));
        for (size_t k = 0; k < 12; ++k)
            if (raw == QLatin1String(RAW[k]))
                m.colours[i] = b.theme.raw[k];
    }
    bool has = false;
    ground(b.root.at({"p:cSld", "p:bg"}), b.at, &has, &m.ground);
    if (!has)
        m.ground = Fill::of(Ink::of(Bg1));
    const Node &tx = b.root.kid("p:txStyles");
    m.title = levels(tx.kid("p:titleStyle"), b.at);
    m.body = levels(tx.kid("p:bodyStyle"), b.at);
    m.other = levels(tx.kid("p:otherStyle"), b.at);
    if (const Levels all = levels(plainStyle, {}); !all.isEmpty()) {
        if (m.other.isEmpty())
            m.other = all;
        else
            for (int i = 0; i < LEVELS; ++i) {
                m.other[i].p.over(all[i].p);
                m.other[i].r.over(all[i].r);
            }
    }
    elements(b.root.at({"p:cSld", "p:spTree"}), b.at, &m.elements, 0);
    out.masters << mp;
    b.made.insert(key, out.masters.size() - 1);
    return out.masters.size() - 1;
}

QPair<int, int> Reader::layoutFor(const QString &name, const Node &over)
{
    const Node root = tree(zip.file(name));
    const Part at = part(name);
    QString masterPart;
    for (const Rel &r : at.rels)
        if (r.type == QLatin1String("slideMaster") && !r.outside)
            masterPart = r.target;
    base = -1;
    for (int i = 0; i < bases.size(); ++i)
        if (bases[i].part.compare(masterPart, Qt::CaseInsensitive) == 0)
            base = i;
    if (base < 0) {
        if (bases.isEmpty())
            return {0, 0};
        base = 0;
    }
    Base &b = bases[base];
    const Node *map = &b.root.kid("p:clrMap");
    if (const Node &o = root.at({"p:clrMapOvr", "a:overrideClrMapping"}))
        map = &o;
    if (over)
        map = &over;
    const int m = masterFor(b, *map);
    const QString key = name.toLower() + u'#' + QString::number(m);
    if (const auto it = b.layouts.constFind(key); it != b.layouts.constEnd())
        return *it;
    if (!root || out.masters[m]->layouts.size() > 400)
        return {m, 0};
    Layout l;
    l.name = root.kid("p:cSld").attr("name", QStringLiteral("Layout"));
    l.type = root.attr("type");
    l.master = root.yes("showMasterSp", true);
    ground(root.at({"p:cSld", "p:bg"}), at, &l.grounded, &l.ground);
    elements(root.at({"p:cSld", "p:spTree"}), at, &l.elements, 0);
    if (root.kid("p:timing"))
        lose("Animations");
    out.masters[m]->layouts << l;
    const QPair<int, int> made(m, int(out.masters[m]->layouts.size()) - 1);
    b.layouts.insert(key, made);
    return made;
}

MediaP Reader::media(const Part &at, const QString &id)
{
    const Rel r = at.rels.value(id);
    if (r.target.isEmpty())
        return nullptr;
    if (r.outside) {
        lose("Pictures that are not in the file, but somewhere else");
        return nullptr;
    }
    const QString key = r.target.toLower();
    if (const auto it = pictures.constFind(key); it != pictures.constEnd())
        return *it;
    const QByteArray b = zip.file(r.target);
    MediaP m = Media::of(b);
    if (!m && !b.isEmpty())
        m = Media::sealed(b, r.target.section(u'.', -1));
    pictures.insert(key, m);
    return m;
}

Ink Reader::ink(const Node &holder) const
{
    for (const Node &k : holder.kids)
        if (const Ink i = inkOf(k); i.kind != Ink::None)
            return i;
    return {};
}

Ink Reader::inkOf(const Node &c) const
{
    Ink i;
    const QString &n = c.name;
    if (n == QLatin1String("a:srgbClr") || n == QLatin1String("a:sysClr")) {
        QString v = n == QLatin1String("a:srgbClr") ? c.attr("val") : c.attr("lastClr");
        if (v.isEmpty())
            v = c.attr("val") == QLatin1String("window") ? QStringLiteral("FFFFFF") : QStringLiteral("000000");
        i.kind = Ink::Rgb;
        i.rgb = v.toUInt(nullptr, 16) | 0xff000000;
    } else if (n == QLatin1String("a:schemeClr")) {
        const QString v = c.attr("val");
        i.kind = v == QLatin1String("phClr") ? Ink::Given : Ink::Theme;
        i.slot = qint8(slotOf.value(v, Tx1));
    } else if (n == QLatin1String("a:prstClr")) {
        // Their names are those of the web, some of them shortened.
        QString v = c.attr("val").toLower();
        if (v.startsWith(QLatin1String("dk")) && !v.startsWith(QLatin1String("dark"))) v.replace(0, 2, QStringLiteral("dark"));
        else if (v.startsWith(QLatin1String("lt"))) v.replace(0, 2, QStringLiteral("light"));
        else if (v.startsWith(QLatin1String("med")) && !v.startsWith(QLatin1String("medium"))) v.replace(0, 3, QStringLiteral("medium"));
        const QColor q(v);
        i.kind = Ink::Rgb;
        i.rgb = (q.isValid() ? q.rgb() : 0) | 0xff000000;
    } else if (n == QLatin1String("a:scrgbClr")) {
        const auto part = [&](const char *a) { const double v = qBound(0., c.num(a) / 100000, 1.); return float(v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055); };
        i.kind = Ink::Rgb;
        i.rgb = QColor::fromRgbF(part("r"), part("g"), part("b")).rgb();
    } else if (n == QLatin1String("a:hslClr")) {
        i.kind = Ink::Rgb;
        i.rgb = QColor::fromHslF(float(qBound(0., c.num("hue") / 21600000, .999)), float(qBound(0., c.num("sat") / 100000, 1.)), float(qBound(0., c.num("lum") / 100000, 1.))).rgb();
    } else {
        return i;
    }
    static const QHash<QString, Ink::Mod> mods = {
        {"a:lumMod", Ink::LumMod}, {"a:lumOff", Ink::LumOff}, {"a:satMod", Ink::SatMod}, {"a:satOff", Ink::SatOff}, {"a:shade", Ink::Shade}, {"a:tint", Ink::Tint},
        {"a:alpha", Ink::Alpha}, {"a:alphaMod", Ink::AlphaMod}, {"a:hueMod", Ink::HueMod}, {"a:gray", Ink::Gray}, {"a:inv", Ink::Inverse}, {"a:lum", Ink::Lum}, {"a:sat", Ink::Sat}};
    for (const Node &k : c.kids)
        if (const auto m = mods.constFind(k.name); m != mods.constEnd() && i.mods.size() < 12)
            i.mods.append({*m, float(k.num("val", 100000) / 100000)});
        else if (k.name == QLatin1String("a:hueOff"))
            i.mods.append({Ink::HueOff, float(k.num("val") / 21600000)});
    return i;
}

Ink Reader::given(const Ink &style, const Ink &with)
{
    if (style.kind != Ink::Given)
        return style;
    Ink i = with;
    i.mods += style.mods;
    return i;
}

void Reader::give(Fill &f, const Ink &with)
{
    f.ink = given(f.ink, with);
    for (Fill::Stop &s : f.stops)
        s.ink = given(s.ink, with);
}

bool Reader::fill(const Node &pr, const Part &at, Fill *f, const Fill *group)
{
    for (const Node &k : pr.kids) {
        Fill n;
        if (k.name == QLatin1String("a:noFill")) {
            *f = n;
            return true;
        }
        if (k.name == QLatin1String("a:solidFill")) {
            *f = Fill::of(ink(k));
            return true;
        }
        if (k.name == QLatin1String("a:gradFill")) {
            n.kind = Fill::Gradient;
            for (const Node &g : k.kid("a:gsLst").kids)
                if (n.stops.size() < 64)
                    n.stops.append({float(g.num("pos") / 100000), ink(g)});
            std::stable_sort(n.stops.begin(), n.stops.end(), [](const auto &a, const auto &b) { return a.at < b.at; });
            n.radial = bool(k.kid("a:path"));
            n.angle = float(k.kid("a:lin").num("ang") / 60000);
            if (n.stops.isEmpty())
                n.kind = Fill::None;
            *f = n;
            return true;
        }
        if (k.name == QLatin1String("a:blipFill") || k.name == QLatin1String("p:blipFill")) {
            const Node &blip = k.kid("a:blip"), &src = k.kid("a:srcRect");
            n.kind = Fill::Picture;
            n.media = media(at, blip.attr("r:embed", blip.attr("r:link")));
            const double l = src.num("l") / 100000, t = src.num("t") / 100000, r = src.num("r") / 100000, b = src.num("b") / 100000;
            n.crop = QRectF(l, t, qMax(.001, 1 - l - r), qMax(.001, 1 - t - b));
            n.alpha = float(blip.kid("a:alphaModFix").num("amt", 100000) / 100000);
            if (const Node &tile = k.kid("a:tile")) {
                n.tile = true;
                n.tileScale = float(qBound(.01, tile.num("sx", 100000) / 100000, 100.));
            }
            for (const Node &e : blip.kids)
                if (e.name != QLatin1String("a:extLst") && e.name != QLatin1String("a:alphaModFix"))
                    lose("Effects on pictures");
            if (!n.media)
                n.kind = Fill::None;
            *f = n;
            return true;
        }
        if (k.name == QLatin1String("a:pattFill")) {
            n.kind = Fill::Pattern;
            n.pattern = k.attr("prst");
            n.stops.append({0, ink(k.kid("a:fgClr"))});
            n.stops.append({1, ink(k.kid("a:bgClr"))});
            *f = n;
            return true;
        }
        if (k.name == QLatin1String("a:grpFill")) {
            *f = group ? *group : n;
            return true;
        }
    }
    return false;
}

bool Reader::line(const Node &ln, Line *l)
{
    if (!ln)
        return false;
    if (ln.has("w"))
        l->width = float(qBound(0., ln.num("w") / EMU, 1584.));
    Fill f;
    const bool said = fill(ln, {}, &f);
    if (said)
        l->fill = f;
    if (const Node &d = ln.kid("a:prstDash"))
        l->dash = d.attr("val") == QLatin1String("solid") ? QString() : d.attr("val");
    else if (ln.kid("a:custDash"))
        l->dash = QStringLiteral("dash");
    const auto end = [](const Node &e) {
        const QString t = e.attr("type");
        return t == QLatin1String("triangle") ? Line::Triangle : t == QLatin1String("arrow") ? Line::Arrow : t == QLatin1String("stealth") ? Line::Stealth
             : t == QLatin1String("diamond") ? Line::Diamond : t == QLatin1String("oval") ? Line::Oval : Line::Plain;
    };
    if (ln.kid("a:headEnd"))
        l->head = end(ln.kid("a:headEnd"));
    if (ln.kid("a:tailEnd"))
        l->tail = end(ln.kid("a:tailEnd"));
    if (ln.has("cap"))
        l->roundCap = ln.attr("cap") == QLatin1String("rnd");
    return said;
}

bool Reader::shadow(const Node &fx, Shadow *s)
{
    for (const Node &k : fx.kids) {
        if (k.name == QLatin1String("a:outerShdw")) {
            s->on = true;
            s->ink = ink(k);
            s->blur = float(qBound(0., k.num("blurRad") / EMU, 200.));
            s->dist = float(qBound(0., k.num("dist") / EMU, 500.));
            s->angle = float(k.num("dir") / 60000);
        } else {
            lose("Glows, reflections, soft edges and inner shadows");
        }
    }
    return s->on;
}

QString Reader::link(const Node &c, const Part &at)
{
    if (!c)
        return {};
    const QString act = c.attr("action");
    const Rel r = at.rels.value(c.attr("r:id"));
    if (act.startsWith(QLatin1String("ppaction://hlinkshowjump"))) {
        const QString j = act.section(QLatin1String("jump="), 1);
        return j.startsWith(QLatin1String("next")) ? QStringLiteral("slide:next") : j.startsWith(QLatin1String("prev")) ? QStringLiteral("slide:prev")
             : j.startsWith(QLatin1String("first")) ? QStringLiteral("slide:first") : j.startsWith(QLatin1String("last")) ? QStringLiteral("slide:last") : QString();
    }
    if (act.startsWith(QLatin1String("ppaction://hlinksldjump")))
        return uids.contains(r.target.toLower()) ? QStringLiteral("slide:%1").arg(uids.value(r.target.toLower())) : QString();
    if (!act.isEmpty() && act != QLatin1String("ppaction://noaction")) {
        lose("Actions that run programs or open files");
        return {};
    }
    if (r.outside && safeLink(r.target))
        return r.target.left(4000);
    if (!r.target.isEmpty())
        lose("Links to files");
    return {};
}

void Reader::look(const Node &pr, const Part &at, Look *l)
{
    if (!pr)
        return;
    if (pr.has("sz")) { l->set |= Look::Size; l->size = float(qBound(1., pr.num("sz") / 100, 4000.)); }
    if (pr.has("b")) { l->set |= Look::Bold; l->bold = pr.yes("b"); }
    if (pr.has("i")) { l->set |= Look::Italic; l->italic = pr.yes("i"); }
    if (pr.has("u")) { l->set |= Look::Under; l->under = pr.attr("u") != QLatin1String("none"); }
    if (pr.has("strike")) { l->set |= Look::Strike; l->strike = pr.attr("strike") != QLatin1String("noStrike"); }
    if (pr.has("baseline")) { l->set |= Look::Base; l->base = float(pr.num("baseline") / 100000); }
    if (pr.has("spc")) { l->set |= Look::Spacing; l->spacing = float(qBound(-400., pr.num("spc") / 100, 400.)); }
    if (pr.has("cap")) { l->set |= Look::Caps; l->caps = pr.attr("cap") == QLatin1String("all") ? 2 : pr.attr("cap") == QLatin1String("small") ? 1 : 0; }
    Fill f;
    if (fill(pr, at, &f)) {
        l->set |= Look::Colour;
        l->ink = f.kind == Fill::Solid ? f.ink : f.stops.isEmpty() ? Ink::of(Tx1) : f.stops.first().ink;
        if (f.kind != Fill::Solid && f.kind != Fill::None)
            lose("Letters filled with more than one colour");
    }
    if (const Node &h = pr.kid("a:highlight")) { l->set |= Look::Mark; l->mark = ink(h); }
    if (const Node &k = pr.kid("a:latin"); k && !k.attr("typeface").isEmpty()) { l->set |= Look::Font; l->font = k.attr("typeface").left(100); }
    if (pr.kid("a:effectLst").kids.size() || (pr.kid("a:ln") && !pr.at({"a:ln", "a:noFill"}) && !pr.kid("a:ln").kids.isEmpty()))
        lose("Outlines and shadows of letters");
    l->link = link(pr.kid("a:hlinkClick"), at);
}

void Reader::stance(const Node &pr, const Part &at, Stance *s, Look *lk)
{
    if (!pr)
        return;
    if (pr.has("algn")) {
        const QString a = pr.attr("algn");
        s->set |= Stance::Align;
        s->align = a == QLatin1String("ctr") ? Stance::Centre : a == QLatin1String("r") ? Stance::ToRight : a.startsWith(QLatin1String("just")) || a.contains(QLatin1String("ist")) ? Stance::Justify : Stance::ToLeft;
    }
    if (pr.has("rtl")) { s->set |= Stance::Rtl; s->rtl = pr.yes("rtl"); }
    if (pr.has("marL")) { s->set |= Stance::Left; s->left = float(qBound(0., pr.num("marL") / EMU, 4000.)); }
    if (pr.has("indent")) { s->set |= Stance::Indent; s->indent = float(qBound(-4000., pr.num("indent") / EMU, 4000.)); }
    const auto gap = [](const Node &n, float *v) {
        if (const Node &p = n.kid("a:spcPct")) { *v = float(qBound(0., p.num("val") / 100000, 20.)); return true; }
        if (const Node &p = n.kid("a:spcPts")) { *v = -float(qBound(0., p.num("val") / 100, 1584.)); return true; }
        return false;
    };
    if (gap(pr.kid("a:lnSpc"), &s->spacing)) s->set |= Stance::Spacing;
    if (gap(pr.kid("a:spcBef"), &s->before)) s->set |= Stance::Before;
    if (gap(pr.kid("a:spcAft"), &s->after)) s->set |= Stance::After;
    if (const Node &c = pr.kid("a:buClr")) { s->set |= Stance::BulletInk; s->signInk = ink(c); }
    if (pr.kid("a:buClrTx")) { s->set |= Stance::BulletInk; s->signInk = Ink(); }
    if (const Node &c = pr.kid("a:buSzPct")) { s->set |= Stance::BulletSize; s->signSize = float(c.num("val", 100000) / 100000); }
    if (const Node &c = pr.kid("a:buSzPts")) { s->set |= Stance::BulletSize; s->signSize = -float(c.num("val", 1200) / 100); }
    if (const Node &c = pr.kid("a:buFont")) { s->set |= Stance::BulletFont; s->signFont = c.attr("typeface").left(100); }
    if (pr.kid("a:buNone")) { s->set |= Stance::Bullet; s->marks = Stance::NoMark; }
    if (const Node &c = pr.kid("a:buChar")) { s->set |= Stance::Bullet; s->marks = Stance::Sign; s->sign = c.attr("char").left(4); }
    if (pr.kid("a:buBlip")) { s->set |= Stance::Bullet; s->marks = Stance::Sign; s->sign = QStringLiteral("•"); lose("Pictures used as bullets"); }
    if (const Node &c = pr.kid("a:buAutoNum")) {
        s->set |= Stance::Bullet;
        s->marks = Stance::Number;
        s->numbering = c.attr("type", QStringLiteral("arabicPeriod")).left(40);
        s->from = int(qBound(1., c.num("startAt", 1), 32767.));
    }
    if (const Node &t = pr.kid("a:tabLst")) {
        s->set |= Stance::Tabs;
        for (const Node &k : t.kids)
            if (s->tabs.size() < 32)
                s->tabs << float(k.num("pos") / EMU);
    }
    if (lk)
        look(pr.kid("a:defRPr"), at, lk);
}

Levels Reader::levels(const Node &list, const Part &at)
{
    Levels l(LEVELS);
    Level all;
    stance(list.kid("a:defPPr"), at, &all.p, &all.r);
    bool any = all.p.set || all.r.set;
    for (int i = 0; i < LEVELS; ++i) {
        l[i] = all;
        const Node &n = list.kid(QStringLiteral("a:lvl%1pPr").arg(i + 1).toLatin1().constData());
        Level own;
        stance(n, at, &own.p, &own.r);
        l[i].p.over(own.p);
        l[i].r.over(own.r);
        any |= bool(n);
    }
    return any ? l : Levels();
}

void Reader::words(const Node &body, const Part &at, Words *w)
{
    const Node &b = body.kid("a:bodyPr");
    if (b.has("lIns") || b.has("tIns") || b.has("rIns") || b.has("bIns")) {
        w->set |= Words::Inset;
        w->l = float(qBound(0., b.num("lIns", 91440) / EMU, 2000.));
        w->t = float(qBound(0., b.num("tIns", 45720) / EMU, 2000.));
        w->r = float(qBound(0., b.num("rIns", 91440) / EMU, 2000.));
        w->b = float(qBound(0., b.num("bIns", 45720) / EMU, 2000.));
    }
    if (b.has("anchor")) { w->set |= Words::Anchor; w->anchor = b.attr("anchor") == QLatin1String("ctr") ? 1 : b.attr("anchor") == QLatin1String("b") ? 2 : 0; }
    if (b.has("wrap")) { w->set |= Words::Wrap; w->wrap = b.attr("wrap") != QLatin1String("none"); }
    if (b.has("vert")) { w->set |= Words::Turn; w->turn = b.attr("vert") == QLatin1String("horz") ? QString() : b.attr("vert").left(20); }
    if (b.has("numCol")) { w->set |= Words::Columns; w->columns = int(qBound(1., b.num("numCol", 1), 16.)); w->gutter = float(b.num("spcCol") / EMU); }
    if (b.kid("a:normAutofit")) { w->set |= Words::FitS; w->fit = Words::Shrink; }
    if (b.kid("a:spAutoFit")) { w->set |= Words::FitS; w->fit = Words::Grow; }
    if (b.kid("a:noAutofit")) { w->set |= Words::FitS; w->fit = Words::Fixed; }
    if (const Node &warp = b.kid("a:prstTxWarp"); warp && warp.attr("prst") != QLatin1String("textNoShape"))
        lose("Bent text");
    const Levels own = levels(body.kid("a:lstStyle"), at);
    if (w->levels.isEmpty())
        w->levels = own;
    else
        for (int i = 0; i < own.size(); ++i) {
            w->levels[i].p.over(own[i].p);
            w->levels[i].r.over(own[i].r);
        }
    int letters = 0;
    for (const Node &p : body.kids) {
        if (p.name != QLatin1String("a:p") || w->paras.size() >= 20000)
            continue;
        Para q;
        q.level = int(qBound(0., p.kid("a:pPr").num("lvl"), LEVELS - 1.));
        stance(p.kid("a:pPr"), at, &q.stance, nullptr);
        look(p.kid("a:endParaRPr"), at, &q.end);
        for (const Node &r : p.kids) {
            Run run;
            if (r.name == QLatin1String("a:r") || r.name == QLatin1String("a:fld")) {
                run.text = r.kid("a:t").text;
                run.text.replace(u'\n', u' ').replace(u'\r', u' ');
                run.text.replace(QChar(0x0b), QChar(0x2028));
                if (r.name == QLatin1String("a:fld"))
                    run.field = r.attr("type", QStringLiteral("text")).left(40);
            } else if (r.name == QLatin1String("a:br")) {
                run.text = QChar(0x2028);
            } else {
                continue;
            }
            look(r.kid("a:rPr"), at, &run.look);
            letters += run.text.size();
            if (letters > 2000000)
                break;
            if (q.runs.size() >= 5000)          // the letters are kept, but look like those before
                q.runs.last().text += run.text;
            else if (!run.text.isEmpty())
                q.runs << run;
        }
        w->paras << q;
    }
    w->tidy();
}

void Reader::place(const Node &x, Element *e)
{
    if (!x)
        return;
    const auto far = [](double v) { return qBound(-2e6, v / EMU, 2e6); };
    e->box = QRectF(far(x.kid("a:off").num("x")), far(x.kid("a:off").num("y")), qMax(0., far(x.kid("a:ext").num("cx"))), qMax(0., far(x.kid("a:ext").num("cy"))));
    e->angle = float(std::fmod(x.num("rot") / 60000, 360));
    e->flipH = x.yes("flipH");
    e->flipV = x.yes("flipV");
    e->placed = true;
}

void Reader::shape(const Node &pr, const Part &at, Element *e, const Fill *group)
{
    place(pr.kid("a:xfrm"), e);
    if (const Node &g = pr.kid("a:prstGeom")) {
        e->geom = g.attr("prst", QStringLiteral("rect")).left(60);
        for (const Node &k : g.kid("a:avLst").kids)
            if (e->adj.size() < 16)
                e->adj.append({k.attr("name").left(20), qBound(-1e9, k.attr("fmla").section(u' ', 1, 1).toDouble(), 1e9)});
        if (e->geom.isEmpty())
            e->geom = QStringLiteral("rect");
    } else if (const Node &c = pr.kid("a:custGeom")) {
        e->geom.clear();
        const double w = qMax(1., e->box.width() * EMU), h = qMax(1., e->box.height() * EMU);
        int steps = 0;
        for (const Node &path : c.kid("a:pathLst").kids) {
            Stroke s;
            s.size = QSizeF(path.num("w"), path.num("h"));
            if (s.size.width() <= 0) s.size.setWidth(w);
            if (s.size.height() <= 0) s.size.setHeight(h);
            Guides g(s.size.width() == path.num("w") ? path.num("w") : w, s.size.height() == path.num("h") ? path.num("h") : h);
            g.add(c.kid("a:avLst"));
            g.add(c.kid("a:gdLst"));
            s.filled = path.attr("fill") != QLatin1String("none");
            s.stroked = path.yes("stroke", true);
            QPointF now;
            const auto pt = [&](const Node &n, int i) {
                int k = 0;
                for (const Node &p : n.kids)
                    if (p.name == QLatin1String("a:pt") && k++ == i)
                        return QPointF(g.of(p.attr("x")), g.of(p.attr("y")));
                return QPointF();
            };
            const auto curve = [&](QPointF a, QPointF b, QPointF to) {
                s.steps.append(Stroke::Step{Stroke::Cubic, float(to.x()), float(to.y()), float(a.x()), float(a.y()), float(b.x()), float(b.y())});
                now = to;
            };
            for (const Node &k : path.kids) {
                if (++steps > 200000)
                    break;
                if (k.name == QLatin1String("a:moveTo") || k.name == QLatin1String("a:lnTo")) {
                    now = pt(k, 0);
                    s.steps.append(Stroke::Step{k.name == QLatin1String("a:moveTo") ? Stroke::Move : Stroke::To, float(now.x()), float(now.y())});
                } else if (k.name == QLatin1String("a:cubicBezTo")) {
                    curve(pt(k, 0), pt(k, 1), pt(k, 2));
                } else if (k.name == QLatin1String("a:quadBezTo")) {
                    const QPointF q = pt(k, 0), to = pt(k, 1), from = now;
                    curve(from + (q - from) * 2 / 3, to + (q - to) * 2 / 3, to);
                } else if (k.name == QLatin1String("a:arcTo")) {
                    const double rx = g.of(k.attr("wR")), ry = g.of(k.attr("hR")), rad = 3.14159265358979 / 10800000;
                    const double a0 = g.of(k.attr("stAng")) * rad, sweep = qBound(-6.2832, g.of(k.attr("swAng")) * rad, 6.2832);
                    const auto param = [&](double a) { return std::atan2(rx * std::sin(a), ry * std::cos(a)); };
                    const double t0 = param(a0);
                    double t1 = param(a0 + sweep);
                    if (std::fabs(sweep) > 6.283) t1 = t0 + (sweep > 0 ? 6.28318530718 : -6.28318530718);
                    else if (sweep > 0) while (t1 < t0) t1 += 6.28318530718;
                    else while (t1 > t0) t1 -= 6.28318530718;
                    const QPointF centre(now.x() - rx * std::cos(t0), now.y() - ry * std::sin(t0));
                    const int n = qBound(1, int(std::ceil(std::fabs(t1 - t0) / 1.5708 - 1e-9)), 8);
                    const double d = (t1 - t0) / n, kappa = 4. / 3 * std::tan(d / 4);
                    for (int i = 0; i < n; ++i) {
                        const double a = t0 + d * i, b = a + d;
                        const QPointF p0(centre.x() + rx * std::cos(a), centre.y() + ry * std::sin(a)), p1(centre.x() + rx * std::cos(b), centre.y() + ry * std::sin(b));
                        curve(p0 + QPointF(-rx * std::sin(a), ry * std::cos(a)) * kappa, p1 - QPointF(-rx * std::sin(b), ry * std::cos(b)) * kappa, p1);
                    }
                } else if (k.name == QLatin1String("a:close")) {
                    s.steps.append(Stroke::Step{Stroke::Close});
                }
            }
            if (e->strokes.size() < 500)
                e->strokes << s;
        }
        if (e->strokes.isEmpty())
            e->geom = QStringLiteral("rect");
    }
    e->filled = fill(pr, at, &e->fill, group);
    e->lined = line(pr.kid("a:ln"), &e->line);
    if (const Node &fx = pr.kid("a:effectLst"))
        shadow(fx, &e->shadow);
    if (pr.kid("a:scene3d").kid("a:camera").attr("prst", QStringLiteral("orthographicFront")) != QLatin1String("orthographicFront") || pr.deep("a:bevelT"))
        lose("Depth and slant of shapes");
}

void Reader::style(const Node &st, const Node &pr, Element *e)
{
    if (!st || base < 0)
        return;
    const Theme &t = bases[base].theme;
    if (!e->filled) {
        const int i = int(st.kid("a:fillRef").num("idx"));
        if (i > 0) {
            Node one;
            one.name = QStringLiteral("a");
            one.kids << (i > 1000 ? t.grounds.kids.value(i - 1001) : t.fills.kids.value(i - 1));
            fill(one, {}, &e->fill);
            give(e->fill, ink(st.kid("a:fillRef")));
            e->filled = true;
        }
    }
    if (!e->lined) {
        const int i = int(st.kid("a:lnRef").num("idx"));
        const Line own = e->line;
        if (i > 0) {
            Line l;
            line(t.lines.kids.value(i - 1), &l);
            give(l.fill, ink(st.kid("a:lnRef")));
            const Node &ln = pr.kid("a:ln");
            if (ln.has("w")) l.width = own.width;
            if (ln.kid("a:prstDash")) l.dash = own.dash;
            if (ln.kid("a:headEnd")) l.head = own.head;
            if (ln.kid("a:tailEnd")) l.tail = own.tail;
            e->line = l;
            e->lined = true;
        }
    }
    if (!pr.kid("a:effectLst")) {
        const int i = int(st.kid("a:effectRef").num("idx"));
        if (i > 0 && t.effects.kids.value(i - 1).kid("a:effectLst").kid("a:outerShdw")) {
            shadow(t.effects.kids.value(i - 1).kid("a:effectLst"), &e->shadow);
            e->shadow.ink = given(e->shadow.ink, ink(st.kid("a:effectRef")));
        }
    }
    if (const Node &f = st.kid("a:fontRef")) {
        const Ink c = ink(f);
        Level l;
        if (c.kind != Ink::None) {
            l.r.set |= Look::Colour;
            l.r.ink = c;
        }
        if (f.attr("idx") == QLatin1String("major")) {
            l.r.set |= Look::Font;
            l.r.font = QStringLiteral("+mj-lt");
        }
        if (l.r.set)
            e->words.levels = Levels(LEVELS, l);
    }
}

void Reader::ground(const Node &bg, const Part &at, bool *has, Fill *f)
{
    if (!bg)
        return;
    if (const Node &pr = bg.kid("p:bgPr")) {
        *has = fill(pr, at, f);
    } else if (const Node &ref = bg.kid("p:bgRef"); ref && base >= 0) {
        const int i = int(ref.num("idx"));
        const Theme &t = bases[base].theme;
        Node one;
        one.name = QStringLiteral("a");
        one.kids << (i > 1000 ? t.grounds.kids.value(i - 1001) : t.fills.kids.value(i - 1));
        const Ink c = ink(ref);
        if (!fill(one, {}, f) || f->kind == Fill::None)
            *f = Fill::of(c);
        else
            give(*f, c);
        *has = f->kind != Fill::None;
    }
}

bool Reader::table(const Node &tbl, const Part &at, Element *e)
{
    QSharedDataPointer<Table> t(new Table);
    for (const Node &g : tbl.kid("a:tblGrid").kids)
        if (g.name == QLatin1String("a:gridCol") && t->cols.size() < 200)
            t->cols << float(qBound(1., g.num("w") / EMU, 1e5));
    const Node &pr = tbl.kid("a:tblPr");
    t->head = pr.yes("firstRow");
    t->bands = pr.yes("bandRow");
    const int C = t->cols.size();
    QVector<const Node *> rows;
    for (const Node &r : tbl.kids)
        if (r.name == QLatin1String("a:tr") && rows.size() < 1000)
            rows << &r;
    const int R = rows.size();
    if (!C || !R || C * R > 40000)
        return false;

    // What its style says of a cell is written down on the cell.
    const QString id = pr.kid("a:tableStyleId").text.toUpper();
    const Node *look = nullptr;
    for (const Node &s : tableStyles.kids)
        if (s.attr("styleId").toUpper() == id)
            look = &s;
    static const QHash<QString, Slot> medium = {
        {"{073A0DAA-6AF3-43AB-8588-CEC1D06C72B9}", Tx1}, {"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}", Accent1}, {"{21E4AEA4-8DFA-4A89-87EB-49C32662AFE0}", Accent2},
        {"{F5AB1C69-6EDB-4FF4-983F-18BD219EF322}", Accent3}, {"{00A15C55-8517-42AA-B614-E9B94910E393}", Accent4}, {"{7DF18680-E054-41AD-8BC1-D1AEF772440D}", Accent5},
        {"{93296810-A885-4BE3-A3E7-6D5BEEA58F35}", Accent6}};
    const auto dress = [&](Cell &c, int r, int k) {
        const bool head = t->head && !r, tail = pr.yes("lastRow") && r == R - 1, first = pr.yes("firstCol") && !k, last = pr.yes("lastCol") && k == C - 1;
        const bool band = t->bands && (r - (t->head ? 1 : 0)) % 2 == 0;
        Level l;
        const auto text = [&](const Ink &i, bool bold) {
            if (i.kind != Ink::None) { l.r.set |= Look::Colour; l.r.ink = i; }
            if (bold) { l.r.set |= Look::Bold; l.r.bold = true; }
        };
        if (look) {
            const auto part = [&](const char *n) {
                const Node &p = look->kid(n);
                if (!p)
                    return;
                const Node &s = p.kid("a:tcStyle"), &b = s.kid("a:tcBdr");
                Fill f;
                if (fill(s.kid("a:fill"), at, &f)) {
                    c.fill = f;
                } else if (const Node &fr = s.kid("a:fillRef"); fr && base >= 0 && fr.num("idx") > 0) {
                    Node one;
                    one.kids << bases[base].theme.fills.kids.value(int(fr.num("idx")) - 1);
                    if (fill(one, {}, &f)) {
                        give(f, ink(fr));
                        c.fill = f;
                    }
                }
                const bool whole = !qstrcmp(n, "a:wholeTbl"), across = !qstrcmp(n, "a:firstRow") || !qstrcmp(n, "a:lastRow");
                const auto side = [&](int i, const char *outer, const char *inner, bool edge) {
                    const Node &o = b.kid(edge ? outer : inner);
                    Line ln;
                    if (o && line(o.kid("a:ln"), &ln))
                        c.side[i] = ln;
                    else if (const Node &lr = o.kid("a:lnRef"); lr && base >= 0) {
                        line(bases[base].theme.lines.kids.value(qMax(0, int(lr.num("idx")) - 1)), &ln);
                        give(ln.fill, ink(lr));
                        c.side[i] = ln;
                    }
                };
                side(0, "a:left", "a:insideV", !k);
                side(2, "a:right", "a:insideV", k == C - 1);
                side(1, "a:top", "a:insideH", !r || (!whole && across));
                side(3, "a:bottom", "a:insideH", r == R - 1 || (!whole && across));
                const Node &tx = p.kid("a:tcTxStyle");
                Ink i = ink(tx);
                if (i.kind == Ink::None)
                    i = ink(tx.kid("a:fontRef"));
                text(i, tx.attr("b") == QLatin1String("on"));
            };
            part("a:wholeTbl");
            if (band && !head) part("a:band1H");
            else if (t->bands && !head) part("a:band2H");
            if (last) part("a:lastCol");
            if (first) part("a:firstCol");
            if (tail) part("a:lastRow");
            if (head) part("a:firstRow");
        } else if (const auto m = medium.constFind(id); m != medium.constEnd()) {
            Ink pale = Ink::of(*m);
            pale.mods.append({Ink::Tint, band ? .4f : .2f});
            const bool strong = head || tail || first || last;
            c.fill = Fill::of(strong ? Ink::of(*m) : pale);
            text(Ink::of(strong ? Bg1 : Tx1), strong);
            for (int i = 0; i < 4; ++i) {
                c.side[i].fill = Fill::of(Ink::of(Bg1));
                c.side[i].width = (head && i == 3) || (tail && i == 1) ? 3 : 1;
            }
        } else if (id == QLatin1String("{5940675A-B579-460E-94D1-54222C63F5DA}")) {
            for (Line &s : c.side) {
                s.fill = Fill::of(Ink::of(Tx1));
                s.width = 1;
            }
        } else if (!id.isEmpty() && id != QLatin1String("{2D5ABB26-0587-4C30-8999-92F81FD0307C}")) {
            lose("The style of a table");
        }
        if (l.r.set)
            c.words.levels = Levels(LEVELS, l);
    };

    t->cells = QVector<Cell>(R * C);
    for (int r = 0; r < R; ++r) {
        t->rows << float(qBound(1., rows[r]->num("h") / EMU, 1e5));
        int k = 0;
        for (const Node &tc : rows[r]->kids) {
            if (tc.name != QLatin1String("a:tc") || k >= C)
                continue;
            Cell &c = t->at(r, k);
            c.words.paras.clear();
            dress(c, r, k);
            words(tc.kid("a:txBody"), at, &c.words);
            if (c.words.paras.isEmpty())
                c.words.paras << Para();
            const Node &p = tc.kid("a:tcPr");
            c.words.set |= Words::Inset | Words::Anchor;
            c.words.l = float(qBound(0., p.num("marL", 91440) / EMU, 500.));
            c.words.r = float(qBound(0., p.num("marR", 91440) / EMU, 500.));
            c.words.t = float(qBound(0., p.num("marT", 45720) / EMU, 500.));
            c.words.b = float(qBound(0., p.num("marB", 45720) / EMU, 500.));
            c.words.anchor = p.attr("anchor") == QLatin1String("ctr") ? 1 : p.attr("anchor") == QLatin1String("b") ? 2 : 0;
            if (p.has("vert") && p.attr("vert") != QLatin1String("horz")) { c.words.set |= Words::Turn; c.words.turn = p.attr("vert").left(20); }
            Fill f;
            if (fill(p, at, &f))
                c.fill = f;
            static const char *sides[] = {"a:lnL", "a:lnT", "a:lnR", "a:lnB"};
            for (int i = 0; i < 4; ++i)
                if (const Node &ln = p.kid(sides[i])) {
                    Line l = c.side[i];
                    if (line(ln, &l))
                        c.side[i] = l;
                }
            c.across = int(qBound(1., tc.num("gridSpan", 1), double(C - k)));
            c.down = int(qBound(1., tc.num("rowSpan", 1), double(R - r)));
            c.covered = tc.yes("hMerge") || tc.yes("vMerge");
            ++k;
        }
    }
    // Only what a neighbour really covers is covered.
    QVector<bool> under(R * C, false);
    for (int r = 0; r < R; ++r)
        for (int k = 0; k < C; ++k) {
            Cell &c = t->at(r, k);
            if (under[r * C + k]) {
                c.covered = true;
                c.across = c.down = 1;
                continue;
            }
            c.covered = false;
            for (int i = r; i < r + c.down; ++i)
                for (int j = k; j < k + c.across; ++j)
                    if (i != r || j != k)
                        under[i * C + j] = true;
        }
    e->kind = Element::Grid;
    e->table = t;
    return true;
}

bool Reader::chart(const QString &name, Element *e)
{
    const Node root = tree(zip.file(name));
    const Node &ch = root.kid("c:chart"), &plot = ch.kid("c:plotArea");
    QSharedDataPointer<Chart> c(new Chart);
    const Node *kind = nullptr;
    int kinds = 0;
    static const QHash<QString, Chart::Kind> known = {
        {"c:barChart", Chart::Columns}, {"c:bar3DChart", Chart::Columns}, {"c:lineChart", Chart::Lines}, {"c:line3DChart", Chart::Lines}, {"c:areaChart", Chart::Area}, {"c:area3DChart", Chart::Area},
        {"c:pieChart", Chart::Pie}, {"c:pie3DChart", Chart::Pie}, {"c:ofPieChart", Chart::Pie}, {"c:doughnutChart", Chart::Ring}, {"c:scatterChart", Chart::Scatter}, {"c:bubbleChart", Chart::Scatter},
        {"c:radarChart", Chart::Lines}, {"c:stockChart", Chart::Lines}};
    for (const Node &k : plot.kids)
        if (known.contains(k.name)) {
            ++kinds;
            if (!kind) {
                kind = &k;
                c->kind = known.value(k.name);
            }
        }
    if (!kind)
        return false;
    if (kinds > 1)
        lose("Charts of two kinds in one");
    if (kind->name.contains(QLatin1String("3D")) || kind->name.contains(QLatin1String("radar")) || kind->name.contains(QLatin1String("bubble")) || kind->name.contains(QLatin1String("stock")) || kind->name.contains(QLatin1String("ofPie")))
        lose("Charts in three dimensions, and radar, bubble and stock charts, become plain ones");
    if (kind->kid("c:barDir").attr("val") == QLatin1String("bar"))
        c->kind = Chart::Bars;
    const QString g = kind->kid("c:grouping").attr("val");
    c->stack = g == QLatin1String("stacked") ? Chart::Stacked : g == QLatin1String("percentStacked") ? Chart::Percent : Chart::Beside;
    const auto points = [](const Node &ref, const std::function<void(int, const QString &)> &f, QString *format = nullptr) {
        const Node *cache = nullptr;
        for (const char *r : {"c:strRef", "c:numRef", "c:multiLvlStrRef"})
            for (const char *k : {"c:strCache", "c:numCache"})
                if (!cache && ref.kid(r).kid(k))
                    cache = &ref.kid(r).kid(k);
        if (!cache && ref.at({"c:multiLvlStrRef", "c:multiLvlStrCache", "c:lvl"}))
            cache = &ref.at({"c:multiLvlStrRef", "c:multiLvlStrCache", "c:lvl"});
        if (!cache)
            cache = ref.kid("c:strLit") ? &ref.kid("c:strLit") : &ref.kid("c:numLit");
        if (format && format->isEmpty())
            *format = cache->kid("c:formatCode").text;
        for (const Node &p : cache->kids)
            if (p.name == QLatin1String("c:pt") && p.num("idx") >= 0 && p.num("idx") < 20000)
                f(int(p.num("idx")), p.kid("c:v").text);
    };
    for (const Node &s : kind->kids) {
        if (s.name != QLatin1String("c:ser") || c->series.size() >= 200)
            continue;
        Chart::Series n;
        points(s.kid("c:tx"), [&](int, const QString &t) { n.name = t; });
        if (n.name.isEmpty())
            n.name = s.kid("c:tx").kid("c:v").text;
        points(s.kid("c:cat"), [&](int i, const QString &t) {
            while (c->cats.size() <= i)
                c->cats << QString();
            c->cats[i] = t;
        });
        const auto numbers = [&](const Node &ref, QVector<double> *to, QString *f) {
            points(ref, [&](int i, const QString &t) {
                while (to->size() <= i)
                    *to << NAN;
                bool good = false;
                const double v = t.toDouble(&good);
                (*to)[i] = good && std::isfinite(v) ? v : NAN;
            }, f);
        };
        numbers(s.kid(c->kind == Chart::Scatter ? "c:yVal" : "c:val"), &n.values, &c->format);
        numbers(s.kid("c:xVal"), &n.xs, nullptr);
        Fill f;
        Line l;
        const Node &pr = s.kid("c:spPr");
        if (fill(pr, {}, &f) && f.kind == Fill::Solid)
            n.ink = f.ink;
        else if ((c->kind == Chart::Lines || c->kind == Chart::Scatter) && line(pr.kid("a:ln"), &l) && l.fill.kind == Fill::Solid)
            n.ink = l.fill.ink;
        if (c->kind == Chart::Lines || c->kind == Chart::Scatter)
            c->dots = s.at({"c:marker", "c:symbol"}).attr("val") != QLatin1String("none");
        c->smooth |= s.kid("c:smooth").yes("val", bool(s.kid("c:smooth")));
        if (s.at({"c:dLbls", "c:showVal"}).yes("val") || s.at({"c:dLbls", "c:showPercent"}).yes("val"))
            c->labels = true;
        if (s.kid("c:trendline") || s.kid("c:errBars"))
            lose("Trend lines and error bars in charts");
        if ((c->kind == Chart::Pie || c->kind == Chart::Ring) && s.kid("c:dPt"))
            lose("Colours of single slices in charts");
        c->series << n;
    }
    if (c->format == QLatin1String("General"))
        c->format.clear();
    if (kind->at({"c:dLbls", "c:showVal"}).yes("val") || kind->at({"c:dLbls", "c:showPercent"}).yes("val"))
        c->labels = true;
    c->legend = bool(ch.kid("c:legend"));
    const Node &val = plot.kid("c:valAx");
    c->grid = bool(val.kid("c:majorGridlines"));
    c->axis = !val.kid("c:delete").yes("val", bool(val.kid("c:delete")));
    c->upward = c->kind == Chart::Bars && plot.at({"c:catAx", "c:scaling", "c:orientation"}).attr("val") != QLatin1String("maxMin");
    c->gap = float(qBound(0., kind->kid("c:gapWidth").num("val", 150) / 100, 5.));
    c->hole = float(qBound(.1, kind->kid("c:holeSize").num("val", 50) / 100, .9));
    if (const Node &r = ch.at({"c:title", "c:tx", "c:rich"})) {
        Words w;
        words(r, {}, &w);
        c->title = w.plain().replace(u'\n', u' ');
    } else if (ch.kid("c:title") && c->series.size() == 1 && !ch.kid("c:autoTitleDeleted").yes("val", bool(ch.kid("c:autoTitleDeleted")))) {
        c->title = c->series[0].name;
    }
    e->kind = Element::Graph;
    e->chart = c;
    Element own;
    shape(root.kid("c:spPr"), {}, &own, nullptr);
    e->fill = own.fill;
    e->line = own.line;
    return true;
}

bool Reader::element(const Node &n, const Part &at, Element *e, int deep, const Fill *group)
{
    const Node *nv = nullptr;
    for (const Node &k : n.kids)
        if (k.name.startsWith(QLatin1String("p:nv")) || k.name.startsWith(QLatin1String("dsp:nv")))
            nv = &k;
    static const Node none;
    if (!nv)
        nv = &none;
    const Node &c = nv->kid("p:cNvPr") ? nv->kid("p:cNvPr") : nv->kid("dsp:cNvPr");
    const Node &p = nv->kid("p:nvPr");
    e->id = int(qBound(0., c.num("id"), 1e9));
    e->name = c.attr("name").left(300);
    e->alt = c.attr("descr").left(4000);
    e->hidden = c.yes("hidden");
    e->link = link(c.kid("a:hlinkClick"), at);
    if (p.kid("a:videoFile") || p.kid("a:audioFile") || p.kid("a:wavAudioFile"))
        lose("Video and sound (its picture stays)");
    if (const Node &ph = p.kid("p:ph")) {
        e->role = ph.attr("type", QStringLiteral("obj")).left(20);
        e->index = int(qBound(0., ph.num("idx"), 1e9));
        e->placed = false;
    }
    for (const Node &k : nv->kids)
        for (const Node &l : k.kids)
            if (l.name.endsWith(QLatin1String("Locks")))
                e->locked = l.yes("noMove");
    const bool dsp = n.name.startsWith(QLatin1String("dsp:"));
    const Node &pr = n.kid(dsp ? "dsp:spPr" : "p:spPr"), &st = n.kid(dsp ? "dsp:style" : "p:style");

    if (n.name == QLatin1String("p:sp") || n.name == QLatin1String("dsp:sp") || n.name == QLatin1String("p:cxnSp")) {
        if (n.name == QLatin1String("p:cxnSp")) {
            e->geom = QStringLiteral("line");
            const Node &x = nv->kid("p:cNvCxnSpPr");
            if (x.kid("a:stCxn") || x.kid("a:endCxn"))
                lose("That a connector follows the shapes it joins (it stays where it is)");
        }
        shape(pr, at, e, group);
        if (e->role.isEmpty())
            e->placed = true;
        style(st, pr, e);
        words(n.kid(dsp ? "dsp:txBody" : "p:txBody"), at, &e->words);
        e->isText = nv->kid("p:cNvSpPr").yes("txBox");
        // All of it equally pale: that is how it is written that a thing is see-through.
        if (e->role.isEmpty()) {
            float a = 1;
            bool same = true, any = false;
            const auto take = [&](const Ink &i) {
                if (i.kind == Ink::None) return;
                if (!any) a = i.alpha();
                same &= std::fabs(a - i.alpha()) < .004f;
                any = true;
            };
            if (e->fill.kind == Fill::Solid) take(e->fill.ink);
            else if (e->fill.kind != Fill::None) same = false;
            if (e->line.fill.kind == Fill::Solid) take(e->line.fill.ink);
            for (const Para &q : e->words.paras)
                for (const Run &r : q.runs)
                    r.look.set & Look::Colour ? take(r.look.ink) : void(same &= false);
            if (any && same && a > .004f && a < .996f) {
                e->opacity = a;
                if (e->fill.kind == Fill::Solid) e->fill.ink = e->fill.ink.withAlpha(1);
                if (e->line.fill.kind == Fill::Solid) e->line.fill.ink = e->line.fill.ink.withAlpha(1);
                for (Para &q : e->words.paras)
                    for (Run &r : q.runs)
                        r.look.ink = r.look.ink.withAlpha(1);
            }
        }
        return true;
    }
    if (n.name == QLatin1String("p:pic")) {
        e->kind = Element::Picture;
        shape(pr, at, e, group);
        style(st, pr, e);
        Fill f;
        Node one;
        one.kids << n.kid("p:blipFill");
        fill(one, at, &f);
        e->media = f.media;
        e->crop = f.crop;
        e->opacity = f.alpha;
        return true;
    }
    if (n.name == QLatin1String("p:graphicFrame")) {
        place(n.kid("p:xfrm"), e);
        e->fill = Fill();
        const Node &d = n.at({"a:graphic", "a:graphicData"});
        if (const Node &t = d.kid("a:tbl"))
            return table(t, at, e);
        if (const Node &ch = d.kid("c:chart")) {
            const Rel r = at.rels.value(ch.attr("r:id"));
            return !r.outside && chart(r.target, e);
        }
        if (const Node &o = d.kid("p:oleObj")) {
            lose("Embedded documents (their picture stays)");
            const Element frame = *e;
            if (!o.kid("p:pic") || !element(o.kid("p:pic"), at, e, deep + 1, nullptr))
                return false;
            e->id = frame.id;
            e->name = frame.name;
            e->box = frame.box;
            return true;
        }
        if (const Node &g = d.kid("dgm:relIds")) {
            lose("Diagrams made from a list (their shapes stay)");
            // The drawing of it is a part beside its data, which says which one.
            const Node data = tree(zip.file(at.rels.value(g.attr("r:dm")).target));
            QString drawing;
            for (const Node &x : data.at({"dgm:extLst"}).kids)
                for (const Node &m : x.kids)
                    if (!m.attr("relId").isEmpty())
                        drawing = at.rels.value(m.attr("relId")).target;
            if (drawing.isEmpty())
                for (const Rel &r : at.rels)
                    if (r.type == QLatin1String("diagramDrawing"))
                        drawing = r.target;
            const Node dr = tree(zip.file(drawing));
            if (!dr)
                return false;
            const QRectF box = e->box;
            e->kind = Element::Group;
            elements(dr.kid("dsp:spTree"), part(drawing), &e->parts, deep + 1);
            for (Element &k : e->parts)
                refit(k, k.box.translated(box.topLeft()));
            return !e->parts.isEmpty();
        }
        lose("Something that is neither text, shape, picture, table nor chart");
        return false;
    }
    if (n.name == QLatin1String("p:grpSp")) {
        const Node &g = n.kid("p:grpSpPr"), &x = g.kid("a:xfrm");
        place(x, e);
        e->kind = Element::Group;
        Fill own;
        const bool has = fill(g, at, &own, group);
        elements(n, at, &e->parts, deep + 1, has ? &own : group);
        if (e->parts.isEmpty())
            return false;
        const QRectF to = e->box;
        e->box = QRectF(x.kid("a:chOff").num("x") / EMU, x.kid("a:chOff").num("y") / EMU, x.kid("a:chExt").num("cx") / EMU, x.kid("a:chExt").num("cy") / EMU);
        if (e->box.isEmpty())
            e->box = to.isEmpty() ? around(e->parts) : QRectF(e->box.topLeft(), to.size());
        refit(*e, to.isEmpty() ? e->box : to);
        return true;
    }
    if (n.name == QLatin1String("p:contentPart"))
        lose("Handwriting");
    return false;
}

void Reader::elements(const Node &tree, const Part &at, QVector<Element> *to, int deep, const Fill *group)
{
    if (deep > MAX_DEEP)
        return lose("Groups within groups, very deep");
    for (const Node &n : tree.kids) {
        if (!n.name.startsWith(QLatin1String("p:")) && !n.name.startsWith(QLatin1String("dsp:")))
            continue;
        if (n.name.contains(QLatin1String(":nv")) || n.name.endsWith(QLatin1String("grpSpPr")) || n.name.endsWith(QLatin1String("extLst")))
            continue;
        if (++count > 200000 || to->size() >= MAX_ELEMENTS)
            return lose("More things than a deck can have");
        Element e;
        if (element(n, at, &e, deep, group))
            to->append(e);
    }
}

void Reader::transition(const Node &t, Transition *to)
{
    if (!t)
        return;
    to->kind = Transition::Fade;
    const QString spd = t.attr("spd", QStringLiteral("fast"));
    to->ms = int(qBound(0., t.num("p14:dur", spd == QLatin1String("slow") ? 750 : spd == QLatin1String("med") ? 500 : 350), 60000.));
    to->click = t.yes("advClick", true);
    to->after = t.has("advTm") ? int(qBound(0., t.num("advTm"), 86400000.)) : -1;
    bool any = false;
    for (const Node &k : t.kids) {
        if (k.name == QLatin1String("p:sndAc") || k.name == QLatin1String("p:extLst"))
            continue;
        any = true;
        if (k.name == QLatin1String("p:push")) {
            to->kind = Transition::Push;
            const QString d = k.attr("dir", QStringLiteral("l"));
            to->from = d == QLatin1String("u") ? 1 : d == QLatin1String("r") ? 2 : d == QLatin1String("d") ? 3 : 0;
        } else if (k.name == QLatin1String("p159:morph")) {
            to->kind = Transition::Morph;
        } else if (k.name == QLatin1String("p:cut")) {
            to->kind = Transition::Cut;
        } else if (k.name != QLatin1String("p:fade")) {
            lose("Transitions other than fade, push and morph become a fade");
        }
    }
    if (!any)
        to->kind = Transition::Cut;
}

QString Reader::read(const QString &path)
{
    const QString why = zip.open(path);
    if (!why.isEmpty())
        return why;
    QString mainPart = QStringLiteral("ppt/presentation.xml");
    for (const Rel &r : relsOf(zip, QString()))
        if (r.type == QLatin1String("officeDocument") && !r.outside)
            mainPart = r.target;
    const Node root = tree(zip.file(mainPart));
    if (root.name != QLatin1String("p:presentation"))
        return zip.has(QStringLiteral("word/document.xml")) || zip.has(QStringLiteral("xl/workbook.xml")) ? QStringLiteral("It is an office file, but not a presentation")
                                                                                                         : QStringLiteral("The file is damaged, or it is not a presentation");
    const Part at = part(mainPart);
    const Node &sz = root.kid("p:sldSz");
    out.size = QSizeF(qBound(72., sz.num("cx", 12192000) / EMU, 4032.), qBound(72., sz.num("cy", 6858000) / EMU, 4032.));
    for (const Rel &r : at.rels)
        if (r.type == QLatin1String("tableStyles") && !r.outside)
            tableStyles = tree(zip.file(r.target));
        else if (r.type == QLatin1String("commentAuthors") || r.type == QLatin1String("authors"))
            lose("Comments");
        else if (r.type == QLatin1String("vbaProject"))
            lose("Macros (they are never run here)");
    if (root.kid("p:embeddedFontLst"))
        lose("Fonts that are packed into the file");
    if (root.kid("p:custShowLst"))
        lose("Shows of only some of the slides");
    if (root.deep("p14:sectionLst"))
        lose("The names of sections");

    plainStyle = root.kid("p:defaultTextStyle");

    for (const Node &m : root.kid("p:sldMasterIdLst").kids) {
        Base b;
        const Rel r = at.rels.value(m.attr("r:id"));
        b.root = tree(zip.file(r.target));
        if (!b.root || r.outside || bases.size() > 200)
            continue;
        b.part = r.target;
        b.at = part(r.target);
        for (const Rel &k : b.at.rels)
            if (k.type == QLatin1String("theme"))
                b.theme = theme(k.target);
        bases << b;
    }
    if (bases.isEmpty())
        return QStringLiteral("The file is damaged: it has no master for its slides");
    // All of them, in their order, whether a slide uses them or not.
    for (int i = 0; i < bases.size(); ++i) {
        base = i;
        masterFor(bases[i], bases[i].root.kid("p:clrMap"));
        const Node list = bases[i].root.kid("p:sldLayoutIdLst");
        const Part mine = bases[i].at;
        for (const Node &l : list.kids)
            if (const Rel r = mine.rels.value(l.attr("r:id")); !r.target.isEmpty() && !r.outside)
                layoutFor(r.target, {});
    }

    QStringList parts;
    for (const Node &s : root.kid("p:sldIdLst").kids) {
        const Rel r = at.rels.value(s.attr("r:id"));
        if (!r.outside && !r.target.isEmpty() && parts.size() < MAX_SLIDES) {
            parts << r.target;
            uids.insert(r.target.toLower(), newStamp());
        }
    }
    int damaged = 0;
    for (const QString &name : std::as_const(parts)) {
        const Node s = tree(zip.file(name));
        if (!s) {
            ++damaged;
            continue;
        }
        const Part mine = part(name);
        SlideP sp(new Slide);
        Slide &slide = *sp;
        slide.uid = uids.value(name.toLower());
        QString layout;
        for (const Rel &r : mine.rels) {
            if (r.type == QLatin1String("slideLayout") && !r.outside)
                layout = r.target;
            else if (r.type == QLatin1String("comments"))
                lose("Comments");
            else if (r.type == QLatin1String("notesSlide") && !r.outside) {
                const Node n = tree(zip.file(r.target));
                for (const Node &k : n.at({"p:cSld", "p:spTree"}).kids)
                    if (k.at({"p:nvSpPr", "p:nvPr", "p:ph"}).attr("type") == QLatin1String("body")) {
                        Words w;
                        words(k.kid("p:txBody"), {}, &w);
                        slide.notes = w.plain().replace(QChar(0x2028), u'\n');
                    }
            }
        }
        const QPair<int, int> l = layoutFor(layout, s.at({"p:clrMapOvr", "a:overrideClrMapping"}));
        slide.master = l.first;
        slide.layout = l.second;
        slide.hidden = !s.yes("show", true);
        slide.masterShown = s.yes("showMasterSp", true);
        ground(s.at({"p:cSld", "p:bg"}), mine, &slide.grounded, &slide.ground);
        elements(s.at({"p:cSld", "p:spTree"}), mine, &slide.elements, 0);
        transition(s.kid("p:transition"), &slide.transition);
        if (s.kid("p:timing").deep("p:bldP") || s.kid("p:timing").deep("p:animEffect") || s.kid("p:timing").deep("p:set") || s.kid("p:timing").deep("p:anim"))
            lose("Animations");
        // Numbers that are its own, whatever the file says.
        QSet<int> seen;
        int most = 1;
        eachElement(const_cast<const Slide &>(slide).elements, [&](const Element &e) { most = qMax(most, e.id); });
        slide.nextId = qMin(most, 1000000000) + 1;
        eachElement(slide.elements, [&](Element &e) {
            if (e.id < 2 || seen.contains(e.id))
                e.id = newId(slide);
            seen.insert(e.id);
        });
        settle(out, slide);
        out.slides << sp;
    }
    if (out.slides.isEmpty() && damaged)
        return QStringLiteral("The file is damaged: none of its slides can be read");
    if (damaged)
        lose("Slides that are damaged");
    const Node core = tree(zip.file(QStringLiteral("docProps/core.xml")));
    out.title = core.kid("dc:title").text.left(1000);
    out.author = core.kid("dc:creator").text.left(1000);
    out.subject = core.kid("dc:subject").text.left(1000);
    return {};
}

} // namespace

QString readPptx(const QString &path, State *out, QStringList *losses)
{
    State s;
    Reader r(&s, losses);
    const QString why = r.read(path);
    if (why.isEmpty())
        *out = s;
    return why;
}

QString readPptx(const QByteArray &bytes, State *out)
{
    QTemporaryFile f;
    if (!f.open() || f.write(bytes) != bytes.size() || !f.flush())
        return QStringLiteral("There is no room to unpack it");
    return readPptx(f.fileName(), out, nullptr);
}

} // namespace deck
