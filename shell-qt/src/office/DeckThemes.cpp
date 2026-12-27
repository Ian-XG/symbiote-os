#include "DeckModel.h"
#include "DeckSpider.h"

#include <QHash>
#include <QMutex>
#include <QBuffer>
#include <QPainter>
#include <QRandomGenerator>

/* Our own themes. Black, white and the greys between them; what they have to
 * be told apart by is line, grain and signal. */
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

/** The desktop's own signal: lines, bent by what sits on them, and a band of static. */
MediaP signal(bool dark, double cx, double cy, double weight, double band)
{
    const int W = 1920, H = 1080;
    QImage i(W, H, QImage::Format_Grayscale8);
    i.fill(dark ? 10 : 255);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    const double X = cx * W, Y = cy * H;
    for (int y = 5; y < H; y += 10) {
        const double fade = std::exp(-std::pow((y - Y) / (H * .55), 2));
        const int g = dark ? int(16 + 34 * fade) : int(250 - 36 * fade);
        QPainterPath l;
        for (int x = 0; x <= W; x += 12) {
            const double u = (x - X) / 210, v = (y - Y) / 170;
            const double at = y - weight * v * std::exp(-(u * u + v * v) * .9) * 1.6;
            x ? l.lineTo(x, at) : l.moveTo(x, at);
        }
        p.strokePath(l, QPen(QColor(g, g, g), 1.5));
    }
    if (band > 0) {
        p.setRenderHint(QPainter::Antialiasing, false);
        QRandomGenerator r(7);
        for (int k = 0; k < 2300; ++k) {
            const double off = (r.generateDouble() + r.generateDouble() + r.generateDouble() - 1.5) * 34;
            const int x = int(r.bounded(W / 12) * 12), w = 12 * (1 + int(r.bounded(3u)));
            const double near = std::exp(-off * off / 300);
            const int g = dark ? int(20 + 130 * near * band) : int(245 - 150 * near * band);
            p.fillRect(x, int(Y + off) / 3 * 3, w, 2, QColor(g, g, g));
        }
    }
    p.end();
    return Media::of(png(i));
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

Element spider(const QRectF &box, const Ink &ink)
{
    Element e;
    e.name = QStringLiteral("Spider");
    e.geom.clear();
    Stroke s;
    s.size = QSizeF(750, 1000);
    s.stroked = false;
    bool first = true;
    for (size_t i = 0; i < sizeof SPIDER / sizeof *SPIDER; ++i) {
        if (SPIDER[i] < 0) {
            s.steps.append(Stroke::Step{Stroke::Close});
            first = true;
            continue;
        }
        s.steps.append({first ? Stroke::Move : Stroke::To, float(SPIDER[i]), float(SPIDER[i + 1])});
        ++i;
        first = false;
    }
    e.strokes << s;
    const double h = qMin(box.height(), box.width() / .75);
    e.box = QRectF(box.center().x() - h * .375, box.center().y() - h / 2, h * .75, h);
    e.fill = Fill::of(ink);
    return e;
}

QVector<ThemeInfo> themes()
{
    return {
        {QStringLiteral("paper"), QStringLiteral("Paper"), QStringLiteral("White, thin rules, much air")},
        {QStringLiteral("ink"), QStringLiteral("Ink"), QStringLiteral("Black, with a little grain")},
        {QStringLiteral("signal"), QStringLiteral("Signal"), QStringLiteral("Lines that bend round the spider")},
        {QStringLiteral("night"), QStringLiteral("Night signal"), QStringLiteral("The same signal after dark")},
        {QStringLiteral("pixel"), QStringLiteral("Pixel"), QStringLiteral("Greys made of squares, plain type")},
        {QStringLiteral("draft"), QStringLiteral("Draft"), QStringLiteral("Drawing paper with a fine grid")},
        {QStringLiteral("bold"), QStringLiteral("Poster"), QStringLiteral("Heavy type, black against white")},
        {QStringLiteral("plain"), QStringLiteral("Plain"), QStringLiteral("Nothing but your words")},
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
    const bool dark = key == QLatin1String("ink") || key == QLatin1String("night");
    const bool bent = key == QLatin1String("signal") || key == QLatin1String("night"), pixel = key == QLatin1String("pixel"), draft = key == QLatin1String("draft"),
               bold = key == QLatin1String("bold"), plain = key == QLatin1String("plain"), paper = key == QLatin1String("paper"), ink = key == QLatin1String("ink");
    if (dark)
        m.colours = {0xff0a0a0a, 0xffffffff, 0xff1c1c1c, 0xffa3a3a3, 0xffffffff, 0xff7d7d7d, 0xffbdbdbd, 0xff4f4f4f, 0xffdedede, 0xff676767, 0xffffffff, 0xffbdbdbd};
    else
        m.colours = {0xffffffff, 0xff000000, 0xfff1f1f1, 0xff666666, 0xff000000, 0xff9a9a9a, 0xff555555, 0xffc9c9c9, 0xff2e2e2e, 0xff7b7b7b, 0xff000000, 0xff555555};
    if (draft) {
        m.colours[Bg1] = 0xfff7f6f2;
        m.colours[Bg2] = 0xffecebe4;
        m.colours[Tx1] = 0xff141414;
        m.colours[Accent1] = 0xff141414;
    }
    m.headFont = pixel || draft ? QStringLiteral("JetBrains Mono") : bold ? QStringLiteral("Inter ExtraBold") : ink || bent ? QStringLiteral("Inter ExtraLight") : QStringLiteral("Inter Light");
    m.bodyFont = QStringLiteral("Inter");
    m.ground = Fill::of(Ink::of(Bg1));
    if (ink) {
        m.ground = Fill();
        m.ground.kind = Fill::Picture;
        m.ground.media = grain(13, 11);
        m.ground.tile = true;
    }

    Maker k{m, size.width() / 960, size.height() / 540, std::sqrt(qMin(1., size.width() / 960 / qMax(.01, size.height() / 540))) * size.height() / 540};
    const Ink black = Ink::of(Tx1), grey = Ink::of(Tx2), faint = Ink::of(Tx1).withAlpha(.16f);
    const QString head = QStringLiteral("+mj-lt");
    using Style = Maker::Style;
    const double left = 64, wide = 960 - 2 * left, titleY = bold ? 40 : 46;
    const double letters = pixel || draft ? -.6 : bold ? -1 : -.5;
    const double h1 = bold ? 38 : pixel || draft ? 29 : 33;

    m.title = k.same({h1, head, black, Stance::ToLeft, .95, letters});
    m.body = k.same({20, {}, black, Stance::ToLeft, 1.12});
    const QString sign = pixel ? QStringLiteral("■") : ink || bent ? QStringLiteral("•") : QStringLiteral("–");
    static const double sizes[] = {20, 17, 15, 14, 14, 14, 14, 14, 14};
    for (int i = 0; i < LEVELS; ++i) {
        Level &l = m.body[i];
        l.r.size = float(std::round(sizes[i] * k.kf));
        l.p.set |= Stance::BulletInk | Stance::BulletSize;
        l.p.marks = Stance::Sign;
        l.p.sign = sign;
        l.p.signInk = grey;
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
        trim << Maker::rule(left * k.kx, 122 * k.ky, (left + wide) * k.kx, 122 * k.ky, faint)
             << spider(k.box(left - 3, 494, 20, 26), black);
    else if (ink)
        trim << spider(k.box(left - 3, 494, 20, 26), black);
    else if (bold)
        trim << Maker::block(k.box(0, 0, 14, 540), black);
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
    } else if (bent) {
        trim << spider(k.box(960 - left - 26, 40, 26, 34), black);
    }

    // ── the layouts
    const auto title = [&](const QString &t = QStringLiteral("Title")) { return Maker::place(QStringLiteral("title"), 0, k.box(left, titleY, bent ? wide - 60 : wide, 62), t, {}, 2); };

    Layout *l = add(m, "Title", "title");
    l->master = draft;
    {
        const bool low = paper || ink || plain;
        const double y = pixel ? 92 : draft ? 150 : bold ? 96 : low ? 170 : 282;   // below the band, two lines of it too
        const double w = bent ? 470 : 760;
        Element t = Maker::place(QStringLiteral("ctrTitle"), 0, k.box(left, y, w, bold ? 230 : 130), QStringLiteral("Title"),
                                 k.same({bold ? 72. : pixel || draft ? 46. : bent ? 48. : 56., head, black, Stance::ToLeft, .95, bold ? -2.4 : pixel || draft ? -1.4 : -1.4}), 2);
        Element s = Maker::place(QStringLiteral("subTitle"), 1, k.box(left, y + (bold ? 246 : 146), w, 60), QStringLiteral("Subtitle"), k.same({19, {}, grey, Stance::ToLeft, 1.15}));
        if (paper) {
            l->elements << Maker::rule(left * k.kx, 64 * k.ky, (left + wide) * k.kx, 64 * k.ky, faint)
                        << Maker::rule(left * k.kx, 476 * k.ky, (left + wide) * k.kx, 476 * k.ky, faint)
                        << spider(k.box(960 - left - 60, 84, 60, 80), black);
        } else if (ink) {
            l->elements << spider(k.box(left - 6, 60, 66, 88), black);
        } else if (bent) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = signal(dark, .75, .47, 46, 1);
            l->elements << spider(k.box(610, 108, 220, 293), black);
        } else if (pixel) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 0, .52, 1.05);
        } else if (draft) {
            l->elements << Maker::rule(left * k.kx, (y + 138) * k.ky, (left + wide) * k.kx, (y + 138) * k.ky, black, 1) << spider(k.box(left - 4, 60, 45, 60), black);
        } else if (bold) {
            l->grounded = true;
            l->ground = Fill::of(black);
            const Ink white = Ink::of(Bg1);
            for (Level &v : t.words.levels)
                v.r.ink = white;
            for (Level &v : s.words.levels)
                v.r.ink = Ink::of(Bg1).withAlpha(.65f);
            l->elements << spider(k.box(960 - left - 72, 408, 72, 96), white);
        }
        l->elements << t << s;
    }

    l = add(m, "Section", "secHead");
    l->master = draft;
    {
        const bool turn = paper || bold || plain;                       // the page the other way round
        const Ink on = turn ? Ink::of(Bg1) : black, soft = turn ? Ink::of(Bg1).withAlpha(.6f) : grey;
        if (turn) {
            l->grounded = true;
            l->ground = Fill::of(black);
        } else if (bent) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = signal(dark, .5, .8, 0, .9);
        } else if (pixel) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 1, .75, 1.05);
        }
        const double w = pixel ? 560 : 720;
        l->elements << Maker::place(QStringLiteral("title"), 0, k.box(left, 190, w, 90), QStringLiteral("Section"), k.same({bold ? 58. : pixel || draft ? 40. : 46., head, on, Stance::ToLeft, .95, -1.1}), 2)
                    << Maker::place(QStringLiteral("body"), 1, k.box(left, 292, w, 60), QStringLiteral("What it is about"), k.same({18, {}, soft, Stance::ToLeft, 1.15}));
        if (paper || plain)
            l->elements << Maker::rule(left * k.kx, 64 * k.ky, (left + 40) * k.kx, 64 * k.ky, on, 1.5);
        if (draft)
            l->elements << Maker::rule(left * k.kx, 284 * k.ky, (left + wide) * k.kx, 284 * k.ky, black, 1);
        if (ink)
            l->elements << Maker::rule(left * k.kx, 284 * k.ky, (left + 60) * k.kx, 284 * k.ky, black, 1);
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
        big.font = bold ? QStringLiteral("Inter ExtraBold") : QStringLiteral("Inter");
        big.size = float(110 * k.kf);
        big.ink = bold || pixel ? black : Ink::of(Tx1).withAlpha(.22f);
        q.words.insert(0, marks, &big);
        l->elements << q
                    << Maker::place(QStringLiteral("body"), 13, k.box(left, 150, 780, 210), QStringLiteral("What somebody said"), k.same({bold ? 40. : 34., head, black, Stance::ToLeft, 1.12, -.6}), 1)
                    << Maker::place(QStringLiteral("body"), 14, k.box(left, 384, 780, 40), QStringLiteral("Who said it"), k.same({15, {}, grey}));
        if (!plain)
            l->elements << Maker::rule(left * k.kx, 374 * k.ky, (left + 40) * k.kx, 374 * k.ky, black, 1);
    }

    l = add(m, "Big number", "");
    l->master = draft;
    {
        const bool turn = bold;
        const Ink on = turn ? Ink::of(Bg1) : black, soft = turn ? Ink::of(Bg1).withAlpha(.65f) : grey;
        if (turn) {
            l->grounded = true;
            l->ground = Fill::of(black);
        }
        if (bent) {
            l->grounded = true;
            l->ground.kind = Fill::Picture;
            l->ground.media = signal(dark, .5, .5, 0, 0);
        }
        Levels number = k.same({bold ? 190. : 176., pixel || draft ? QStringLiteral("JetBrains Mono") : bold ? QStringLiteral("Inter ExtraBold") : QStringLiteral("Inter ExtraLight"), on, Stance::ToLeft, .9, -7});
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
        const Ink on = turn ? Ink::of(Bg1) : black, soft = turn ? Ink::of(Bg1).withAlpha(.6f) : grey;
        l->grounded = turn || bent || pixel;
        if (turn)
            l->ground = Fill::of(black);
        if (bent) {
            l->ground.kind = Fill::Picture;
            l->ground.media = signal(dark, .5, .31, 40, 1);
        }
        if (pixel) {
            l->ground.kind = Fill::Picture;
            l->ground.media = squares(false, 0, .4, .9);
        }
        const double y = pixel ? 150 : 290;
        if (!plain && !pixel)
            l->elements << spider(k.box(480 - 75, 72, 150, 190), on);
        if (pixel)
            l->elements << spider(k.box(480 - 36, 52, 72, 92), on);
        l->elements << Maker::place(QStringLiteral("ctrTitle"), 0, k.box(130, y, 700, 70), QStringLiteral("Thank you"), k.same({bold ? 48. : pixel || draft ? 34. : 40., head, on, Stance::Centre, 1, -1}), 1)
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
