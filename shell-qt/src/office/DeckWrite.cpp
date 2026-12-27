#include "DeckPaint.h"
#include "Zip.h"

/* Writing .pptx, after ECMA-376. Everything a reader has to have is there, the
 * numbers behind the charts included, so that they can be changed elsewhere. */
namespace deck {

namespace {

const QLatin1String NS(" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
                       " xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"");
const QLatin1String HEAD("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n");
const QLatin1String REL("http://schemas.openxmlformats.org/officeDocument/2006/relationships/");
const char *const MAPPED[SLOTS] = {"bg1", "tx1", "bg2", "tx2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};

QString esc(const QString &t)
{
    QString o;
    o.reserve(t.size() + 16);
    for (int i = 0; i < t.size(); ++i) {
        const QChar c = t[i];
        switch (c.unicode()) {
        case '&': o += QLatin1String("&amp;"); break;
        case '<': o += QLatin1String("&lt;"); break;
        case '>': o += QLatin1String("&gt;"); break;
        case '"': o += QLatin1String("&quot;"); break;
        default:
            if (c.isHighSurrogate() && i + 1 < t.size() && t[i + 1].isLowSurrogate()) {
                o += c;
                o += t[++i];
            } else if (!c.isSurrogate() && (c.unicode() >= 0x20 || c == u'\t' || c == u'\n') && c.unicode() < 0xfffe) {
                o += c;
            }
        }
    }
    return o;
}
QString emu(double pt) { return QString::number(qint64(std::llround(pt * 12700))); }
QString part(double v) { return QString::number(qint64(std::llround(v * 100000))); }

struct Rels {
    QString xml;
    int n = 0;
    QString add(const QString &type, const QString &target, bool outside = false)
    {
        const QString id = QStringLiteral("rId%1").arg(++n);
        xml += QStringLiteral("<Relationship Id=\"%1\" Type=\"%2\" Target=\"%3\"%4/>").arg(id, type.contains(u':') ? type : REL + type, esc(target), outside ? QStringLiteral(" TargetMode=\"External\"") : QString());
        return id;
    }
    QByteArray bytes() const
    { return (HEAD + QStringLiteral("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">") + xml + QStringLiteral("</Relationships>")).toUtf8(); }
};

class Writer
{
public:
    explicit Writer(const State &s) : in(s) {}
    QByteArray write(const QString &kind, QString *why);

private:
    void put(const QString &name, const QByteArray &b, const char *type = nullptr)
    {
        parts.append({name, b});
        if (type)
            types += QStringLiteral("<Override PartName=\"/%1\" ContentType=\"%2\"/>").arg(name, QLatin1String(type));
    }
    void put(const QString &name, const QString &xml, const char *type) { put(name, (HEAD + xml).toUtf8(), type); }

    QString media(const MediaP &m, Rels &rels);
    QString colour(const Ink &i) const;
    QString fill(const Fill &f, Rels &rels);
    QString line(const Line &l, const char *tag = "a:ln");
    QString shadow(const Shadow &s) const;
    QString place(const Element &e, const char *tag = "a:xfrm") const;
    QString shape(const Element &e) const;
    QString link(const QString &url, Rels &rels);
    QString look(const Look &l, const char *tag, Rels &rels);
    QString stance(const Stance &s, int level, const char *tag, const Look *look, Rels &rels);
    QString levels(const Levels &l, const char *tag, Rels &rels);
    QString body(const Words &w, const Element *e, const char *tag, Rels &rels, const Levels *bake = nullptr);
    QString element(const Element &e, Rels &rels);
    QString tree(const QVector<Element> &all, Rels &rels);
    QString table(const Element &e, Rels &rels);
    QString chart(const Chart &c);              // the name of its part
    QString ground(bool has, const Fill &f, Rels &rels);
    QString transition(const Transition &t) const;
    QByteArray theme(const Master &m) const;

    const State &in;
    const Scene *at = nullptr;                  // the slide being written
    float pale = 1;
    QList<Zip::Part> parts;
    QString types;
    QHash<QByteArray, QString> pictures;
    QStringList endings;
    QHash<quint64, int> slides;
    int charts = 0, fields = 0;
};

QString Writer::media(const MediaP &m, Rels &rels)
{
    QString &name = pictures[m->hash];
    if (name.isEmpty()) {
        name = QStringLiteral("image%1.%2").arg(pictures.size()).arg(m->ext);
        parts.append({QStringLiteral("ppt/media/") + name, m->bytes});
        if (!endings.contains(m->ext))
            endings << m->ext;
    }
    return rels.add(QStringLiteral("image"), QStringLiteral("../media/") + name);
}

QString Writer::colour(const Ink &i) const
{
    static const char *names[] = {"lumMod", "lumOff", "satMod", "satOff", "shade", "tint", "alpha", "alphaMod", "hueMod", "hueOff", "gray", "inv", "lum", "sat"};
    const Ink k = pale < 1 ? i.withAlpha(i.alpha() * pale) : i;
    QString mods;
    for (const auto &m : k.mods)
        if (m.first == Ink::Gray || m.first == Ink::Inverse)
            mods += QStringLiteral("<a:%1/>").arg(QLatin1String(names[m.first]));
        else
            mods += QStringLiteral("<a:%1 val=\"%2\"/>").arg(QLatin1String(names[m.first]), m.first == Ink::HueOff ? QString::number(qRound(m.second * 21600000)) : part(m.second));
    if (k.kind == Ink::Theme)
        return QStringLiteral("<a:schemeClr val=\"%1\">%2</a:schemeClr>").arg(QLatin1String(MAPPED[qBound(0, int(k.slot), SLOTS - 1)]), mods);
    if (k.kind == Ink::Given)
        return QStringLiteral("<a:schemeClr val=\"phClr\">%1</a:schemeClr>").arg(mods);
    return QStringLiteral("<a:srgbClr val=\"%1\">%2</a:srgbClr>").arg(QString::number(k.rgb & 0xffffff, 16).rightJustified(6, u'0').toUpper(), mods);
}

QString Writer::fill(const Fill &f, Rels &rels)
{
    switch (f.kind) {
    case Fill::None: break;
    case Fill::Solid: return QStringLiteral("<a:solidFill>") + colour(f.ink) + QStringLiteral("</a:solidFill>");
    case Fill::Gradient: {
        QString s = QStringLiteral("<a:gradFill rotWithShape=\"1\"><a:gsLst>");
        QVector<Fill::Stop> stops = f.stops;
        if (stops.size() == 1)
            stops << Fill::Stop{1, stops[0].ink};
        for (const Fill::Stop &t : stops)
            s += QStringLiteral("<a:gs pos=\"%1\">").arg(part(qBound(0.f, t.at, 1.f))) + colour(t.ink) + QStringLiteral("</a:gs>");
        const double a = std::fmod(std::fmod(f.angle, 360) + 360, 360);
        return s + QStringLiteral("</a:gsLst>") + (f.radial ? QStringLiteral("<a:path path=\"circle\"><a:fillToRect l=\"50000\" t=\"50000\" r=\"50000\" b=\"50000\"/></a:path>")
                                                             : QStringLiteral("<a:lin ang=\"%1\" scaled=\"0\"/>").arg(qRound(a * 60000))) + QStringLiteral("</a:gradFill>");
    }
    case Fill::Picture: {
        if (!f.media)
            break;
        QString s = QStringLiteral("<a:blipFill dpi=\"0\" rotWithShape=\"1\"><a:blip r:embed=\"%1\">").arg(media(f.media, rels));
        if (f.alpha * pale < .999f)
            s += QStringLiteral("<a:alphaModFix amt=\"%1\"/>").arg(part(f.alpha * pale));
        s += QStringLiteral("</a:blip>");
        const QRectF &c = f.crop;
        s += c == QRectF(0, 0, 1, 1) ? QStringLiteral("<a:srcRect/>")
                                     : QStringLiteral("<a:srcRect l=\"%1\" t=\"%2\" r=\"%3\" b=\"%4\"/>").arg(part(c.left()), part(c.top()), part(1 - c.right()), part(1 - c.bottom()));
        return s + (f.tile ? QStringLiteral("<a:tile tx=\"0\" ty=\"0\" sx=\"%1\" sy=\"%1\" flip=\"none\" algn=\"tl\"/>").arg(part(f.tileScale)) : QStringLiteral("<a:stretch><a:fillRect/></a:stretch>"))
             + QStringLiteral("</a:blipFill>");
    }
    case Fill::Pattern:
        return QStringLiteral("<a:pattFill prst=\"%1\"><a:fgClr>").arg(esc(f.pattern.isEmpty() ? QStringLiteral("pct50") : f.pattern)) + colour(f.stops.value(0).ink)
             + QStringLiteral("</a:fgClr><a:bgClr>") + colour(f.stops.value(1).ink) + QStringLiteral("</a:bgClr></a:pattFill>");
    }
    return QStringLiteral("<a:noFill/>");
}

QString Writer::line(const Line &l, const char *tag)
{
    const QString t = QLatin1String(tag);
    if (l.fill.kind == Fill::None)
        return QStringLiteral("<%1 w=\"%2\"><a:noFill/></%1>").arg(t, emu(l.width));
    Rels none;
    QString s = QStringLiteral("<%1 w=\"%2\"%3>").arg(t, emu(l.width), l.roundCap ? QStringLiteral(" cap=\"rnd\"") : QString());
    s += l.fill.kind == Fill::Picture ? QStringLiteral("<a:solidFill>") + colour(Ink::of(Tx1)) + QStringLiteral("</a:solidFill>") : fill(l.fill, none);
    s += QStringLiteral("<a:prstDash val=\"%1\"/>").arg(l.dash.isEmpty() ? QStringLiteral("solid") : esc(l.dash));
    s += l.roundCap ? QStringLiteral("<a:round/>") : QStringLiteral("<a:miter lim=\"800000\"/>");
    static const char *ends[] = {"none", "arrow", "triangle", "stealth", "diamond", "oval"};
    if (l.head != Line::Plain)
        s += QStringLiteral("<a:headEnd type=\"%1\"/>").arg(QLatin1String(ends[l.head]));
    if (l.tail != Line::Plain)
        s += QStringLiteral("<a:tailEnd type=\"%1\"/>").arg(QLatin1String(ends[l.tail]));
    return s + QStringLiteral("</%1>").arg(t);
}

QString Writer::shadow(const Shadow &s) const
{
    if (!s.on)
        return {};
    const double a = std::fmod(std::fmod(s.angle, 360) + 360, 360);
    return QStringLiteral("<a:effectLst><a:outerShdw blurRad=\"%1\" dist=\"%2\" dir=\"%3\" algn=\"ctr\" rotWithShape=\"0\">").arg(emu(s.blur), emu(s.dist)).arg(qRound(a * 60000))
         + colour(s.ink) + QStringLiteral("</a:outerShdw></a:effectLst>");
}

QString Writer::place(const Element &e, const char *tag) const
{
    const QString t = QLatin1String(tag);
    const double a = std::fmod(std::fmod(e.angle, 360) + 360, 360);
    QString s = QStringLiteral("<") + t;
    if (a != 0) s += QStringLiteral(" rot=\"%1\"").arg(qRound(a * 60000));
    if (e.flipH) s += QStringLiteral(" flipH=\"1\"");
    if (e.flipV) s += QStringLiteral(" flipV=\"1\"");
    const QString at = QStringLiteral("x=\"%1\" y=\"%2\"/>").arg(emu(e.box.x()), emu(e.box.y())), size = QStringLiteral("cx=\"%1\" cy=\"%2\"/>").arg(emu(e.box.width()), emu(e.box.height()));
    s += QStringLiteral("><a:off ") + at + QStringLiteral("<a:ext ") + size;
    if (e.kind == Element::Group)
        s += QStringLiteral("<a:chOff ") + at + QStringLiteral("<a:chExt ") + size;
    return s + QStringLiteral("</") + t + u'>';
}

QString Writer::shape(const Element &e) const
{
    if (!e.geom.isEmpty()) {
        QString s = QStringLiteral("<a:prstGeom prst=\"%1\"><a:avLst>").arg(esc(e.geom));
        for (const auto &a : e.adj)
            s += QStringLiteral("<a:gd name=\"%1\" fmla=\"val %2\"/>").arg(esc(a.first)).arg(qint64(a.second));
        return s + QStringLiteral("</a:avLst></a:prstGeom>");
    }
    QString s = QStringLiteral("<a:custGeom><a:avLst/><a:gdLst/><a:ahLst/><a:cxnLst/><a:rect l=\"0\" t=\"0\" r=\"r\" b=\"b\"/><a:pathLst>");
    for (const Stroke &k : e.strokes) {
        const double kx = e.box.width() / qMax(1e-9, k.size.width()), ky = e.box.height() / qMax(1e-9, k.size.height());
        s += QStringLiteral("<a:path w=\"%1\" h=\"%2\"%3%4>").arg(emu(e.box.width()), emu(e.box.height()), k.filled ? QString() : QStringLiteral(" fill=\"none\""), k.stroked ? QString() : QStringLiteral(" stroke=\"0\""));
        const auto pt = [&](float x, float y) { return QStringLiteral("<a:pt x=\"") + emu(x * kx) + QStringLiteral("\" y=\"") + emu(y * ky) + QStringLiteral("\"/>"); };
        for (const Stroke::Step &t : k.steps)
            switch (t.what) {
            case Stroke::Move: s += QStringLiteral("<a:moveTo>") + pt(t.x, t.y) + QStringLiteral("</a:moveTo>"); break;
            case Stroke::To: s += QStringLiteral("<a:lnTo>") + pt(t.x, t.y) + QStringLiteral("</a:lnTo>"); break;
            case Stroke::Cubic: s += QStringLiteral("<a:cubicBezTo>") + pt(t.x1, t.y1) + pt(t.x2, t.y2) + pt(t.x, t.y) + QStringLiteral("</a:cubicBezTo>"); break;
            case Stroke::Close: s += QStringLiteral("<a:close/>"); break;
            }
        s += QStringLiteral("</a:path>");
    }
    return s + QStringLiteral("</a:pathLst></a:custGeom>");
}

QString Writer::link(const QString &url, Rels &rels)
{
    if (url.isEmpty())
        return {};
    if (!url.startsWith(QLatin1String("slide:")))
        return QStringLiteral("<a:hlinkClick r:id=\"%1\"/>").arg(rels.add(QStringLiteral("hyperlink"), url, true));
    const QString to = url.mid(6);
    static const QHash<QString, QString> jumps = {{"next", "nextslide"}, {"prev", "previousslide"}, {"first", "firstslide"}, {"last", "lastslide"}};
    if (jumps.contains(to))
        return QStringLiteral("<a:hlinkClick r:id=\"\" action=\"ppaction://hlinkshowjump?jump=%1\"/>").arg(jumps.value(to));
    const int n = slides.value(to.toULongLong(), 0);
    if (!n)
        return {};
    return QStringLiteral("<a:hlinkClick r:id=\"%1\" action=\"ppaction://hlinksldjump\"/>").arg(rels.add(QStringLiteral("slide"), QStringLiteral("slide%1.xml").arg(n)));
}

QString Writer::look(const Look &l, const char *tag, Rels &rels)
{
    const QString t = QLatin1String(tag);
    QString a, k;
    if (l.set & Look::Size) a += QStringLiteral(" sz=\"%1\"").arg(qBound(100, qRound(l.size * 100), 400000));
    if (l.set & Look::Bold) a += QStringLiteral(" b=\"%1\"").arg(int(l.bold));
    if (l.set & Look::Italic) a += QStringLiteral(" i=\"%1\"").arg(int(l.italic));
    if (l.set & Look::Under) a += l.under ? QStringLiteral(" u=\"sng\"") : QStringLiteral(" u=\"none\"");
    if (l.set & Look::Strike) a += l.strike ? QStringLiteral(" strike=\"sngStrike\"") : QStringLiteral(" strike=\"noStrike\"");
    if (l.set & Look::Caps) a += QStringLiteral(" cap=\"%1\"").arg(l.caps == 2 ? QStringLiteral("all") : l.caps == 1 ? QStringLiteral("small") : QStringLiteral("none"));
    if (l.set & Look::Spacing) a += QStringLiteral(" spc=\"%1\"").arg(qRound(l.spacing * 100));
    if (l.set & Look::Base) a += QStringLiteral(" baseline=\"%1\"").arg(part(l.base));
    if (l.set & Look::Colour && l.ink.kind != Ink::None) k += QStringLiteral("<a:solidFill>") + colour(l.ink) + QStringLiteral("</a:solidFill>");
    if (l.set & Look::Mark && l.mark.kind != Ink::None) k += QStringLiteral("<a:highlight>") + colour(l.mark) + QStringLiteral("</a:highlight>");
    if (l.set & Look::Font && !l.font.isEmpty()) k += QStringLiteral("<a:latin typeface=\"%1\"/>").arg(esc(l.font));
    k += link(l.link, rels);
    return QStringLiteral("<%1%2").arg(t, a) + (k.isEmpty() ? QStringLiteral("/>") : u'>' + k + QStringLiteral("</%1>").arg(t));
}

QString Writer::stance(const Stance &s, int level, const char *tag, const Look *lk, Rels &rels)
{
    const QString t = QLatin1String(tag);
    QString a, k;
    if (s.set & Stance::Left) a += QStringLiteral(" marL=\"%1\"").arg(emu(s.left));
    if (level) a += QStringLiteral(" lvl=\"%1\"").arg(level);
    if (s.set & Stance::Indent) a += QStringLiteral(" indent=\"%1\"").arg(emu(s.indent));
    static const char *sides[] = {"l", "ctr", "r", "just"};
    if (s.set & Stance::Align) a += QStringLiteral(" algn=\"%1\"").arg(QLatin1String(sides[s.align]));
    if (s.set & Stance::Rtl) a += QStringLiteral(" rtl=\"%1\"").arg(int(s.rtl));
    const auto gap = [&](const char *n, float v) {
        k += QStringLiteral("<a:%1>").arg(QLatin1String(n)) + (v < 0 ? QStringLiteral("<a:spcPts val=\"%1\"/>").arg(qRound(-v * 100)) : QStringLiteral("<a:spcPct val=\"%1\"/>").arg(part(v))) + QStringLiteral("</a:%1>").arg(QLatin1String(n));
    };
    if (s.set & Stance::Spacing) gap("lnSpc", s.spacing);
    if (s.set & Stance::Before) gap("spcBef", s.before);
    if (s.set & Stance::After) gap("spcAft", s.after);
    if (s.set & Stance::BulletInk) k += s.signInk.kind == Ink::None ? QStringLiteral("<a:buClrTx/>") : QStringLiteral("<a:buClr>") + colour(s.signInk) + QStringLiteral("</a:buClr>");
    if (s.set & Stance::BulletSize) k += s.signSize < 0 ? QStringLiteral("<a:buSzPts val=\"%1\"/>").arg(qRound(-s.signSize * 100)) : QStringLiteral("<a:buSzPct val=\"%1\"/>").arg(part(qBound(.25f, s.signSize, 4.f)));
    if (s.set & Stance::BulletFont && !s.signFont.isEmpty()) k += QStringLiteral("<a:buFont typeface=\"%1\"/>").arg(esc(s.signFont));
    if (s.set & Stance::Bullet) {
        if (s.marks == Stance::NoMark) k += QStringLiteral("<a:buNone/>");
        else if (s.marks == Stance::Sign) k += QStringLiteral("<a:buChar char=\"%1\"/>").arg(esc(s.sign.isEmpty() ? QStringLiteral("•") : s.sign));
        else k += QStringLiteral("<a:buAutoNum type=\"%1\"%2/>").arg(esc(s.numbering), s.from > 1 ? QStringLiteral(" startAt=\"%1\"").arg(s.from) : QString());
    }
    if (s.set & Stance::Tabs && !s.tabs.isEmpty()) {
        k += QStringLiteral("<a:tabLst>");
        for (float v : s.tabs)
            k += QStringLiteral("<a:tab pos=\"%1\" algn=\"l\"/>").arg(emu(v));
        k += QStringLiteral("</a:tabLst>");
    }
    if (lk && (lk->set || !lk->link.isEmpty()))
        k += look(*lk, "a:defRPr", rels);
    if (a.isEmpty() && k.isEmpty())
        return {};
    return QStringLiteral("<%1%2").arg(t, a) + (k.isEmpty() ? QStringLiteral("/>") : u'>' + k + QStringLiteral("</%1>").arg(t));
}

QString Writer::levels(const Levels &l, const char *tag, Rels &rels)
{
    QString s;
    for (int i = 0; i < l.size() && i < LEVELS; ++i)
        s += stance(l[i].p, 0, QByteArray("a:lvl" + QByteArray::number(i + 1) + "pPr").constData(), &l[i].r, rels);
    const QString t = QLatin1String(tag);
    return s.isEmpty() ? QStringLiteral("<%1/>").arg(t) : QStringLiteral("<%1>").arg(t) + s + QStringLiteral("</%1>").arg(t);
}

QString Writer::body(const Words &w, const Element *e, const char *tag, Rels &rels, const Levels *bake)
{
    QString s = QStringLiteral("<%1><a:bodyPr").arg(QLatin1String(tag));
    const bool cell = !e;
    if (!cell) {
        const bool all = !e->isHolder();        // nothing to have it from: say it
        if (w.set & Words::Turn && !(all && w.turn.isEmpty())) s += QStringLiteral(" vert=\"%1\"").arg(w.turn.isEmpty() ? QStringLiteral("horz") : esc(w.turn));
        if (w.set & Words::Wrap || all) s += w.wrap ? QStringLiteral(" wrap=\"square\"") : QStringLiteral(" wrap=\"none\"");
        if (w.set & Words::Inset) s += QStringLiteral(" lIns=\"%1\" tIns=\"%2\" rIns=\"%3\" bIns=\"%4\"").arg(emu(w.l), emu(w.t), emu(w.r), emu(w.b));
        if (w.set & Words::Columns) s += QStringLiteral(" numCol=\"%1\" spcCol=\"%2\"").arg(w.columns).arg(emu(w.gutter));
        if (w.set & Words::Anchor || all) s += QStringLiteral(" anchor=\"%1\"").arg(QLatin1String(w.anchor == 2 ? "b" : w.anchor == 1 ? "ctr" : "t"));
        s += u'>';
        const Words f = at ? at->frame(*e) : w;
        if (f.fit == Words::Shrink) {
            // The size it comes to is part of the file, for those who do not work it out.
            const double k = at && at->slide && !w.empty() ? lay(*at, *e)->scale : 1;
            if (k < .995)
                s += QStringLiteral("<a:normAutofit fontScale=\"%1\" lnSpcReduction=\"%2\"/>").arg(part(k)).arg(k < .9 ? 10000 : 0);
            else if (w.set & Words::FitS)
                s += QStringLiteral("<a:normAutofit/>");
        } else if (w.set & Words::FitS) {
            s += w.fit == Words::Grow ? QStringLiteral("<a:spAutoFit/>") : QStringLiteral("<a:noAutofit/>");
        }
        s += QStringLiteral("</a:bodyPr>");
        s += levels(w.levels, "a:lstStyle", rels);
    } else {
        s += QStringLiteral("/><a:lstStyle/>");
    }
    QVector<Para> paras = w.paras;
    if (paras.isEmpty())
        paras << Para();
    for (const Para &p : std::as_const(paras)) {
        s += QStringLiteral("<a:p>");
        Level under;
        if (bake)
            under = bake->value(qBound(0, p.level, LEVELS - 1));
        Stance st = under.p;
        st.over(p.stance);
        s += stance(st, p.level, "a:pPr", nullptr, rels);
        for (const Run &r : p.runs) {
            Look l = under.r;
            l.over(r.look);
            const QString pr = look(l, "a:rPr", rels);
            if (!r.field.isEmpty()) {
                s += QStringLiteral("<a:fld id=\"{B6F15528-21DE-4FAA-801E-%1}\" type=\"%2\">").arg(QString::number(++fields, 16).rightJustified(12, u'0').toUpper(), esc(r.field)) + pr + QStringLiteral("<a:t>") + esc(r.text)
                   + QStringLiteral("</a:t></a:fld>");
                continue;
            }
            const QStringList lines = r.text.split(QChar(0x2028));
            for (int i = 0; i < lines.size(); ++i) {
                if (i)
                    s += QStringLiteral("<a:br>") + pr + QStringLiteral("</a:br>");
                if (!lines[i].isEmpty())
                    s += QStringLiteral("<a:r>") + pr + QStringLiteral("<a:t>") + esc(lines[i]) + QStringLiteral("</a:t></a:r>");
            }
        }
        Look end = under.r;
        end.over(p.end);
        if (end.set)
            s += look(end, "a:endParaRPr", rels);
        s += QStringLiteral("</a:p>");
    }
    return s + QStringLiteral("</%1>").arg(QLatin1String(tag));
}

QString Writer::table(const Element &e, Rels &rels)
{
    const Table &t = *e.table;
    QString s = QStringLiteral("<a:tbl><a:tblPr%1%2><a:tableStyleId>{2D5ABB26-0587-4C30-8999-92F81FD0307C}</a:tableStyleId></a:tblPr><a:tblGrid>")
                    .arg(t.head ? QStringLiteral(" firstRow=\"1\"") : QString(), t.bands ? QStringLiteral(" bandRow=\"1\"") : QString());
    for (float w : t.cols)
        s += QStringLiteral("<a:gridCol w=\"%1\"/>").arg(emu(w));
    s += QStringLiteral("</a:tblGrid>");
    const int R = t.rows.size(), C = t.cols.size();
    QVector<int> under(R * C, -1);              // the cell that covers it
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c)
            if (!t.at(r, c).covered)
                for (int i = r; i < qMin(R, r + t.at(r, c).down); ++i)
                    for (int j = c; j < qMin(C, c + t.at(r, c).across); ++j)
                        under[i * C + j] = r * C + c;
    static const char *sides[] = {"a:lnL", "a:lnT", "a:lnR", "a:lnB"};
    for (int r = 0; r < R; ++r) {
        s += QStringLiteral("<a:tr h=\"%1\">").arg(emu(t.rows[r]));
        for (int c = 0; c < C; ++c) {
            const Cell &k = t.at(r, c);
            const int by = under[r * C + c];
            s += QStringLiteral("<a:tc");
            if (k.across > 1 && !k.covered) s += QStringLiteral(" gridSpan=\"%1\"").arg(k.across);
            if (k.down > 1 && !k.covered) s += QStringLiteral(" rowSpan=\"%1\"").arg(k.down);
            if (k.covered && by >= 0) {
                if (by % C != c) s += QStringLiteral(" hMerge=\"1\"");
                if (by / C != r) s += QStringLiteral(" vMerge=\"1\"");
            }
            s += u'>' + body(k.words, nullptr, "a:txBody", rels, &k.words.levels);
            s += QStringLiteral("<a:tcPr marL=\"%1\" marR=\"%2\" marT=\"%3\" marB=\"%4\"%5 anchor=\"%6\">").arg(emu(k.words.l), emu(k.words.r), emu(k.words.t), emu(k.words.b),
                     k.words.turn.isEmpty() ? QString() : QStringLiteral(" vert=\"%1\"").arg(esc(k.words.turn)), QLatin1String(k.words.anchor == 2 ? "b" : k.words.anchor == 1 ? "ctr" : "t"));
            for (int i : {0, 2, 1, 3})
                s += line(k.side[i], sides[i]);
            s += fill(k.fill, rels) + QStringLiteral("</a:tcPr></a:tc>");
        }
        s += QStringLiteral("</a:tr>");
    }
    return s + QStringLiteral("</a:tbl>");
}

/** The numbers of a chart as a small workbook of one sheet. */
QByteArray workbook(const Chart &c)
{
    QString s = QStringLiteral("<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>");
    const auto name = [](int col) { QString n; for (int v = col + 1; v > 0; v = (v - 1) / 26) n.prepend(QChar(u'A' + (v - 1) % 26)); return n; };
    const auto text = [&](int r, int col, const QString &t) { return QStringLiteral("<c r=\"%1%2\" t=\"inlineStr\"><is><t xml:space=\"preserve\">").arg(name(col)).arg(r) + esc(t) + QStringLiteral("</t></is></c>"); };
    int n = c.cats.size();
    for (const auto &k : c.series)
        n = qMax(n, int(k.values.size()));
    s += QStringLiteral("<row r=\"1\">");
    for (int k = 0; k < c.series.size(); ++k)
        s += text(1, k + 1, c.series[k].name);
    s += QStringLiteral("</row>");
    for (int i = 0; i < n; ++i) {
        s += QStringLiteral("<row r=\"%1\">").arg(i + 2);
        if (c.kind == Chart::Scatter)
            s += QStringLiteral("<c r=\"A%1\"><v>%2</v></c>").arg(i + 2).arg(c.series.value(0).xs.value(i, i + 1), 0, 'g', 15);
        else
            s += text(i + 2, 0, c.cats.value(i));
        for (int k = 0; k < c.series.size(); ++k)
            if (const double v = c.series[k].values.value(i, NAN); std::isfinite(v))
                s += QStringLiteral("<c r=\"%1%2\"><v>%3</v></c>").arg(name(k + 1)).arg(i + 2).arg(v, 0, 'g', 15);
        s += QStringLiteral("</row>");
    }
    s += QStringLiteral("</sheetData></worksheet>");
    Rels top, book;
    top.add(QStringLiteral("officeDocument"), QStringLiteral("xl/workbook.xml"));
    book.add(QStringLiteral("worksheet"), QStringLiteral("worksheets/sheet1.xml"));
    return Zip::pack({
        {QStringLiteral("[Content_Types].xml"), (HEAD + QStringLiteral("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
            "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/></Types>")).toUtf8()},
        {QStringLiteral("_rels/.rels"), top.bytes()},
        {QStringLiteral("xl/workbook.xml"), (HEAD + QStringLiteral("<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
            "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>")).toUtf8()},
        {QStringLiteral("xl/_rels/workbook.xml.rels"), book.bytes()},
        {QStringLiteral("xl/worksheets/sheet1.xml"), (HEAD + s).toUtf8()}});
}

QString Writer::chart(const Chart &c)
{
    const int n = ++charts;
    const float was = pale;
    pale = 1;
    const QString cols = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    const auto column = [](int col) { QString t; for (int v = col + 1; v > 0; v = (v - 1) / 26) t.prepend(QChar(u'A' + (v - 1) % 26)); return t; };
    int N = c.cats.size();
    for (const auto &k : c.series)
        N = qMax(N, int(k.values.size()));
    const QString code = c.format.isEmpty() ? QStringLiteral("General") : esc(c.format);
    const auto numbers = [&](const QVector<double> &v, const QString &where, const QString &fmt) {
        QString s = QStringLiteral("<c:numRef><c:f>%1</c:f><c:numCache><c:formatCode>%2</c:formatCode><c:ptCount val=\"%3\"/>").arg(where, fmt).arg(v.size());
        for (int i = 0; i < v.size(); ++i)
            if (std::isfinite(v[i]))
                s += QStringLiteral("<c:pt idx=\"%1\"><c:v>%2</c:v></c:pt>").arg(i).arg(v[i], 0, 'g', 15);
        return s + QStringLiteral("</c:numCache></c:numRef>");
    };
    const bool round = c.kind == Chart::Pie || c.kind == Chart::Ring, dots = c.kind == Chart::Scatter, lines = c.kind == Chart::Lines || dots;
    static const char *tags[] = {"barChart", "barChart", "lineChart", "areaChart", "pieChart", "doughnutChart", "scatterChart"};
    const QString tag = QLatin1String(tags[c.kind]);
    QString s = QStringLiteral("<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
                               "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><c:roundedCorners val=\"0\"/><c:chart>");
    const QString letters = QStringLiteral("<a:bodyPr/><a:lstStyle/><a:p><a:pPr><a:defRPr sz=\"%1\"%2><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill></a:defRPr></a:pPr>");
    if (!c.title.isEmpty())
        s += QStringLiteral("<c:title><c:tx><c:rich>") + letters.arg(1500).arg(QStringLiteral(" b=\"1\"")) + QStringLiteral("<a:r><a:rPr sz=\"1500\" b=\"1\"/><a:t>") + esc(c.title) + QStringLiteral("</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title>");
    s += QStringLiteral("<c:autoTitleDeleted val=\"%1\"/><c:plotArea><c:layout/><c:%2>").arg(int(c.title.isEmpty())).arg(tag);
    if (c.kind == Chart::Columns || c.kind == Chart::Bars)
        s += QStringLiteral("<c:barDir val=\"%1\"/>").arg(c.kind == Chart::Bars ? QStringLiteral("bar") : QStringLiteral("col"));
    if (!round && !dots)
        s += QStringLiteral("<c:grouping val=\"%1\"/>").arg(c.stack == Chart::Stacked ? QStringLiteral("stacked") : c.stack == Chart::Percent ? QStringLiteral("percentStacked")
                 : c.kind == Chart::Columns || c.kind == Chart::Bars ? QStringLiteral("clustered") : QStringLiteral("standard"));
    if (dots)
        s += QStringLiteral("<c:scatterStyle val=\"lineMarker\"/>");
    s += QStringLiteral("<c:varyColors val=\"%1\"/>").arg(int(round));
    const QString labels = QStringLiteral("<c:dLbls>%1<c:showLegendKey val=\"0\"/><c:showVal val=\"%2\"/><c:showCatName val=\"0\"/><c:showSerName val=\"0\"/><c:showPercent val=\"%3\"/><c:showBubbleSize val=\"0\"/></c:dLbls>")
                               .arg(QString()).arg(int(c.labels && !round)).arg(int(c.labels && round));
    const auto theirs = [&](int i) {
        const float turn = i / 6;
        return Ink::of(Slot(Accent1 + i % 6), turn ? qMax(.4f, 1 - .3f * turn) : 1, turn ? qMin(.5f, .3f * turn) : 0);
    };
    for (int i = 0; i < c.series.size(); ++i) {
        const Chart::Series &k = c.series[i];
        const Ink ink = k.ink.kind == Ink::None ? theirs(i) : k.ink;
        const QString solid = QStringLiteral("<a:solidFill>") + colour(ink) + QStringLiteral("</a:solidFill>");
        s += QStringLiteral("<c:ser><c:idx val=\"%1\"/><c:order val=\"%1\"/><c:tx><c:strRef><c:f>Sheet1!$%2$1</c:f><c:strCache><c:ptCount val=\"1\"/><c:pt idx=\"0\"><c:v>").arg(i).arg(column(i + 1)) + esc(k.name)
           + QStringLiteral("</c:v></c:pt></c:strCache></c:strRef></c:tx>");
        if (dots)
            s += QStringLiteral("<c:spPr><a:ln w=\"19050\"><a:noFill/></a:ln></c:spPr>");
        else if (lines)
            s += QStringLiteral("<c:spPr><a:ln w=\"28575\" cap=\"rnd\">") + solid + QStringLiteral("<a:round/></a:ln></c:spPr>");
        else if (!round)
            s += QStringLiteral("<c:spPr>") + solid + QStringLiteral("</c:spPr>");
        if (c.kind == Chart::Columns || c.kind == Chart::Bars)
            s += QStringLiteral("<c:invertIfNegative val=\"0\"/>");
        if (lines)
            s += c.dots || dots ? QStringLiteral("<c:marker><c:symbol val=\"circle\"/><c:size val=\"6\"/><c:spPr>") + solid + QStringLiteral("<a:ln><a:noFill/></a:ln></c:spPr></c:marker>") : QStringLiteral("<c:marker><c:symbol val=\"none\"/></c:marker>");
        if (c.labels)
            s += labels;
        const QString last = QString::number(N + 1);
        if (dots) {
            QVector<double> xs = k.xs;
            for (int j = xs.size(); j < k.values.size(); ++j)
                xs << j + 1;
            s += QStringLiteral("<c:xVal>") + numbers(xs, QStringLiteral("Sheet1!$A$2:$A$") + last, QStringLiteral("General")) + QStringLiteral("</c:xVal>");
        } else {
            s += QStringLiteral("<c:cat><c:strRef><c:f>Sheet1!$A$2:$A$%1</c:f><c:strCache><c:ptCount val=\"%2\"/>").arg(last).arg(N);
            for (int j = 0; j < c.cats.size(); ++j)
                s += QStringLiteral("<c:pt idx=\"%1\"><c:v>").arg(j) + esc(c.cats[j]) + QStringLiteral("</c:v></c:pt>");
            s += QStringLiteral("</c:strCache></c:strRef></c:cat>");
        }
        const QString col = column(i + 1), where = QStringLiteral("Sheet1!$%1$2:$%1$%2").arg(col, last);
        s += (dots ? QStringLiteral("<c:yVal>") : QStringLiteral("<c:val>")) + numbers(k.values, where, code) + (dots ? QStringLiteral("</c:yVal>") : QStringLiteral("</c:val>"));
        if (lines)
            s += QStringLiteral("<c:smooth val=\"%1\"/>").arg(int(c.smooth && !dots));
        s += QStringLiteral("</c:ser>");
    }
    if (c.kind == Chart::Columns || c.kind == Chart::Bars)
        s += QStringLiteral("<c:gapWidth val=\"%1\"/>").arg(qRound(c.gap * 100)) + (c.stack != Chart::Beside ? QStringLiteral("<c:overlap val=\"100\"/>") : QString());
    if (c.kind == Chart::Lines)
        s += QStringLiteral("<c:marker val=\"1\"/>");
    if (round)
        s += QStringLiteral("<c:firstSliceAng val=\"0\"/>");
    if (c.kind == Chart::Ring)
        s += QStringLiteral("<c:holeSize val=\"%1\"/>").arg(qRound(c.hole * 100));
    if (!round)
        s += QStringLiteral("<c:axId val=\"111111111\"/><c:axId val=\"222222222\"/>");
    s += QStringLiteral("</c:%1>").arg(tag);
    if (!round) {
        const bool lying = c.kind == Chart::Bars;
        const QString quiet = QStringLiteral("<c:spPr><a:ln w=\"9525\"><a:solidFill><a:schemeClr val=\"tx1\"><a:alpha val=\"62000\"/></a:schemeClr></a:solidFill></a:ln></c:spPr>");
        const QString grid = QStringLiteral("<c:majorGridlines><c:spPr><a:ln w=\"6350\"><a:solidFill><a:schemeClr val=\"tx1\"><a:alpha val=\"14000\"/></a:schemeClr></a:solidFill></a:ln></c:spPr></c:majorGridlines>");
        s += QStringLiteral("<c:%1><c:axId val=\"111111111\"/><c:scaling><c:orientation val=\"%2\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"%3\"/><c:numFmt formatCode=\"General\" sourceLinked=\"0\"/>"
                            "<c:majorTickMark val=\"none\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"low\"/>").arg(dots ? QStringLiteral("valAx") : QStringLiteral("catAx"), lying && !c.upward ? QStringLiteral("maxMin") : QStringLiteral("minMax"), lying ? QStringLiteral("l") : QStringLiteral("b"))
           + quiet + QStringLiteral("<c:crossAx val=\"222222222\"/><c:crosses val=\"autoZero\"/>") + (dots ? QStringLiteral("</c:valAx>") : QStringLiteral("<c:auto val=\"1\"/><c:lblAlgn val=\"ctr\"/><c:lblOffset val=\"100\"/><c:noMultiLvlLbl val=\"0\"/></c:catAx>"));
        s += QStringLiteral("<c:valAx><c:axId val=\"222222222\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"%1\"/><c:axPos val=\"%2\"/>").arg(int(!c.axis)).arg(lying ? QStringLiteral("b") : QStringLiteral("l")) + (c.grid ? grid : QString())
           + QStringLiteral("<c:numFmt formatCode=\"%1\" sourceLinked=\"0\"/><c:majorTickMark val=\"none\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"nextTo\"/><c:spPr><a:ln><a:noFill/></a:ln></c:spPr><c:crossAx val=\"111111111\"/><c:crosses val=\"%2\"/><c:crossBetween val=\"%3\"/></c:valAx>")
                 .arg(c.stack == Chart::Percent ? QStringLiteral("0%") : code, lying && !c.upward ? QStringLiteral("max") : QStringLiteral("autoZero"), dots || c.kind == Chart::Area ? QStringLiteral("midCat") : QStringLiteral("between"));
    }
    s += QStringLiteral("</c:plotArea>");
    if (c.legend)
        s += QStringLiteral("<c:legend><c:legendPos val=\"%1\"/><c:overlay val=\"0\"/></c:legend>").arg(round ? QStringLiteral("r") : QStringLiteral("b"));
    s += QStringLiteral("<c:plotVisOnly val=\"1\"/><c:dispBlanksAs val=\"gap\"/></c:chart><c:spPr><a:noFill/><a:ln><a:noFill/></a:ln></c:spPr><c:txPr>") + letters.arg(1200).arg(QString())
       + QStringLiteral("<a:endParaRPr lang=\"en-US\"/></a:p></c:txPr><c:externalData r:id=\"rId1\"><c:autoUpdate val=\"0\"/></c:externalData></c:chartSpace>");
    Rels rels;
    rels.add(QStringLiteral("package"), QStringLiteral("../embeddings/sheet%1.xlsx").arg(n));
    if (!endings.contains(QStringLiteral("xlsx")))
        endings << QStringLiteral("xlsx");
    parts.append({QStringLiteral("ppt/embeddings/sheet%1.xlsx").arg(n), workbook(c)});
    put(QStringLiteral("ppt/charts/chart%1.xml").arg(n), s, "application/vnd.openxmlformats-officedocument.drawingml.chart+xml");
    put(QStringLiteral("ppt/charts/_rels/chart%1.xml.rels").arg(n), rels.bytes());
    pale = was;
    return QStringLiteral("../charts/chart%1.xml").arg(n);
}

QString Writer::element(const Element &e, Rels &rels)
{
    const float was = pale;
    pale *= qBound(0.f, e.opacity, 1.f);
    const auto about = [&] {
        return QStringLiteral("<p:cNvPr id=\"%1\" name=\"%2\"%3%4").arg(e.id).arg(esc(e.name), e.alt.isEmpty() ? QString() : QStringLiteral(" descr=\"%1\"").arg(esc(e.alt)), e.hidden ? QStringLiteral(" hidden=\"1\"") : QString())
             + (e.link.isEmpty() ? QStringLiteral("/>") : u'>' + link(e.link, rels) + QStringLiteral("</p:cNvPr>"));
    };
    const auto locks = [&](const char *tag, const char *also = "") {
        const QString a = QLatin1String(also) + (e.locked ? QStringLiteral(" noMove=\"1\" noResize=\"1\"") : QString()) + (e.isHolder() ? QStringLiteral(" noGrp=\"1\"") : QString());
        return a.isEmpty() ? QString() : QStringLiteral("<a:%1%2/>").arg(QLatin1String(tag), a);
    };
    QString holder = QStringLiteral("<p:nvPr/>");
    if (e.isHolder())
        holder = QStringLiteral("<p:nvPr><p:ph%1%2/></p:nvPr>").arg(e.role == QLatin1String("obj") ? QString() : QStringLiteral(" type=\"%1\"").arg(esc(e.role)), e.index ? QStringLiteral(" idx=\"%1\"").arg(e.index) : QString());
    QString s;
    switch (e.kind) {
    case Element::Shape: {
        const bool joint = e.isLine() && e.words.empty();
        const QString tag = joint ? QStringLiteral("p:cxnSp") : QStringLiteral("p:sp");
        s = QStringLiteral("<%1><p:nv%2Pr>").arg(tag, joint ? QStringLiteral("CxnSp") : QStringLiteral("Sp")) + about();
        if (joint)
            s += QStringLiteral("<p:cNvCxnSpPr>") + locks("cxnSpLocks") + QStringLiteral("</p:cNvCxnSpPr>");
        else
            s += QStringLiteral("<p:cNvSpPr%1>").arg(e.isText ? QStringLiteral(" txBox=\"1\"") : QString()) + locks("spLocks") + QStringLiteral("</p:cNvSpPr>");
        s += holder + QStringLiteral("</p:nv%1Pr><p:spPr>").arg(joint ? QStringLiteral("CxnSp") : QStringLiteral("Sp"));
        if (e.placed || !e.isHolder()) {
            s += place(e);
            s += shape(e);
        }
        if (e.filled || !e.isHolder())
            s += fill(e.fill, rels);
        if (e.lined || !e.isHolder())
            s += line(e.line);
        s += shadow(e.shadow) + QStringLiteral("</p:spPr>");
        if (!joint) {
            Element k = e;
            if (pale < 1 && at) {               // letters that have their colour from elsewhere are pale too
                const Levels l = at->levels(e);
                for (Para &p : k.words.paras)
                    for (Run &r : p.runs)
                        if (!(r.look.set & Look::Colour)) {
                            r.look.set |= Look::Colour;
                            r.look.ink = e.words.levels.size() == LEVELS && e.words.levels[p.level].r.set & Look::Colour ? e.words.levels[p.level].r.ink : l.value(p.level).r.ink;
                        }
            }
            s += body(k.words, &k, "p:txBody", rels);
        }
        s += QStringLiteral("</%1>").arg(tag);
        break;
    }
    case Element::Picture: {
        Fill f;
        f.kind = Fill::Picture;
        f.media = e.media;
        f.crop = e.crop;
        if (!e.media)
            break;
        QString b = fill(f, rels);
        b = QStringLiteral("<p:blipFill>") + b.mid(b.indexOf(u'>') + 1);
        b.replace(QLatin1String("</a:blipFill>"), QLatin1String("</p:blipFill>"));
        s = QStringLiteral("<p:pic><p:nvPicPr>") + about() + QStringLiteral("<p:cNvPicPr>") + locks("picLocks", " noChangeAspect=\"1\"") + QStringLiteral("</p:cNvPicPr>") + holder + QStringLiteral("</p:nvPicPr>") + b + QStringLiteral("<p:spPr>")
          + place(e) + shape(e) + (e.filled && e.fill.kind != Fill::None ? fill(e.fill, rels) : QString()) + (e.lined && e.line.fill.kind != Fill::None ? line(e.line) : QString()) + shadow(e.shadow) + QStringLiteral("</p:spPr></p:pic>");
        break;
    }
    case Element::Grid:
    case Element::Graph: {
        const bool grid = e.kind == Element::Grid;
        if (grid ? !e.table : !e.chart)
            break;
        s = QStringLiteral("<p:graphicFrame><p:nvGraphicFramePr>") + about() + QStringLiteral("<p:cNvGraphicFramePr>") + locks("graphicFrameLocks") + QStringLiteral("</p:cNvGraphicFramePr>") + holder + QStringLiteral("</p:nvGraphicFramePr>") + place(e, "p:xfrm")
          + QStringLiteral("<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/%1\">").arg(grid ? QStringLiteral("table") : QStringLiteral("chart"));
        if (grid)
            s += table(e, rels);
        else
            s += QStringLiteral("<c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" r:id=\"%1\"/>").arg(rels.add(QStringLiteral("chart"), chart(*e.chart)));
        s += QStringLiteral("</a:graphicData></a:graphic></p:graphicFrame>");
        break;
    }
    case Element::Group:
        s = QStringLiteral("<p:grpSp><p:nvGrpSpPr>") + about() + QStringLiteral("<p:cNvGrpSpPr>") + locks("grpSpLocks") + QStringLiteral("</p:cNvGrpSpPr><p:nvPr/></p:nvGrpSpPr><p:grpSpPr>") + place(e) + QStringLiteral("</p:grpSpPr>");
        for (const Element &k : e.parts)
            s += element(k, rels);
        s += QStringLiteral("</p:grpSp>");
        break;
    }
    pale = was;
    return s;
}

QString Writer::tree(const QVector<Element> &all, Rels &rels)
{
    // Numbers of their own, for things that were made without: themes are.
    QVector<Element> own = all;
    int most = 1;
    eachElement(all, [&most](const Element &e) { most = qMax(most, e.id); });
    eachElement(own, [&most](Element &e) { if (e.id < 2) e.id = ++most; if (e.name.isEmpty()) e.name = QStringLiteral("Object %1").arg(e.id); });
    QString s = QStringLiteral("<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>");
    for (const Element &e : std::as_const(own))
        s += element(e, rels);
    return s + QStringLiteral("</p:spTree>");
}

QString Writer::ground(bool has, const Fill &f, Rels &rels)
{
    return !has || f.kind == Fill::None ? QString() : QStringLiteral("<p:bg><p:bgPr>") + fill(f, rels) + QStringLiteral("<a:effectLst/></p:bgPr></p:bg>");
}

QString Writer::transition(const Transition &t) const
{
    if (t.kind == Transition::Cut && t.after < 0 && t.click)
        return {};
    const QString a = QStringLiteral(" spd=\"%1\"%2%3").arg(t.ms > 700 ? QStringLiteral("slow") : t.ms > 400 ? QStringLiteral("med") : QStringLiteral("fast"), t.click ? QString() : QStringLiteral(" advClick=\"0\""),
                                                             t.after >= 0 ? QStringLiteral(" advTm=\"%1\"").arg(t.after) : QString());
    static const char *from[] = {"l", "u", "r", "d"};
    const QString what = t.kind == Transition::Push ? QStringLiteral("<p:push dir=\"%1\"/>").arg(QLatin1String(from[t.from & 3])) : t.kind == Transition::Cut ? QStringLiteral("<p:cut/>") : QStringLiteral("<p:fade/>");
    const QString plain = QStringLiteral("<p:transition%1>%2</p:transition>").arg(a, what);
    const QString fine = QStringLiteral("<p:transition%1 p14:dur=\"%2\">").arg(a).arg(t.ms) + (t.kind == Transition::Morph ? QStringLiteral("<p159:morph option=\"byObject\"/>") : what) + QStringLiteral("</p:transition>");
    return QStringLiteral("<mc:AlternateContent xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\"><mc:Choice xmlns:p14=\"http://schemas.microsoft.com/office/powerpoint/2010/main\"%1>").arg(t.kind == Transition::Morph
               ? QStringLiteral(" xmlns:p159=\"http://schemas.microsoft.com/office/powerpoint/2015/09/main\" Requires=\"p159\"") : QStringLiteral(" Requires=\"p14\""))
         + fine + QStringLiteral("</mc:Choice><mc:Fallback>") + plain + QStringLiteral("</mc:Fallback></mc:AlternateContent>");
}

QByteArray Writer::theme(const Master &m) const
{
    const bool d = m.dark();
    const Slot order[] = {d ? Bg1 : Tx1, d ? Tx1 : Bg1, d ? Bg2 : Tx2, d ? Tx2 : Bg2, Accent1, Accent2, Accent3, Accent4, Accent5, Accent6, Hlink, Visited};
    static const char *names[] = {"dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
    QString s = HEAD + QStringLiteral("<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"%1\"><a:themeElements><a:clrScheme name=\"%1\">").arg(esc(m.name));
    for (int i = 0; i < 12; ++i)
        s += QStringLiteral("<a:%1><a:srgbClr val=\"%2\"/></a:%1>").arg(QLatin1String(names[i]), QString::number(m.colours[size_t(order[i])] & 0xffffff, 16).rightJustified(6, u'0').toUpper());
    s += QStringLiteral("</a:clrScheme><a:fontScheme name=\"%1\"><a:majorFont><a:latin typeface=\"%2\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:majorFont><a:minorFont><a:latin typeface=\"%3\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:minorFont></a:fontScheme>")
             .arg(esc(m.name), esc(m.headFont), esc(m.bodyFont));
    const QString solid = QStringLiteral("<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>");
    s += QStringLiteral("<a:fmtScheme name=\"Plain\"><a:fillStyleLst>") + solid + solid + solid + QStringLiteral("</a:fillStyleLst><a:lnStyleLst>");
    for (int w : {6350, 12700, 19050})
        s += QStringLiteral("<a:ln w=\"%1\">").arg(w) + solid + QStringLiteral("</a:ln>");
    s += QStringLiteral("</a:lnStyleLst><a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst><a:bgFillStyleLst>") + solid + solid + solid
       + QStringLiteral("</a:bgFillStyleLst></a:fmtScheme></a:themeElements></a:theme>");
    return s.toUtf8();
}

QByteArray Writer::write(const QString &kind, QString *why)
{
    if (in.masters.isEmpty()) {
        *why = QStringLiteral("There is no theme to write");
        return {};
    }
    constexpr const char *MASTER = "application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml", *LAYOUT = "application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml",
                         *SLIDE = "application/vnd.openxmlformats-officedocument.presentationml.slide+xml", *THEME = "application/vnd.openxmlformats-officedocument.theme+xml";
    for (int i = 0; i < in.slides.size(); ++i)
        slides.insert(in.slides.at(i)->uid, i + 1);
    Rels main;
    QString masters, list;
    quint32 id = 2147483648u;
    QVector<int> firstLayout;
    int layouts = 0;
    for (int m = 0; m < in.masters.size(); ++m) {
        const Master &k = *in.masters.at(m);
        firstLayout << layouts;
        masters += QStringLiteral("<p:sldMasterId id=\"%1\" r:id=\"%2\"/>").arg(id++).arg(main.add(QStringLiteral("slideMaster"), QStringLiteral("slideMasters/slideMaster%1.xml").arg(m + 1)));
        Rels rels;
        QString ids;
        const Scene scene(in, m, 0);
        at = &scene;
        for (int l = 0; l < k.layouts.size(); ++l) {
            const Layout &lay = k.layouts[l];
            const int n = ++layouts;
            ids += QStringLiteral("<p:sldLayoutId id=\"%1\" r:id=\"%2\"/>").arg(id++).arg(rels.add(QStringLiteral("slideLayout"), QStringLiteral("../slideLayouts/slideLayout%1.xml").arg(n)));
            Rels lr;
            lr.add(QStringLiteral("slideMaster"), QStringLiteral("../slideMasters/slideMaster%1.xml").arg(m + 1));
            const Scene own(in, m, l);
            at = &own;
            const QString xml = QStringLiteral("<p:sldLayout%1%2%3 preserve=\"1\"%4><p:cSld name=\"%5\">").arg(NS, lay.type.isEmpty() ? QString() : QStringLiteral(" type=\"%1\"").arg(esc(lay.type)), lay.master ? QString() : QStringLiteral(" showMasterSp=\"0\""),
                                    lay.type.isEmpty() ? QStringLiteral(" userDrawn=\"1\"") : QString(), esc(lay.name))
                              + ground(lay.grounded, lay.ground, lr) + tree(lay.elements, lr) + QStringLiteral("</p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>");
            at = &scene;
            put(QStringLiteral("ppt/slideLayouts/slideLayout%1.xml").arg(n), xml, LAYOUT);
            put(QStringLiteral("ppt/slideLayouts/_rels/slideLayout%1.xml.rels").arg(n), lr.bytes());
        }
        const bool d = k.dark();
        QString xml = QStringLiteral("<p:sldMaster%1><p:cSld>").arg(NS) + ground(true, k.ground.kind == Fill::None ? Fill::of(Ink::of(Bg1)) : k.ground, rels) + tree(k.elements, rels)
                    + QStringLiteral("</p:cSld><p:clrMap bg1=\"%1\" tx1=\"%2\" bg2=\"%3\" tx2=\"%4\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>")
                          .arg(QLatin1String(d ? "dk1" : "lt1"), QLatin1String(d ? "lt1" : "dk1"), QLatin1String(d ? "dk2" : "lt2"), QLatin1String(d ? "lt2" : "dk2"))
                    + QStringLiteral("<p:sldLayoutIdLst>") + ids + QStringLiteral("</p:sldLayoutIdLst><p:txStyles>") + levels(k.title, "p:titleStyle", rels) + levels(k.body, "p:bodyStyle", rels) + levels(k.other, "p:otherStyle", rels)
                    + QStringLiteral("</p:txStyles></p:sldMaster>");
        rels.add(QStringLiteral("theme"), QStringLiteral("../theme/theme%1.xml").arg(m + 1));
        put(QStringLiteral("ppt/slideMasters/slideMaster%1.xml").arg(m + 1), xml, MASTER);
        put(QStringLiteral("ppt/slideMasters/_rels/slideMaster%1.xml.rels").arg(m + 1), rels.bytes());
        put(QStringLiteral("ppt/theme/theme%1.xml").arg(m + 1), theme(k), THEME);
        at = nullptr;
    }

    bool notes = false;
    for (int i = 0; i < in.slides.size(); ++i) {
        const Slide &s = *in.slides.at(i);
        const int m = qBound(0, s.master, int(in.masters.size()) - 1), l = qBound(0, s.layout, qMax(0, int(in.masters.at(m)->layouts.size()) - 1));
        Rels rels;
        rels.add(QStringLiteral("slideLayout"), QStringLiteral("../slideLayouts/slideLayout%1.xml").arg(firstLayout[m] + l + 1));
        const Scene scene(in, i);
        at = &scene;
        const QString xml = QStringLiteral("<p:sld%1%2%3><p:cSld>").arg(NS, s.hidden ? QStringLiteral(" show=\"0\"") : QString(), s.masterShown ? QString() : QStringLiteral(" showMasterSp=\"0\"")) + ground(s.grounded, s.ground, rels) + tree(s.elements, rels)
                          + QStringLiteral("</p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>") + transition(s.transition) + QStringLiteral("</p:sld>");
        at = nullptr;
        const QString file = QStringLiteral("slide%1.xml").arg(i + 1);
        if (!s.notes.trimmed().isEmpty()) {
            notes = true;
            rels.add(QStringLiteral("notesSlide"), QStringLiteral("../notesSlides/notesSlide%1.xml").arg(i + 1));
            Rels nr;
            nr.add(QStringLiteral("notesMaster"), QStringLiteral("../notesMasters/notesMaster1.xml"));
            nr.add(QStringLiteral("slide"), QStringLiteral("../slides/") + file);
            QString t;
            for (const QString &p : s.notes.split(u'\n'))
                t += QStringLiteral("<a:p>") + (p.isEmpty() ? QString() : QStringLiteral("<a:r><a:rPr/><a:t>") + esc(p) + QStringLiteral("</a:t></a:r>")) + QStringLiteral("</a:p>");
            put(QStringLiteral("ppt/notesSlides/notesSlide%1.xml").arg(i + 1),
                QStringLiteral("<p:notes%1><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>"
                               "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\"/></p:nvPr></p:nvSpPr><p:spPr/></p:sp>"
                               "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" idx=\"1\"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>").arg(NS)
                    + t + QStringLiteral("</p:txBody></p:sp></p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>"),
                "application/vnd.openxmlformats-officedocument.presentationml.notesSlide+xml");
            put(QStringLiteral("ppt/notesSlides/_rels/notesSlide%1.xml.rels").arg(i + 1), nr.bytes());
        }
        put(QStringLiteral("ppt/slides/") + file, xml, SLIDE);
        put(QStringLiteral("ppt/slides/_rels/%1.rels").arg(file), rels.bytes());
        list += QStringLiteral("<p:sldId id=\"%1\" r:id=\"%2\"/>").arg(256 + i).arg(main.add(QStringLiteral("slide"), QStringLiteral("slides/") + file));
    }
    QString notesList;
    if (notes) {
        const int n = in.masters.size() + 1;
        Rels nr;
        nr.add(QStringLiteral("theme"), QStringLiteral("../theme/theme%1.xml").arg(n));
        Master plain;
        plain.name = QStringLiteral("Notes");
        plain.colours = {0xffffffff, 0xff000000, 0xfff1f1f1, 0xff666666, 0xff000000, 0xff9a9a9a, 0xff555555, 0xffc9c9c9, 0xff2e2e2e, 0xff7b7b7b, 0xff000000, 0xff555555};
        put(QStringLiteral("ppt/theme/theme%1.xml").arg(n), theme(plain), THEME);
        put(QStringLiteral("ppt/notesMasters/notesMaster1.xml"),
            QStringLiteral("<p:notesMaster%1><p:cSld><p:bg><p:bgPr><a:solidFill><a:schemeClr val=\"bg1\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>"
                           "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\" idx=\"2\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"685800\" y=\"1143000\"/><a:ext cx=\"5486400\" cy=\"3086100\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom><a:noFill/><a:ln w=\"12700\"><a:solidFill><a:prstClr val=\"black\"/></a:solidFill></a:ln></p:spPr></p:sp>"
                           "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" sz=\"quarter\" idx=\"3\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"685800\" y=\"4400550\"/><a:ext cx=\"5486400\" cy=\"3600450\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr><p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr/><a:t>Notes</a:t></a:r></a:p></p:txBody></p:sp>"
                           "</p:spTree></p:cSld><p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>"
                           "<p:notesStyle><a:lvl1pPr><a:defRPr sz=\"1200\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/></a:defRPr></a:lvl1pPr></p:notesStyle></p:notesMaster>").arg(NS),
            "application/vnd.openxmlformats-officedocument.presentationml.notesMaster+xml");
        put(QStringLiteral("ppt/notesMasters/_rels/notesMaster1.xml.rels"), nr.bytes());
        notesList = QStringLiteral("<p:notesMasterIdLst><p:notesMasterId r:id=\"%1\"/></p:notesMasterIdLst>").arg(main.add(QStringLiteral("notesMaster"), QStringLiteral("notesMasters/notesMaster1.xml")));
    }
    main.add(QStringLiteral("theme"), QStringLiteral("theme/theme1.xml"));
    main.add(QStringLiteral("presProps"), QStringLiteral("presProps.xml"));
    main.add(QStringLiteral("viewProps"), QStringLiteral("viewProps.xml"));
    main.add(QStringLiteral("tableStyles"), QStringLiteral("tableStyles.xml"));
    put(QStringLiteral("ppt/presProps.xml"), QStringLiteral("<p:presentationPr%1/>").arg(NS), "application/vnd.openxmlformats-officedocument.presentationml.presProps+xml");
    put(QStringLiteral("ppt/viewProps.xml"), QStringLiteral("<p:viewPr%1/>").arg(NS), "application/vnd.openxmlformats-officedocument.presentationml.viewProps+xml");
    put(QStringLiteral("ppt/tableStyles.xml"), QStringLiteral("<a:tblStyleLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" def=\"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}\"/>"), "application/vnd.openxmlformats-officedocument.presentationml.tableStyles+xml");
    Rels none;
    const bool narrow = std::fabs(in.size.width() / in.size.height() - 4. / 3) < .01;
    put(QStringLiteral("ppt/presentation.xml"),
        QStringLiteral("<p:presentation%1 saveSubsetFonts=\"1\"><p:sldMasterIdLst>").arg(NS) + masters + QStringLiteral("</p:sldMasterIdLst>") + notesList + (list.isEmpty() ? QString() : QStringLiteral("<p:sldIdLst>") + list + QStringLiteral("</p:sldIdLst>"))
            + QStringLiteral("<p:sldSz cx=\"%1\" cy=\"%2\"%3/><p:notesSz cx=\"6858000\" cy=\"9144000\"/>").arg(emu(in.size.width()), emu(in.size.height()), narrow ? QStringLiteral(" type=\"screen4x3\"") : QString())
            + levels(in.masters.at(0)->other, "p:defaultTextStyle", none) + QStringLiteral("</p:presentation>"),
        kind == QLatin1String("ppsx") ? "application/vnd.openxmlformats-officedocument.presentationml.slideshow.main+xml"
        : kind == QLatin1String("potx") ? "application/vnd.openxmlformats-officedocument.presentationml.template.main+xml" : "application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml");
    put(QStringLiteral("ppt/_rels/presentation.xml.rels"), main.bytes());
    // Who and when is not written down, unless the file said who already.
    put(QStringLiteral("docProps/core.xml"),
        QStringLiteral("<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>") + esc(in.title) + QStringLiteral("</dc:title><dc:subject>") + esc(in.subject)
            + QStringLiteral("</dc:subject><dc:creator>") + esc(in.author) + QStringLiteral("</dc:creator></cp:coreProperties>"),
        "application/vnd.openxmlformats-package.core-properties+xml");
    put(QStringLiteral("docProps/app.xml"), QStringLiteral("<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\"><Application>Symbiote Slides</Application><Slides>%1</Slides></Properties>").arg(in.slides.size()),
        "application/vnd.openxmlformats-officedocument.extended-properties+xml");
    Rels top;
    top.add(QStringLiteral("officeDocument"), QStringLiteral("ppt/presentation.xml"));
    top.add(QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties"), QStringLiteral("docProps/core.xml"));
    top.add(QStringLiteral("extended-properties"), QStringLiteral("docProps/app.xml"));
    QString ext;
    for (const QString &e : std::as_const(endings)) {
        const QString t = e == QLatin1String("jpg") || e == QLatin1String("jpeg") ? QStringLiteral("image/jpeg") : e == QLatin1String("svg") ? QStringLiteral("image/svg+xml") : e == QLatin1String("emf") ? QStringLiteral("image/x-emf")
                        : e == QLatin1String("wmf") ? QStringLiteral("image/x-wmf") : e == QLatin1String("tif") || e == QLatin1String("tiff") ? QStringLiteral("image/tiff")
                        : e == QLatin1String("xlsx") ? QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet") : QStringLiteral("image/") + e;
        ext += QStringLiteral("<Default Extension=\"%1\" ContentType=\"%2\"/>").arg(e, t);
    }
    const QByteArray content = (HEAD + QStringLiteral("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>") + ext + types
                                + QStringLiteral("</Types>")).toUtf8();
    parts.prepend({QStringLiteral("_rels/.rels"), top.bytes()});
    parts.prepend({QStringLiteral("[Content_Types].xml"), content});
    if (parts.size() > 65000) {
        *why = QStringLiteral("There is more in it than one file can hold");
        return {};
    }
    return Zip::pack(parts);
}

} // namespace

QByteArray writePptx(const State &s, const QString &kind, QString *why)
{
    return Writer(s).write(kind, why);
}

} // namespace deck
