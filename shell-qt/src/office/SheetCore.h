#pragma once

#include "Value.h"

#include <QMap>
#include <QSet>
#include <QStringList>

#include <memory>
#include <vector>

/* A book of sheets: what is in the cells, how it looks, and what has to be
 * worked out again when something changes. Knows nothing of windows or files,
 * so that it can be tested on its own. */

struct Edge {
    enum Kind : quint8 { None, Thin, Medium, Thick, Dashed, Dotted, Double, Hair } kind = None;
    quint32 color = 0;                  // 0 is the ink of the page, else 0xffrrggbb
    bool operator==(const Edge &o) const { return kind == o.kind && color == o.color; }
};

struct Style {
    QString format, font;               // empty: General, and the font of the book
    double size = 0;                    // in points; 0 is that of the book
    bool bold = false, italic = false, strike = false, wrap = false;
    quint8 underline = 0;               // 1 single, 2 double
    quint32 ink = 0, fill = 0;          // 0 is that of the page
    Edge left, right, top, bottom;
    enum H : quint8 { General, Left, Center, Right, Fill, Justify, Across } h = General;
    enum V : quint8 { Bottom, Middle, Top } v = Bottom;
    quint8 indent = 0;
    qint16 turn = 0;                    // degrees against the clock, 255 for letters below each other
    bool operator==(const Style &o) const;
};
size_t qHash(const Style &s, size_t seed = 0);

/** A formula once, for all the cells it was filled into. */
struct Template {
    QString text;                       // as it reads at r, c
    NodeP ast;                          // null if it makes no sense here
    int r = 0, c = 0;
    QVector<Ref> refs;
    bool restless = false;              // asked again every time
    bool named = false;                 // uses a name of the book
    bool strange = false;               // uses a function that is not known here
};

struct Formula {
    std::shared_ptr<Template> t;
    enum State : quint8 { Clean, Dirty, Open } state = Clean;
    bool implicit = false;              // from a file that wants single values
    bool kept = false;                  // not understood: the value is the one it came with
    bool arrays = false;                // gives something else if it may not use blocks
    bool noScan = false, blocked = false;
    quint8 rounds = 0;
    quint32 turn = 0;
    int fixedRows = 0, fixedCols = 0;   // an array formula with a size of its own
    int rows = 1, cols = 1;             // what it fills
};

struct Cell {
    double n = 0;
    QString s;
    std::unique_ptr<Formula> f;
    int style = -1;                     // -1: that of its row or column
    quint8 kind = Value::Empty;
    bool spilt = false;                 // filled by a formula in another cell
    bool holds() const { return kind != Value::Empty || f; }
    bool blank() const { return !holds() && style < 0; }
    Value value() const;
    void set(const Value &v) { kind = quint8(v.kind); n = v.n; s = v.s; }
};

/** What somebody put into a cell, for putting it back. */
struct Content {
    enum Kind : quint8 { Empty, Number, Text, Bool, Error, Formula } kind = Empty;
    bool implicit = false;
    int style = -1;
    int fixedRows = 0, fixedCols = 0;
    double n = 0;
    QString s;
    std::shared_ptr<Value> last;        // of a formula that is not understood
    static Content of(const Value &v, int style = -1);
    static Content formula(const QString &text, int style = -1) { Content c; c.kind = Formula; c.s = text; c.style = style; return c; }
    bool operator==(const Content &o) const;
};

struct Box {
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
    bool has(int r, int c) const { return r >= r1 && r <= r2 && c >= c1 && c <= c2; }
    bool meets(const Box &o) const { return r1 <= o.r2 && o.r1 <= r2 && c1 <= o.c2 && o.c1 <= c2; }
    bool operator==(const Box &o) const { return r1 == o.r1 && c1 == o.c1 && r2 == o.r2 && c2 == o.c2; }
    int rows() const { return r2 - r1 + 1; }
    int cols() const { return c2 - c1 + 1; }
};
/** "A1:B2 D4", as files have it, and one of them. */
QList<Box> boxesOf(const QString &s);
QString boxText(const Box &b);

/** A look that depends on what is in the cell. */
struct Rule {
    QList<Box> where;
    enum Kind { Compare, Contains, NotContains, Begins, Ends, Blank, NotBlank, Errors, NoErrors,
                Top, Average, Twice, Once, Formula, Scale, Bar } kind = Compare;
    QString op;                         // of Compare, as files have it: "greaterThan"
    QStringList a;                      // formulas without "=", relative to the first cell
    int rank = 10;
    bool percent = false, bottom = false, stop = false;
    Style look;                         // of which only what is set counts
    struct Stop { QString type, value; quint32 color = 0; };
    QList<Stop> stops;                  // of Scale and Bar
};

/** What may be typed into a cell. */
struct Check {
    QList<Box> where;
    QString type, op, a, b, title, words, askTitle, ask, style;
    bool blank = true, arrow = true, warns = true, asks = false;
};

struct Filter {
    bool on = false;
    Box box;                            // with the row of headings
    struct Column {
        bool some = false, blanks = false;
        QStringList values;             // as they are shown
        QString op1, v1, op2, v2;       // "greaterThan" "5"
        bool both = true;
        int top = 0;
        bool percent = false, bottom = false;
        bool operator==(const Column &o) const { return some == o.some && blanks == o.blanks && values == o.values && op1 == o.op1 && v1 == o.v1 && op2 == o.op2 && v2 == o.v2 && both == o.both && top == o.top && percent == o.percent && bottom == o.bottom; }
    };
    QMap<int, Column> columns;          // counted from the left of the box
};

struct ChartLine { QString name, x, y; quint32 color = 0; };      // formulas, or a name as it is
struct Chart {
    int id = 0;
    enum Kind { Columns, Bars, Lines, Areas, Pie, Ring, Points } kind = Columns;
    bool stacked = false, percent = false, smooth = false, marks = false, joined = false;
    QString title, xTitle, yTitle;
    QString legend = QStringLiteral("b");       // where: r l t b, or nothing
    bool grid = true, labels = false;
    QList<ChartLine> lines;
    // From the corner of one cell to that of another, in pixels from it.
    int r1 = 1, c1 = 1, r2 = 16, c2 = 9;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

/** All of a sheet that is not cells. Copied before it is changed, for undoing. */
struct Meta {
    QString name;
    bool hidden = false, grid = true;
    quint32 tab = 0;
    double colWidth = 64, rowHeight = 20;       // pixels at 100%
    QMap<int, double> widths, heights;
    QMap<int, double> grown;                    // rows that made themselves higher
    QMap<int, int> colStyles, rowStyles;
    enum : quint8 { ByHand = 1, ByFilter = 2 };
    QMap<int, quint8> hiddenRows, hiddenCols;
    QList<Box> merges;
    int freezeRows = 0, freezeCols = 0;
    Filter filter;
    QList<Rule> rules;
    QList<Check> checks;
    QList<Chart> charts;
    QMap<quint64, QString> links;
    double zoom = 1;
    // For paper.
    bool across = false, fitWide = true, printGrid = false;
    int repeatRows = 0;
};

class SheetData
{
public:
    static constexpr int DEEP = 64;             // rows to a piece
    struct Chunk { Cell cells[DEEP]; int dirty = 0; };
    struct Column {
        std::vector<std::pair<int, std::unique_ptr<Chunk>>> chunks;
        quint32 stamp = 1;                      // counts what is written
    };
    int id = 0;
    Meta meta;
    std::vector<Column> cols;

    const Cell *at(int r, int c) const;
    Cell *at(int r, int c) { return const_cast<Cell *>(std::as_const(*this).at(r, c)); }
    Cell &make(int r, int c);
    Chunk *chunkOf(int r, int c) const;
    /** Each cell that is not wholly blank, column by column. */
    template<class F> void each(const Box &b, F f) const
    {
        const int last = qMin(b.c2, int(cols.size()) - 1);
        for (int c = qMax(0, b.c1); c <= last; ++c) {
            const auto &v = cols[size_t(c)].chunks;
            for (auto i = v.begin() + from(cols[size_t(c)], b.r1 / DEEP); i != v.end() && i->first * DEEP <= b.r2; ++i) {
                const int top = i->first * DEEP;
                const int lo = qMax(b.r1 - top, 0), hi = qMin(b.r2 - top, DEEP - 1);
                for (int k = lo; k <= hi; ++k)
                    if (Cell &x = i->second->cells[k]; !x.blank())
                        f(top + k, c, x);
            }
        }
    }
    static int from(const Column &col, int chunk);
    /** How far there is anything; without `looks`, anything but looks. */
    void used(int *rows, int *cols, bool looks = false) const;
    /** The next row in a direction where being full changes, as Ctrl+Down goes. */
    int leap(int r, int c, int dr, int dc) const;
    bool full(int r, int c) const { const Cell *x = at(r, c); return x && x->kind != Value::Empty; }
    const Box *mergeAt(int r, int c) const;
    mutable int usedRows = 0, usedCols = 0;
    mutable bool usedKnown = false;
    qint64 count = 0;                           // chunks
};
using SheetP = std::shared_ptr<SheetData>;

struct Name { QString means; int sheet = 0; bool hidden = false; };     // sheet: only there, or 0

class SheetCore : private World
{
public:
    SheetCore();
    ~SheetCore() override;

    std::vector<SheetP> sheets;
    QMap<QString, Name> names;                  // by the name in capitals after its sheet: "0 RATE"
    QMap<QString, QString> nameText;            // how it is written
    QString font = QStringLiteral("Calibri");   // what is written in where nothing else is said
    double size = 11;
    int shownSheet = 0;                         // the one it was saved with

    void clear();
    SheetP addRaw(const QString &name);
    SheetP byId(int id) const;
    int indexOf(const QString &name) const;     // -1
    /** What is wrong with a name for a sheet, or nothing. */
    QString badSheetName(const QString &name, int except = -1) const;
    QString freeSheetName(const QString &like) const;

    // ── looks ──────────────────────────────────────────────────
    int styleId(const Style &s);
    const Style &style(int id) const { return id < 0 || id >= int(m_styles.size()) ? m_styles[0] : m_styles[size_t(id)]; }
    int styleCount() const { return int(m_styles.size()); }
    /** The one that shows, whether it is the cell's, its row's or its column's. */
    int styleAt(const SheetData &s, int r, int c) const;

    // ── without undo, for reading files ────────────────────────
    void putRaw(SheetData &s, int r, int c, const Content &x);
    /** With the value it had when it was saved. */
    void putFormula(SheetData &s, int r, int c, const QString &text, const Value &last, bool implicit, int fixedRows, int fixedCols);
    void changedAll();

    // ── with undo ──────────────────────────────────────────────
    void begin(const QString &what);
    /** Works out what has changed. False if nothing was. */
    bool end();
    void put(SheetData &s, int r, int c, const Content &x);
    void setMeta(SheetData &s, const Meta &m);
    void setNames(const QMap<QString, Name> &n, const QMap<QString, QString> &text);
    /** Rows or columns put in before `at`, or taken out with a negative n. */
    bool shift(SheetData &s, bool rows, int at, int n);
    void rename(SheetData &s, const QString &name);
    void addSheet(const SheetP &s, int at);
    void removeSheet(int at);
    void moveSheet(int from, int to);
    SheetP copySheet(const SheetData &from);
    bool canUndo() const { return m_at > 0; }
    bool canRedo() const { return m_at < m_steps.size(); }
    QString undoWords() const { return canUndo() ? m_steps[m_at - 1].what : QString(); }
    QString redoWords() const { return canRedo() ? m_steps[m_at].what : QString(); }
    /** The sheet and box it was about, for going there. */
    bool undo(int *sheet, Box *box);
    bool redo(int *sheet, Box *box);
    void forgetSteps() { m_steps.clear(); m_at = 0; m_kept = 0; }
    /** Which step it is at, for knowing whether it is as it was saved. */
    quint64 stepId() const { return m_at ? m_steps[m_at - 1].id : 0; }

    // ── reading ────────────────────────────────────────────────
    Content content(const SheetData &s, int r, int c) const;
    QString formulaText(const Formula &f, int r, int c) const;
    /** As it is typed again. */
    QString typed(const SheetData &s, int r, int c) const;
    QString shown(const SheetData &s, int r, int c) const;
    /** One formula worked out as if it stood there, without being there. */
    Value ask(const QString &formula, const SheetData &s, int r, int c);
    Value ask(const Node *n, const SheetData &s, int r, int c, int downBy, int rightBy);
    NodeP parse(const QString &text, QString *why, int sheet = 0) const;
    void recalc(bool all = false);
    /** Whether a formula has filled this cell, and from where. */
    bool spillAt(const SheetData &s, int r, int c, Box *box) const;
    qint64 evaluations = 0;                     // for measuring

    /** References after rows or columns came or went; "" of `sheet` is `own`. */
    static bool move(Ref &r, bool rows, int at, int n);
    Meta moved(const SheetData &own, const SheetData &on, bool rows, int at, int n) const;
    QString movedText(const QString &f, const SheetData &own, const SheetData &on, bool rows, int at, int n) const;
    /** As if it were copied from one cell to another. */
    static QString carried(const QString &formula, int down, int right);

private:
    // World
    Value cell(const QString &sheet, int r, int c) override;
    Value block(const Ref &r) override;
    void each(const Ref &r, Visitor &v) override;
    void used(const QString &sheet, int *rows, int *cols) override;
    bool knowsSheet(const QString &sheet) override;
    int find(const Ref &, const Value &) override;
    bool known(const QString &what, Value *v) override;
    void keep(const QString &what, const Value &v) override;
    QString formulaAt(const QString &, int, int) override;
    bool spillOf(const QString &, int, int, Ref *) override;
    int sheetNumber(const QString &) override;
    int sheetCount() override { return int(sheets.size()); }
    bool rowHidden(const QString &, int, bool) override;

    struct Change { int r, c; Content before, after; };
    struct Act {
        enum Kind { Cells, Metas, Shift, Rename, Sheets, Names } kind;
        int sheet = 0;
        std::vector<Change> cells;
        Meta before, after;
        bool rows = false;
        int at = 0, n = 0;
        struct Lost { int sheet, r, c; Content before; };
        std::vector<Lost> lost;                 // formulas a deletion took something from
        QString from, to;
        std::vector<SheetP> had, has;
        QMap<QString, Name> hadNames, hasNames;
        QMap<QString, QString> hadText, hasText;
    };
    struct Step { QString what; std::vector<Act> acts; qint64 cost = 0; quint64 id = 0; };

    struct Anchor { quint64 key; int rows, cols; };

    static quint64 key(int sheet, int r, int c) { return quint64(sheet) << 34 | quint64(r) << 14 | quint64(c); }
    static void unkey(quint64 k, int *sheet, int *r, int *c) { *sheet = int(k >> 34); *r = int(k >> 14 & 0xfffff); *c = int(k & 0x3fff); }

    SheetData *named(const QString &sheet) const;       // "" is the one being worked in
    std::shared_ptr<Template> intern(const QString &text, int sheet, int r, int c);
    void setFormula(SheetData &s, int r, int c, Cell &x, const Content &y);
    void drop(SheetData &s, int r, int c, Cell &x);
    void changed(SheetData &s, int r, int c);
    void link(int sheet, int r, int c, const Template &t);
    void linkAll();
    void shiftRaw(SheetData &s, bool rows, int at, int n, std::vector<Act::Lost> *lost);
    void moveCells(SheetData &s, bool rows, int at, int n);
    void renameRaw(SheetData &s, const QString &name);
    void apply(Act &a, bool back);
    Act &act(Act::Kind k, int sheet);
    void rethinkNames();
    void reread(SheetData &s, int r, int c, Cell &x, const QString &text);
    template<class F> void eachFormula(F f) const
    {
        for (const SheetP &s : sheets)
            s->each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int r, int c, Cell &x) { if (x.f) f(*s, r, c, x); });
    }
    template<class F> void dependents(quint64 k, F f);

    // working out
    void soil(quint64 k);
    void spreadSoil(std::vector<quint64> &from);
    void mergeLinks();
    const Anchor *anchorAt(int sheet, int r, int c) const;
    bool refers(quint64 dependent, int sheet, int r, int c) const;
    void settle(quint64 k);
    void scan(const Formula &f, int sheet, int r, int c, std::vector<quint64> *out, size_t most) const;
    void finish(SheetData &s, int r, int c, Cell &x, const Value &v);
    void store(SheetData &s, int r, int c, Cell &x, Value v);
    void write(SheetData &s, int r, int c, Cell &x, const Value &v);
    Formula *formula(quint64 k, SheetData **s = nullptr, Cell **x = nullptr) const;
    void miss(quint64 k);

    std::vector<Style> m_styles;
    QHash<Style, int> m_styleIds;
    QHash<QString, std::weak_ptr<Template>> m_templates;
    int m_nextId = 1;
    std::vector<SheetData *> m_byId;            // may be null

    // Who depends on whom. Never taken from, only checked: a formula that has
    // gone is found out when it is asked.
    using Link = std::pair<quint64, quint64>;
    std::vector<Link> m_links[2], m_fresh[2];   // [0] on one cell, [1] on part of a block
    bool m_levels[10][9] = {};
    std::vector<quint64> m_restless;
    size_t m_nextDirty = 0;
    std::vector<quint64> m_changed, m_dirty;
    std::vector<Anchor> m_anchors;              // formulas that fill more than their cell
    std::vector<quint64> m_blocked;
    std::vector<quint64> m_missing;
    quint32 m_turn = 0;
    qint64 m_budget = 0;
    bool m_allDirty = false, m_working = false;
    SheetData *m_here = nullptr;

    struct Index { quint32 stamp = 0; int asked = 0; bool built = false; QHash<QString, int> words; QHash<quint64, int> numbers; };
    QHash<quint64, Index> m_index;
    QHash<QString, Value> m_known;              // only while everything is worked out once

    QList<Step> m_steps;
    qsizetype m_at = 0;
    qint64 m_kept = 0;
    quint64 m_stepIds = 0;
    Step m_open;
    int m_deep = 0;
    int m_nameTurn = 0;
    QHash<QString, int> m_sheetIds;             // by name in small letters
    void nameSheets();
};

/** A reference of a formula as it is from a cell further on. False: off the sheet. */
bool settled(Ref *q, int down, int right);
