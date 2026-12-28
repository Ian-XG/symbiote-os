#include "DeckModel.h"

#include <QHash>
#include <QMutex>
#include <QBuffer>
#include <QPainter>
#include <QRandomGenerator>

/* The themes. A deck belongs to whoever makes it: none of them carries a mark
 * of the system, or looks like its desktop. */
namespace deck {

namespace {

QByteArray png(const QImage &i)
{
    QByteArray b;
    QBuffer f(&b);
    f.open(QIODevice::WriteOnly);
    i.save(&f, "PNG", 60);
    return b;
}

/** A grey drawn in squares, darker towards one edge. */
MediaP squares(bool dark, int edge, double reach, double most)
{
    static const int bayer[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
                                    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25}, {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
    const int C = 160, R = 90, K = 12;
    QImage i(C * K, R * K, QImage::Format_Grayscale8);
    i.fill(dark ? 10 : 255);
    QPainter p(&i);
    const QColor ink = dark ? QColor(255, 255, 255) : QColor(0, 0, 0);
    for (int y = 0; y < R; ++y)
        for (int x = 0; x < C; ++x) {
            const double u = double(x) / C, v = double(y) / R;
            // A slow swell, so that the edge is not a ruled one.
            const double swell = .10 * std::sin(u * 5.1 + 1.3) + .05 * std::sin(u * 13.7);
            const double t = edge == 0 ? (v - (1 - reach) + swell) / reach : (u + v * .55 - (1.55 - reach) + swell * .4) / reach;
            const double g = qBound(0., t, 1.);
            if (g * g * most > (bayer[y & 7][x & 7] + .5) / 64)
                p.fillRect(x * K, y * K, K, K, ink);
        }
    p.end();
    return Media::of(png(i));
}

MediaP grain(int base, int spread)
{
    QImage i(256, 256, QImage::Format_Grayscale8);
    QRandomGenerator r(11);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            i.scanLine(y)[x] = uchar(qBound(0, base + int((r.generateDouble() + r.generateDouble() - 1) * spread), 255));
    return Media::of(png(i));
}

struct Maker {
    Master &m;
    double kx, ky, kf;
    QRectF box(double x, double y, double w, double h) const { return {x * kx, y * ky, w * kx, h * ky}; }

    struct Style {
        double size;
        QString font;                           // empty: the body's
        Ink ink = Ink::of(Tx1);
        Stance::Side align = Stance::ToLeft;
        double spacing = 1.0, letters = 0;
        bool bold = false, caps = false;
    };
    Levels same(const Style &s) const
    {
        Level l;
        l.r.set = Look::Size | Look::Colour | Look::Spacing | Look::Font | Look::Bold | Look::Caps;
        l.r.size = float(std::round(s.size * kf));
        l.r.ink = s.ink;
        l.r.bold = s.bold;
        l.r.caps = s.caps ? 2 : 0;
        l.r.spacing = float(s.letters);
        l.r.font = s.font.isEmpty() ? QStringLiteral("+mn-lt") : s.font;
        l.p.set = Stance::Align | Stance::Spacing | Stance::Bullet | Stance::Left | Stance::Indent | Stance::Before;
        l.p.align = s.align;
        l.p.spacing = float(s.spacing);
        return Levels(LEVELS, l);
    }
    static Element place(const QString &role, int index, const QRectF &box, const QString &prompt, const Levels &levels = {}, int anchor = 0)
    {
        Element e;
        e.role = role;
        e.index = index;
        e.box = box;
        e.name = prompt;
        e.isText = false;
        e.words.levels = levels;
        e.words.set = Words::Inset | Words::Anchor | Words::FitS;
        e.words.l = e.words.r = 0;
        e.words.t = e.words.b = 0;
        e.words.anchor = quint8(anchor);
        e.words.fit = roleKind(role) == QLatin1String("sldNum") ? Words::Fixed : Words::Shrink;
        e.words.insert(0, prompt);
        return e;
    }
    static Element rule(double x1, double y1, double x2, double y2, const Ink &ink, double width = .75)
    {
        Element e;
        e.geom = QStringLiteral("line");
        e.name = QStringLiteral("Rule");
        e.box = QRectF(QPointF(x1, y1), QPointF(x2, y2));
        e.line.fill = Fill::of(ink);
        e.line.width = float(width);
        return e;
    }
    static Element block(const QRectF &r, const Ink &ink)
    {
        Element e;
        e.name = QStringLiteral("Block");
        e.box = r;
        e.fill = Fill::of(ink);
        return e;
    }
};

Layout *add(Master &m, const char *name, const char *type)
{
    Layout l;
    l.name = QString::fromLatin1(name);
    l.type = QString::fromLatin1(type);
    m.layouts.append(l);
    return &m.layouts.last();
}

} // namespace

QVector<ThemeInfo> themes()
{
    return {
        {QStringLiteral("plain"), QStringLiteral("Plain"), QStringLiteral("Nothing but your words")},
        {QStringLiteral("paper"), QStringLiteral("Paper"), QStringLiteral("White, thin rules, much air")},
        {QStringLiteral("ink"), QStringLiteral("Ink"), QStringLiteral("Black, with a little grain")},
        {QStringLiteral("mist"), QStringLiteral("Mist"), QStringLiteral("White into a cool grey")},
        {QStringLiteral("dusk"), QStringLiteral("Dusk"), QStringLiteral("The same after dark")},
        {QStringLiteral("journal"), QStringLiteral("Journal"), QStringLiteral("Book letters on warm paper")},
        {QStringLiteral("studio"), QStringLiteral("Studio"), QStringLiteral("White, with one strong blue")},
        {QStringLiteral("ocean"), QStringLiteral("Ocean"), QStringLiteral("Deep blue, for a dark room")},
        {QStringLiteral("sunset"), QStringLiteral("Sunset"), QStringLiteral("Apricot into rose")},
        {QStringLiteral("forest"), QStringLiteral("Forest"), QStringLiteral("Dark green and cream")},
        {QStringLiteral("pixel"), QStringLiteral("Pixel"), QStringLiteral("Greys made of squares, plain type")},
        {QStringLiteral("draft"), QStringLiteral("Draft"), QStringLiteral("Drawing paper with a fine grid")},
        {QStringLiteral("bold"), QStringLiteral("Poster"), QStringLiteral("Heavy type, black against white")},
    };
}

static MasterP madeTheme(const QString &wanted, const QSizeF &size);

/** Made once: grain and pixels take a moment, and the chooser has shown it before. */
MasterP makeTheme(const QString &key, const QSizeF &size)
{
    static QMutex lock;
    static QHash<QString, MasterP> made;
    const QString id = QStringLiteral("%1:%2:%3").arg(key).arg(size.width()).arg(size.height());
    {
        QMutexLocker l(&lock);
        if (const auto it = made.constFind(id); it != made.constEnd())
            return *it;
    }
    const MasterP m = madeTheme(key, size);
    QMutexLocker l(&lock);
    if (made.size() > 40)
        made.clear();
    made.insert(id, m);
    return m;
}

static MasterP madeTheme(const QString &wanted, const QSizeF &size)
{
    MasterP out(new Master);
    Master &m = *out;
    QString key = wanted;
    for (const ThemeInfo &t : themes())
        if (t.key == key)
            m.name = t.name;
    if (m.name == QLatin1String("Theme")) {
        key = QStringLiteral("paper");
        m.name = QStringLiteral("Paper");
    }
    m.key = key;
    /* Those that are told apart by colour: a page of it at the beginning, before
       each part and at the end, and plain pages between them. */
    struct Wash {
        const char *key, *head, *body;
        QVector<QRgb> colours, ground;      // the ground from its upper left; one colour is a flat one
        bool light;                         // letters on it are the paper's colour
    };
    static const QVector<QRgb> greys = {0xffffffff, 0xff111318, 0xffeef0f3, 0xff646a73, 0xff111318, 0xff8f96a1, 0xff4f5661, 0xffc3c8d0, 0xff2c313a, 0xff757c87, 0xff111318, 0xff4f5661};
    static const Wash washes[] = {
        {"mist", "Inter Light", "Inter", greys, {0xffffffff, 0xffcfd5de}, false},
        {"dusk", "Inter Light", "Inter",
         {0xff0f1116, 0xffffffff, 0xff1d212a, 0xffa4abb8, 0xffffffff, 0xff7f8796, 0xffbcc3cf, 0xff505867, 0xffdde1e8, 0xff69717f, 0xffffffff, 0xffbcc3cf}, {0xff0f1116, 0xff3b4354}, false},
        {"studio", "Montserrat", "Inter",
         {0xffffffff, 0xff101828, 0xffeef2fd, 0xff5d6678, 0xff2457e6, 0xff00a38a, 0xfff2a20c, 0xffe5484d, 0xff7a4fe0, 0xff8792a6, 0xff2457e6, 0xff7a4fe0}, {0xff2457e6}, true},
        {"ocean", "Montserrat", "Lato",
         {0xff0a1c2e, 0xffffffff, 0xff12314d, 0xffa6bed3, 0xff55b7ff, 0xff72e0cf, 0xffffd166, 0xffff8f66, 0xffb8a1ff, 0xffdfeaf4, 0xff72e0cf, 0xffb8a1ff}, {0xff0a1c2e, 0xff17649a}, false},
        {"sunset", "Montserrat", "Lato",
         {0xfffffaf6, 0xff2a171c, 0xffffeadd, 0xff7d5f5c, 0xffd94f2b, 0xfff0a04b, 0xffc0385c, 0xff773a69, 0xff3d5a80, 0xffe9bf4d, 0xffc0385c, 0xff773a69}, {0xffffdcb0, 0xfff7a08c, 0xffe07a98}, false},
        {"forest", "Vollkorn", "Lato",
         {0xfff7f5ed, 0xff16251c, 0xffe6e8d8, 0xff586659, 0xff2f6b4a, 0xffd19a3a, 0xffb2553a, 0xff8aa07a, 0xff4b7887, 0xff786a4c, 0xff2f6b4a, 0xffb2553a}, {0xff14301f, 0xff2f6b4a}, true},
    };
    const Wash *w0 = nullptr;
    for (const Wash &x : washes)
        if (key == QLatin1String(x.key))
            w0 = &x;
    const bool wash = w0, over = w0 && w0->light, journal = key == QLatin1String("journal");
    const bool tinted = journal || (wash && !(w0->colours[Accent1] == w0->colours[Tx1]));      // has a colour to point with
    const bool dark = key == QLatin1String("ink");
    const bool pixel = key == QLatin1String("pixel"), draft = key == QLatin1String("draft"),
               bold = key == QLatin1String("bold"), plain = key == QLatin1String("plain"), paper = journal || key == QLatin1String("paper"), ink = key == QLatin1String("ink");
    if (wash)
        for (int i = 0; i < SLOTS; ++i)
            m.colours[i] = w0->colours[i];
    else if (journal)
        m.colours = {0xfffcfaf4, 0xff1d1a16, 0xfff0ebdf, 0xff6b6357, 0xff8a2b2b, 0xff2f4b5e, 0xffa67c37, 0xff5d6b45, 0xff6a4a63, 0xff9a8f7f, 0xff8a2b2b, 0xff6a4a63};
    else if (dark)
        m.colours = {0xff0a0a0a, 0xffffffff, 0xff1c1c1c, 0xffa3a3a3, 0xffffffff, 0xff7d7d7d, 0xffbdbdbd, 0xff4f4f4f, 0xffdedede, 0xff676767, 0xffffffff, 0xffbdbdbd};
    else
        m.colours = {0xffffffff, 0xff000000, 0xfff1f1f1, 0xff666666, 0xff000000, 0xff9a9a9a, 0xff555555, 0xffc9c9c9, 0xff2e2e2e, 0xff7b7b7b, 0xff000000, 0xff555555};
    if (draft) {
        m.colours[Bg1] = 0xfff7f6f2;
        m.colours[Bg2] = 0xffecebe4;
        m.colours[Tx1] = 0xff141414;
        m.colours[Accent1] = 0xff141414;
    }
    m.headFont = wash ? QString::fromLatin1(w0->head) : journal ? QStringLiteral("EB Garamond") : pixel || draft ? QStringLiteral("JetBrains Mono") : bold ? QStringLiteral("Inter ExtraBold") : ink ? QStringLiteral("Inter ExtraLight") : QStringLiteral("Inter Light");
    m.bodyFont = wash ? QString::fromLatin1(w0->body) : journal ? QStringLiteral("EB Garamond") : QStringLiteral("Inter");
    m.ground = Fill::of(Ink::of(Bg1));
    if (ink) {
        m.ground = Fill();
        m.ground.kind = Fill::Picture;
        m.ground.media = grain(13, 11);
        m.ground.tile = true;
    }

    Maker k{m, size.width() / 960, size.height() / 540, std::sqrt(qMin(1., size.width() / 960 / qMax(.01, size.height() / 540))) * size.height() / 540};
    const Ink black = Ink::of(Tx1), grey = Ink::of(Tx2), faint = Ink::of(Tx1).withAlpha(.16f);
    const Ink point = Ink::of(tinted ? Accent1 : Tx1);
    // Letters on a page of colour, and the quieter ones.
    const Ink lit = Ink::of(over ? Bg1 : Tx1), dim = Ink::of(over ? Bg1 : Tx1).withAlpha(.74f);
    const auto colour = [&](Layout *l, float angle) {
        l->grounded = true;
        if (w0->ground.size() == 1) {
            l->ground = Fill::of(Ink::of(Accent1));
            return;
        }
        l->ground = Fill();
        l->ground.kind = Fill::Gradient;
        l->ground.angle = angle;
        for (int i = 0; i < w0->ground.size(); ++i)
            l->ground.stops << Fill::Stop{float(i) / (w0->ground.size() - 1), Ink::of(QColor(w0->ground[i]))};
    };
    const QString head = QStringLiteral("+mj-lt");
    using Style = Maker::Style;
    const double left = 64, wide = 960 - 2 * left, titleY = bold ? 40 : 46;
    const bool wide_ = wash && qstrcmp(w0->head, "Montserrat") == 0, serif = journal || (wash && qstrcmp(w0->head, "Vollkorn") == 0);
    const double letters = pixel || draft ? -.6 : bold ? -1 : serif ? 0 : -.5;
    const double h1 = bold ? 38 : pixel || draft || wide_ ? 29 : serif ? 36 : 33;

    m.title = k.same({h1, head, black, Stance::ToLeft, .95, letters});
    m.body = k.same({20, {}, black, Stance::ToLeft, 1.12});
    const QString sign = pixel ? QStringLiteral("■") : ink || wash ? QStringLiteral("•") : QStringLiteral("–");
    static const double sizes[] = {20, 17, 15, 14, 14, 14, 14, 14, 14};
    for (int i = 0; i < LEVELS; ++i) {
        Level &l = m.body[i];
        l.r.size = float(std::round(sizes[i] * k.kf));
        l.p.set |= Stance::BulletInk | Stance::BulletSize;
        l.p.marks = Stance::Sign;
        l.p.sign = sign;
        l.p.signInk = tinted ? point : grey;
        l.p.signSize = pixel ? .55f : 1;
        l.p.left = float(20 + 22 * i);
        l.p.indent = -20;
        l.p.before = i ? -5 : -10;
    }
    m.other = k.same({18, {}, black});

    // ── on every slide
    const Style small{10.5, {}, grey, Stance::ToLeft, 1, 0};
    Style smallRight = small;
    smallRight.align = Stance::ToRight;
    const auto foot = [&](QVector<Element> &to) {
        to << Maker::place(QStringLiteral("dt"), 10, k.box(left, 498, 200, 18), QStringLiteral("Date"), k.same(small), 1)
           << Maker::place(QStringLiteral("ftr"), 11, k.box(280, 498, 400, 18), QStringLiteral("Footer"), k.same(small), 1);
        Element n = Maker::place(QStringLiteral("sldNum"), 12, k.box(960 - left - 100, 498, 100, 18), QStringLiteral("‹#›"), k.same(smallRight), 1);
        n.words.paras[0].runs[0].field = QStringLiteral("slidenum");
        to << n;
    };
    if (draft) {
        Element g;
        g.geom.clear();
        g.name = QStringLiteral("Grid");
        g.box = QRectF(QPointF(0, 0), size);
        g.line.fill = Fill::of(Ink::of(Tx1).withAlpha(.07f));
        g.line.width = .5f;
        Stroke s;
        s.filled = false;
        s.size = size;
        const double step = 20;
        for (double x = step; x < size.width(); x += step)
            s.steps << Stroke::Step{Stroke::Move, float(x), 0} << Stroke::Step{Stroke::To, float(x), float(size.height())};
        for (double y = step; y < size.height(); y += step)
            s.steps << Stroke::Step{Stroke::Move, 0, float(y)} << Stroke::Step{Stroke::To, float(size.width()), float(y)};
        g.strokes << s;
        m.elements << g;
    }
    m.elements << Maker::place(QStringLiteral("title"), 0, k.box(left, titleY, wide, 62), QStringLiteral("Title"), {}, 2)
               << Maker::place(QStringLiteral("body"), 1, k.box(left, 142, wide, 330), QStringLiteral("Text"));
    m.elements.last().words.levels.clear();
    foot(m.elements);

    // What a content slide has beside its words.
    QVector<Element> trim;
    if (paper)
        trim << Maker::rule(left * k.kx, 122 * k.ky, (left + wide) * k.kx, 122 * k.ky, faint);
    else if (bold)
        trim << Maker::block(k.box(0, 0, 14, 540), black);
    else if (wash && tinted)
        trim << Maker::block(k.box(left, 34, 36, 4), point);
    else if (draft)
        trim << Maker::rule(left * k.kx, 120 * k.ky, (left + wide) * k.kx, 120 * k.ky, black, 1);
    else if (pixel) {
        const int at[][2] = {{0, 0}, {1, 0}, {2, 0}, {4, 0}, {0, 1}, {1, 1}, {3, 1}, {0, 2}, {2, 2}, {5, 1}, {0, 3}, {1, 4}, {7, 0}};
        Element g;
        g.geom.clear();
        g.name = QStringLiteral("Squares");
        g.box = k.box(960 - 8 * 8, 0, 64, 40);
        g.fill = Fill::of(black);
        g.lined = true;
        Stroke s;
        s.stroked = false;
        s.size = QSizeF(8, 5);
        for (const auto &q : at) {
            const float x = 7 - q[0], y = q[1];
            s.steps << Stroke::Step{Stroke::Move, x, y} << Stroke::Step{Stroke::To, x + 1, y} << Stroke::Step{Stroke::To, x + 1, y + 1}
                    << Stroke::Step{Stroke::To, x, y + 1} << Stroke::Step{Stroke::Close};
        }
        g.strokes << s;
        trim << g;
    }

    // ── the layouts
    const auto title = [&](const QString &t = QStringLiteral("Title")) { return Maker::place(QStringLiteral("title"), 0, k.box(left, titleY, wide, 62), t, {}, 2); };

    Layout *l = add(m, "Title", "title");
    l->master = draft;
    {
        const bool low = paper || ink || plain;
        const double y = pixel ? 84 : draft ? 150 : bold ? 96 : low ? 170 : 282;   // below the band, two lines of it too
        const double w = 760;
        Element t = Maker::place(QStringLiteral("ctrTitle"), 0, k.box(left, y, w, bold ? 230 : 130), QStringLiteral("Title"),
                                 k.same({bold ? 72. : pixel || draft ? 46. : wide_ ? 48. : 56., head, wash ? lit : black, Stance::ToLeft, .95, bold ? -2.4 : serif ? -.4 : -1.4}), 2);
        Element s = Maker::place(QStringLiteral("subTitle"), 1, k.box(left, y + (bold ? 246 : 146), w, 60), QStringLiteral("Subtitle"), k.same({19, {}, wash ? dim : grey, Stance::ToLeft, 1.15}));
        if (paper) {
            l->elements << Maker::rule(left * k.kx, 64 * k.ky, (left + wide) * k.kx, 64 * k.ky, faint)
                        << Maker::rule(left * k.kx, 476 * k.ky, (left + wide) * k.kx, 476 * k.ky, faint);
        } else if (wash) {
            colour(l, 40);
        } else if (pixel) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 0, .38, 1.05);
        } else if (draft) {
            l->elements << Maker::rule(left * k.kx, (y + 138) * k.ky, (left + wide) * k.kx, (y + 138) * k.ky, black, 1);
        } else if (bold) {
            l->grounded = true;
            l->ground = Fill::of(black);
            const Ink white = Ink::of(Bg1);
            for (Level &v : t.words.levels)
                v.r.ink = white;
            for (Level &v : s.words.levels)
                v.r.ink = Ink::of(Bg1).withAlpha(.65f);
        }
        l->elements << t << s;
    }

    l = add(m, "Section", "secHead");
    l->master = draft;
    {
        const bool turn = paper || bold || plain;                       // the page the other way round
        const Ink on = turn ? Ink::of(Bg1) : wash ? lit : black, soft = turn ? Ink::of(Bg1).withAlpha(.6f) : wash ? dim : grey;
        if (turn) {
            l->grounded = true;
            l->ground = Fill::of(black);
        } else if (wash) {
            colour(l, 140);
        } else if (pixel) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 1, .75, 1.05);
        }
        const double w = pixel ? 560 : 720;
        l->elements << Maker::place(QStringLiteral("title"), 0, k.box(left, 190, w, 90), QStringLiteral("Section"), k.same({bold ? 58. : pixel || draft || wide_ ? 40. : 46., head, on, Stance::ToLeft, .95, serif ? -.3 : -1.1}), 2)
                    << Maker::place(QStringLiteral("body"), 1, k.box(left, draft || ink ? 306 : 292, w, 60), QStringLiteral("What it is about"), k.same({18, {}, soft, Stance::ToLeft, 1.15}));
        if (paper || plain)
            l->elements << Maker::rule(left * k.kx, 64 * k.ky, (left + 40) * k.kx, 64 * k.ky, on, 1.5);
        if (draft)
            l->elements << Maker::rule(left * k.kx, 292 * k.ky, (left + wide) * k.kx, 292 * k.ky, black, 1);
        if (ink)
            l->elements << Maker::rule(left * k.kx, 292 * k.ky, (left + 60) * k.kx, 292 * k.ky, black, 1);
    }

    l = add(m, "Content", "obj");
    l->elements = trim;
    l->elements << title() << Maker::place(QStringLiteral("obj"), 1, k.box(left, 146, wide, 326), QStringLiteral("Text"));
    foot(l->elements);

    l = add(m, "Two columns", "twoObj");
    l->elements = trim;
    l->elements << title() << Maker::place(QStringLiteral("obj"), 1, k.box(left, 146, 396, 326), QStringLiteral("Text"))
                << Maker::place(QStringLiteral("obj"), 2, k.box(left + wide - 396, 146, 396, 326), QStringLiteral("Text"));
    foot(l->elements);

    l = add(m, "Picture", "picTx");
    l->master = draft;
    l->elements << Maker::place(QStringLiteral("pic"), 13, k.box(440, 0, 520, 540), QStringLiteral("Picture"))
                << Maker::place(QStringLiteral("title"), 0, k.box(left, 130, 330, 120), QStringLiteral("Title"), k.same({bold ? 34. : pixel || draft ? 26. : 30., head, black, Stance::ToLeft, .98, letters}), 2)
                << Maker::place(QStringLiteral("body"), 14, k.box(left, 268, 330, 200), QStringLiteral("Text"), k.same({16, {}, grey, Stance::ToLeft, 1.25}));

    l = add(m, "Quote", "");
    l->master = draft;
    {
        const QString marks = QStringLiteral("“");
        Element q;
        q.name = QStringLiteral("Mark");
        q.isText = true;
        q.box = k.box(left - 6, 62, 120, 100);
        q.words.set = Words::Inset;
        q.words.l = q.words.t = q.words.r = q.words.b = 0;
        Look big;
        big.set = Look::Font | Look::Size | Look::Colour;
        big.font = bold ? QStringLiteral("Inter ExtraBold") : serif ? m.headFont : QStringLiteral("Inter");
        big.size = float(110 * k.kf);
        big.ink = tinted ? point : bold || pixel ? black : Ink::of(Tx1).withAlpha(.22f);
        q.words.insert(0, marks, &big);
        l->elements << q
                    << Maker::place(QStringLiteral("body"), 13, k.box(left, 150, 780, 210), QStringLiteral("What somebody said"), k.same({bold ? 40. : wide_ ? 30. : 34., head, black, Stance::ToLeft, 1.12, serif ? 0 : -.6}), 1)
                    << Maker::place(QStringLiteral("body"), 14, k.box(left, 384, 780, 40), QStringLiteral("Who said it"), k.same({15, {}, grey}));
        if (!plain)
            l->elements << Maker::rule(left * k.kx, 374 * k.ky, (left + 40) * k.kx, 374 * k.ky, point, 1);
    }

    l = add(m, "Big number", "");
    l->master = draft;
    {
        const bool turn = bold;
        const Ink on = turn ? Ink::of(Bg1) : point, soft = turn ? Ink::of(Bg1).withAlpha(.65f) : grey;
        if (turn) {
            l->grounded = true;
            l->ground = Fill::of(black);
        }
        Levels number = k.same({bold ? 190. : 176., pixel || draft ? QStringLiteral("JetBrains Mono") : bold ? QStringLiteral("Inter ExtraBold") : wide_ || serif ? m.headFont : QStringLiteral("Inter ExtraLight"), on, Stance::ToLeft, .9, serif ? -3. : -7.});
        l->elements << Maker::place(QStringLiteral("body"), 13, k.box(left - 6, 110, wide + 6, 210), QStringLiteral("42"), number, 2)
                    << Maker::place(QStringLiteral("body"), 14, k.box(left, 340, 560, 90), QStringLiteral("What the number means"), k.same({20, {}, soft, Stance::ToLeft, 1.2}));
    }

    l = add(m, "Title only", "titleOnly");
    l->elements = trim;
    l->elements << title();
    foot(l->elements);

    l = add(m, "Closing", "");
    l->master = draft;
    {
        const bool turn = bold || paper;
        const Ink on = turn ? Ink::of(Bg1) : wash ? lit : black, soft = turn ? Ink::of(Bg1).withAlpha(.6f) : wash ? dim : grey;
        l->grounded = turn || pixel;
        if (turn)
            l->ground = Fill::of(black);
        if (wash)
            colour(l, 40);
        if (pixel) {
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 0, .4, .9);
        }
        const double y = pixel ? 150 : 202;
        l->elements << Maker::place(QStringLiteral("ctrTitle"), 0, k.box(130, y, 700, 70), QStringLiteral("Thank you"), k.same({bold ? 48. : pixel || draft || wide_ ? 34. : 40., head, on, Stance::Centre, 1, serif ? -.2 : -1.}), 1)
                    << Maker::place(QStringLiteral("subTitle"), 1, k.box(130, y + 78, 700, 50), QStringLiteral("Where to find you"), k.same({16, {}, soft, Stance::Centre, 1.2}));
    }

    l = add(m, "Blank", "blank");
    l->master = draft;
    foot(l->elements);
    // The grid and what else every slide of it has is on the master.
    return out;
}

int layoutLike(const Master &m, const QString &type)
{
    for (int i = 0; i < m.layouts.size(); ++i)
        if (m.layouts[i].type == type || m.layouts[i].name.compare(type, Qt::CaseInsensitive) == 0)
            return i;
    return -1;
}

SlideP fromLayout(const State &s, int master, int layout)
{
    SlideP out(new Slide);
    out->master = qBound(0, master, qMax(0, int(s.masters.size()) - 1));
    const Master &m = s.masterOf(*out);
    out->layout = qBound(0, layout, qMax(0, int(m.layouts.size()) - 1));
    const Layout &l = s.layoutOf(*out);
    for (const Element &h : l.elements) {
        if (!h.isHolder() || h.role == QLatin1String("dt") || h.role == QLatin1String("ftr") || h.role == QLatin1String("hdr"))
            continue;
        Element e;
        e.id = newId(*out);
        e.role = h.role;
        e.index = h.index;
        e.name = h.name.isEmpty() ? h.role : h.name;
        e.placed = e.filled = e.lined = false;
        e.words.paras.append(Para());
        if (h.role == QLatin1String("sldNum")) {
            Run r;
            r.text = QStringLiteral("‹#›");
            r.field = QStringLiteral("slidenum");
            e.words.paras[0].runs << r;
            e.name = QStringLiteral("Slide number");
        }
        out->elements << e;
    }
    settle(s, *out);
    return out;
}

void relayout(const State &s, Slide &slide, int master, int layout)
{
    /* What was written goes into the place of the same kind, in order. Places
       nobody wrote in go away with their layout; what finds no place stays
       where it is and stands on its own. */
    const Slide was = slide;
    const Scene before(s, was.master, was.layout);
    slide.master = master;
    slide.layout = layout;
    const SlideP fresh = fromLayout(s, slide.master, slide.layout);
    QVector<Element> places = fresh->elements, out;
    QVector<bool> taken(places.size(), false);
    const auto roomFor = [&](const Element &e) {
        const QString k = roleKind(e.role);
        for (int pass = 0; pass < 3; ++pass)
            for (int i = 0; i < places.size(); ++i)
                if (!taken[i] && roleKind(places[i].role) == k && (places[i].role == QLatin1String("pic")) == (e.role == QLatin1String("pic") || e.kind == Element::Picture)
                    && (pass || places[i].index == e.index) && (pass > 1 || pass == 0 || places[i].role == e.role))
                    return i;
        return -1;
    };
    Scene old = before;
    old.slide = &was;
    for (Element e : was.elements) {
        if (!e.isHolder()) {
            out << e;
            continue;
        }
        const bool empty = e.kind == Element::Shape && e.words.empty();
        const int i = roomFor(e);
        if (i >= 0) {
            taken[i] = true;
            e.role = places[i].role;
            e.index = places[i].index;
            if (!(e.placed && !empty) || e.kind == Element::Shape)
                e.placed = false;
            if (e.kind == Element::Picture)     // it fills its new place, whatever its shape
                e.placed = false;
            out << e;
        } else if (!empty && roleKind(e.role) != QLatin1String("sldNum")) {
            const Levels l = old.levels(e);
            const Words f = old.frame(e);
            const QVector<Para> paras = e.words.paras;
            e.fill = old.fill(e);
            e.line = old.line(e);
            e.box = old.place(e);
            e.words = f;
            e.words.paras = paras;
            e.words.levels = l;
            e.role.clear();
            e.index = 0;
            e.placed = e.filled = e.lined = true;
            out << e;
        }
    }
    for (int i = 0; i < places.size(); ++i)
        if (!taken[i]) {
            Element e = places[i];
            e.id = newId(slide);
            out << e;
        }
    slide.elements = out;
    settle(s, slide);
    for (Element &e : slide.elements)           // a picture is cut to its place, not squeezed
        if (e.kind == Element::Picture && e.isHolder() && !e.placed && e.media && e.box.height() > 0) {
            const double have = double(e.media->size.width()) / qMax(1, e.media->size.height()), want = e.box.width() / e.box.height();
            e.crop = have > want ? QRectF((1 - want / have) / 2, 0, want / have, 1) : QRectF(0, (1 - have / want) / 2, 1, have / want);
        }
}

State begin(const QString &key, const QSizeF &size)
{
    State s;
    s.size = size;
    s.masters << makeTheme(key, size);
    s.slides << fromLayout(s, 0, 0);
    return s;
}

} // namespace deck
