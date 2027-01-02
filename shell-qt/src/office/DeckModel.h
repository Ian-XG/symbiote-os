#pragma once

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QMutex>
#include <QPainterPath>
#include <QSharedData>
#include <QSharedDataPointer>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>

/* What a presentation is made of, as plain values.
 *
 * Lengths are points, 72 to the inch: a wide slide is 960 by 540. Copying any
 * of it costs next to nothing until one of the copies is changed, which is how
 * undo works: every step is a whole deck, sharing with its neighbours all that
 * is the same in both. */
namespace deck {

constexpr int MAX_SLIDES = 3000, MAX_ELEMENTS = 6000, MAX_DEEP = 12, LEVELS = 9;

enum Slot : qint8 { Bg1, Tx1, Bg2, Tx2, Accent1, Accent2, Accent3, Accent4, Accent5, Accent6, Hlink, Visited, SLOTS };

/** A colour: itself, or a place in the theme, and what is done to it. */
struct Ink {
    enum Kind : quint8 { None, Rgb, Theme, Given } kind = None;     // Given: whatever the style is used with
    enum Mod : quint8 { LumMod, LumOff, SatMod, SatOff, Shade, Tint, Alpha, AlphaMod, HueMod, HueOff, Gray, Inverse, Lum, Sat };
    qint8 slot = Tx1;
    QRgb rgb = 0xff000000;
    QVector<QPair<Mod, float>> mods;

    static Ink of(const QColor &c);
    static Ink of(Slot s, float lumMod = 1, float lumOff = 0);
    float alpha() const;
    Ink withAlpha(float a) const;
    bool operator==(const Ink &o) const { return kind == o.kind && (kind != Rgb || rgb == o.rgb) && (kind != Theme || slot == o.slot) && mods == o.mods; }
    bool operator!=(const Ink &o) const { return !(*this == o); }
};

/** A picture as it is in the file. */
struct Media {
    Media() = default;
    ~Media();
    Media(const Media &) = delete;
    QByteArray bytes, hash;
    QString ext;                                // "png", without the dot
    QSize size;                                 // as it should be seen
    /** No smaller than `need` if it can be, and seldom much larger. */
    QImage at(const QSize &need) const;
    /** Null if it is not a picture that can be read here. */
    static std::shared_ptr<const Media> of(const QByteArray &bytes);
    /** One that cannot be shown here, kept so that it is still in the file. */
    static std::shared_ptr<const Media> sealed(const QByteArray &bytes, const QString &ext);

private:
    mutable QMutex lock;
};
using MediaP = std::shared_ptr<const Media>;

struct Fill {
    enum Kind : quint8 { None, Solid, Gradient, Picture, Pattern } kind = None;
    struct Stop { float at; Ink ink; bool operator==(const Stop &o) const { return at == o.at && ink == o.ink; } };
    Ink ink;
    QVector<Stop> stops;                        // Gradient; a Pattern has its two inks here
    float angle = 90;                           // of a Gradient, clockwise from the right
    bool radial = false;
    MediaP media;
    QRectF crop{0, 0, 1, 1};                    // the part that is used
    bool tile = false;
    float tileScale = 1, alpha = 1;
    QString pattern;
    static Fill of(const Ink &i) { Fill f; f.kind = i.kind == Ink::None ? None : Solid; f.ink = i; return f; }
    bool operator==(const Fill &o) const
    { return kind == o.kind && ink == o.ink && stops == o.stops && angle == o.angle && radial == o.radial && media == o.media
          && crop == o.crop && tile == o.tile && tileScale == o.tileScale && alpha == o.alpha && pattern == o.pattern; }
};

struct Line {
    enum End : quint8 { Plain, Arrow, Triangle, Stealth, Diamond, Oval };
    Fill fill;                                  // None: there is no line
    float width = 0.75f;
    QString dash;                               // "dash", "sysDot"...; empty is unbroken
    End head = Plain, tail = Plain;
    bool roundCap = false;
    bool operator==(const Line &o) const { return fill == o.fill && width == o.width && dash == o.dash && head == o.head && tail == o.tail && roundCap == o.roundCap; }
};

struct Shadow {
    bool on = false;
    Ink ink;
    float blur = 12, dist = 4, angle = 90;
    bool operator==(const Shadow &o) const { return on == o.on && ink == o.ink && blur == o.blur && dist == o.dist && angle == o.angle; }
};

// ── text ───────────────────────────────────────────────────────────────────

/** How letters look. Only what `set` says is said here; the rest comes from
    the paragraph's level, the layout, the theme. */
struct Look {
    enum Bit { Font = 1, Size = 2, Bold = 4, Italic = 8, Under = 16, Strike = 32, Colour = 64, Spacing = 128, Base = 256, Mark = 512, Caps = 1024 };
    quint32 set = 0;
    QString font;                               // "+mj-lt" and "+mn-lt" are the theme's
    float size = 18, spacing = 0, base = 0;     // base: above the line, as a part of the size
    bool bold = false, italic = false, under = false, strike = false;
    quint8 caps = 0;                            // 1 small, 2 all
    Ink ink, mark;
    QString link;                               // http, https, mailto, "slide:<uid>", "slide:next"
    void over(const Look &o);                   // what `o` says wins
    bool operator==(const Look &o) const;
};

struct Stance {                                 // of a paragraph
    enum Bit { Align = 1, Left = 2, Indent = 4, Bullet = 8, Spacing = 16, Before = 32, After = 64, Rtl = 128, BulletInk = 256, BulletSize = 512, BulletFont = 1024, Tabs = 2048 };
    enum Side : quint8 { ToLeft, Centre, ToRight, Justify };
    quint32 set = 0;
    Side align = ToLeft;
    bool rtl = false;
    float left = 0, indent = 0;                 // indent: of the first line, from left
    enum Marks : quint8 { NoMark, Sign, Number } marks = NoMark;
    QString sign, numbering = QStringLiteral("arabicPeriod"), signFont;
    int from = 1;
    Ink signInk;
    float signSize = 1;                         // of the text; negative: points
    // Over zero: a part of the line; under zero: points.
    float spacing = 1, before = 0, after = 0;
    QVector<float> tabs;
    void over(const Stance &o);
    bool operator==(const Stance &o) const;
};

struct Level { Stance p; Look r; bool operator==(const Level &o) const { return p == o.p && r == o.r; } };
using Levels = QVector<Level>;                  // empty or LEVELS of them

struct Run {
    QString text;                               // a line break within a paragraph is U+2028
    Look look;
    QString field;                              // "slidenum", "datetime1"...
};
struct Para {
    QVector<Run> runs;
    Stance stance;
    int level = 0;
    Look end;                                   // what is typed into it when it is empty
    int size() const { int n = 0; for (const Run &r : runs) n += r.text.size(); return n; }
    QString text() const { QString t; for (const Run &r : runs) t += r.text; return t; }
};

struct Words {
    enum Fit : quint8 { Fixed, Shrink, Grow };
    enum Set { Inset = 1, Anchor = 2, Wrap = 4, FitS = 8, Turn = 16, Columns = 32 };
    QVector<Para> paras;
    Levels levels;                              // its own, over the layout's
    quint32 set = 0;
    float l = 7.2f, t = 3.6f, r = 7.2f, b = 3.6f;
    quint8 anchor = 0;                          // top, middle, bottom
    bool wrap = true;
    Fit fit = Fixed;
    QString turn;                               // "vert", "vert270"
    int columns = 1;
    float gutter = 0;

    bool empty() const { return paras.isEmpty() || (paras.size() == 1 && paras[0].size() == 0); }
    int size() const { int n = qMax(0, int(paras.size()) - 1); for (const Para &p : paras) n += p.size(); return n; }
    QString plain() const;
    /** Take these letters, a "\n" being a new paragraph like the one it splits. */
    void insert(int at, const QString &text, const Look *look = nullptr);
    void insert(int at, const Words &other);
    void remove(int from, int to);
    Words mid(int from, int to) const;
    /** Which paragraph, and how far into it. */
    void find(int at, int *para, int *offset) const;
    Look lookAt(int at) const;                  // of the letter before
    void restyle(int from, int to, const std::function<void(Look &)> &f);
    void tidy();                                // neighbouring runs that look the same become one
};

// ── things on a slide ──────────────────────────────────────────────────────

struct Cell {
    Words words;
    Fill fill;
    Line side[4];                               // left, top, right, bottom
    int across = 1, down = 1;
    bool covered = false;                       // by a neighbour that is wider or taller
    Cell();
};
struct Table : QSharedData {
    QVector<float> cols, rows;
    QVector<Cell> cells;                        // row by row
    bool head = true, bands = false;
    Cell &at(int r, int c) { return cells[r * cols.size() + c]; }
    const Cell &at(int r, int c) const { return cells[r * cols.size() + c]; }
};

struct Chart : QSharedData {
    enum Kind : quint8 { Columns, Bars, Lines, Area, Pie, Ring, Scatter } kind = Columns;
    enum Stack : quint8 { Beside, Stacked, Percent } stack = Beside;
    struct Series { QString name; QVector<double> values, xs; Ink ink; };
    QStringList cats;
    QVector<Series> series;
    QString title, format;
    bool legend = true, labels = false, grid = true, smooth = false, dots = true, axis = true;
    bool upward = false;                        // Bars: the first is the lowest
    float gap = 0.6f, hole = 0.62f;
};

/** Of a shape drawn by hand, in a box of its own size. */
struct Stroke {
    enum What : quint8 { Move, To, Cubic, Close };
    struct Step { What what; float x = 0, y = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0; };
    QVector<Step> steps;
    QSizeF size{1, 1};
    bool filled = true, stroked = true;
};

struct Element {
    enum Kind : quint8 { Shape, Picture, Grid, Graph, Group } kind = Shape;
    int id = 0;
    QString name, alt, link;                    // link: as in Look
    QRectF box;                                 // before it is turned
    float angle = 0;
    bool flipH = false, flipV = false, locked = false, hidden = false;
    float opacity = 1;

    /* Its place in the layout, if it has one. What it does not say itself it
       has from there: the box too, unless `placed`. */
    QString role;                               // "title", "ctrTitle", "subTitle", "body", "pic", "dt", "ftr", "sldNum", "obj"...
    int index = 0;
    bool placed = true, filled = true, lined = true, isText = false;

    QString geom = QStringLiteral("rect");      // empty: `strokes`
    QVector<QPair<QString, double>> adj;
    QVector<Stroke> strokes;
    Fill fill;
    Line line;
    Shadow shadow;
    Words words;

    MediaP media;                               // Picture
    QRectF crop{0, 0, 1, 1};

    QSharedDataPointer<Table> table;
    QSharedDataPointer<Chart> chart;
    QVector<Element> parts;                     // Group: where they are on the slide while it is not turned

    double knob(const char *name, double otherwise) const;
    void setKnob(const char *name, double v);
    bool isLine() const { return kind == Shape && (geom == QLatin1String("line") || geom.contains(QLatin1String("onnector"))); }
    bool isHolder() const { return !role.isEmpty(); }
    bool hasText() const { return kind == Shape && !words.empty(); }
    QTransform turn() const;                    // from as it is laid out to as it is seen
    QRectF seen() const { return turn().mapRect(box); }
};

struct Transition {
    enum Kind : quint8 { Cut, Fade, Push, Morph } kind = Cut;
    quint8 from = 0;                            // Push: 0 right, 1 bottom, 2 left, 3 top
    int ms = 400;
    int after = -1;                             // goes on by itself, in ms
    bool click = true;
    bool operator==(const Transition &o) const { return kind == o.kind && from == o.from && ms == o.ms && after == o.after && click == o.click; }
};

struct Layout {
    QString name, type;                         // "title", "secHead", "obj", "twoObj", "blank"...
    bool grounded = false;                      // has a background of its own
    Fill ground;
    bool master = true;                         // shows what is on the master
    QVector<Element> elements;                  // places and decoration
};

quint64 newStamp();

/** A theme, and the layouts in it. */
struct Master : QSharedData {
    quint64 stamp = newStamp();
    QString name = QStringLiteral("Theme"), key;
    std::array<QRgb, SLOTS> colours{};
    QString headFont = QStringLiteral("Inter"), bodyFont = QStringLiteral("Inter");
    Fill ground;
    QVector<Element> elements;
    Levels title, body, other;
    QVector<Layout> layouts;
    bool dark() const { return qGray(colours[Bg1]) < qGray(colours[Tx1]); }
};

struct Slide : QSharedData {
    quint64 stamp = newStamp();                 // another one whenever anything on it changes
    quint64 uid = newStamp();                   // what "slide:<uid>" in a link means
    int master = 0, layout = 0;
    bool grounded = false, masterShown = true, hidden = false;
    Fill ground;
    QVector<Element> elements;                  // the last one is in front
    QString notes;
    Transition transition;
    int nextId = 2;
};
using SlideP = QSharedDataPointer<Slide>;
using MasterP = QSharedDataPointer<Master>;

struct State {
    QSizeF size{960, 540};
    QVector<MasterP> masters;
    QVector<SlideP> slides;
    QString title, author, subject;             // about the document
    const Master &masterOf(const Slide &s) const;
    const Layout &layoutOf(const Slide &s) const;
};

/** One slide with all that stands behind it. */
struct Scene {
    const State *state = nullptr;
    const Slide *slide = nullptr;               // may be null: a layout by itself
    const Master *master = nullptr;
    const Layout *layout = nullptr;
    int number = 1;
    Scene(const State &s, int index);
    Scene(const State &s, int masterIndex, int layoutIndex);

    QColor colour(const Ink &i, const QColor &given = Qt::black) const;
    QString font(const QString &f) const;       // resolves the theme's
    const Element *holder(const Element &e) const;          // in the layout
    const Element *masterHolder(const Element &e) const;
    Levels levels(const Element &e) const;      // all LEVELS, all that is not the words' own
    Levels levels(const Table &t, int row) const;
    /** Insets, anchor and the like, filled in from the layout. */
    Words frame(const Element &e) const;
    Fill fill(const Element &e) const;
    Line line(const Element &e) const;
    QRectF place(const Element &e) const;
    const Fill &ground() const;
};

/** What goes where another did: roles that are as good as the same. */
QString roleKind(const QString &role);
const Element *findElement(const QVector<Element> &all, int id);
Element *findElement(QVector<Element> &all, int id);
void eachElement(QVector<Element> &all, const std::function<void(Element &)> &f);
void eachElement(const QVector<Element> &all, const std::function<void(const Element &)> &f);
/** The boxes of things that follow their layout. */
void settle(const State &s, Slide &slide);
int newId(Slide &s);
/** Make its numbers its own after it was copied from elsewhere. */
void renumber(Slide &s, Element &e);
/** From one box to another, with all that is in it. */
void refit(Element &e, const QRectF &to, bool scaleText = false);
QRectF around(const QVector<Element> &all);
bool safeLink(const QString &url);

// ── DeckShapes.cpp ─────────────────────────────────────────────────────────

/** One line round something. `lit` over 0 is paler than the fill, under 0 darker. */
struct Piece { QPainterPath path; bool fill = true, stroke = true; float lit = 0; };
QVector<Piece> outline(const Element &e, const QSizeF &size);
QRectF wordsIn(const Element &e, const QSizeF &size);
bool knownShape(const QString &geom);
/** A line through these points, as a hand meant it. */
Stroke smooth(const QVector<QPointF> &points, QRectF *box);

// ── DeckThemes.cpp ─────────────────────────────────────────────────────────

struct ThemeInfo { QString key, name, about; };
QVector<ThemeInfo> themes();
MasterP makeTheme(const QString &key, const QSizeF &size);
/** A deck to begin with: one title slide. */
State begin(const QString &key, const QSizeF &size);
/** A slide with the places of its layout on it, empty. */
SlideP fromLayout(const State &s, int master, int layout);
/** Move a slide to another layout, taking along what is on it. */
void relayout(const State &s, Slide &slide, int master, int layout);
int layoutLike(const Master &m, const QString &type);

// ── DeckRead.cpp, DeckWrite.cpp ────────────────────────────────────────────

QString readPptx(const QString &path, State *out, QStringList *losses);
QString readPptx(const QByteArray &bytes, State *out);
/** Only read: what is saved is a .pptx. */
QString readOdp(const QString &path, State *out, QStringList *losses);
QString readKey(const QString &path, State *out, QStringList *losses);
QString readPpt(const QString &path, State *out, QStringList *losses);
/** `kind`: "pptx", "ppsx" (opens as a show) or "potx" (a template). */
QByteArray writePptx(const State &s, const QString &kind, QString *why);

} // namespace deck
