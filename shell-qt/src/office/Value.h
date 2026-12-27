#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

/* What a cell can hold, and the arithmetic on it. The rules are those every
 * spreadsheet has shared since the first ones, as written down in ECMA-376. */
struct Value {
    enum Kind { Empty, Number, Text, Bool, Error, Array } kind = Empty;
    double n = 0;
    QString s;
    int rows = 0, cols = 0;
    std::shared_ptr<QVector<Value>> cells;      // of an Array, row by row

    static Value num(double v);
    static Value text(const QString &t) { Value v; v.kind = Text; v.s = t; return v; }
    static Value boolean(bool b) { Value v; v.kind = Bool; v.n = b; return v; }
    static Value error(const char *e) { Value v; v.kind = Error; v.s = QString::fromLatin1(e); return v; }
    static Value array(int rows, int cols);
    bool isError() const { return kind == Error; }
    Value &at(int r, int c) { return (*cells)[r * cols + c]; }
    const Value &at(int r, int c) const { return (*cells)[r * cols + c]; }
    bool operator==(const Value &o) const { return kind == o.kind && n == o.n && s == o.s; }
};

/** A cell or a block of them. -1 as an end means all there is. */
struct Ref {
    QString sheet;                              // empty: the same one
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
    bool ar1 = false, ac1 = false, ar2 = false, ac2 = false;    // with a $
    bool block = false, wholeCols = false, wholeRows = false;
};

struct Node {
    enum Op { Const, Cell, Call, Neg, Percent, Add, Sub, Mul, Div, Pow, Join, Eq, Ne, Lt, Le, Gt, Ge, Missing,
              Name, Span, Spill } op;        // LET's names, A1:INDEX(…), and A1#
    Value value;
    Ref ref;
    QString name;
    QList<std::shared_ptr<Node>> args;
};
using NodeP = std::shared_ptr<Node>;

constexpr int MAX_ROWS = 1048576, MAX_COLS = 16384;

/** Column 0 is A. */
QString columnName(int c);
int columnOf(const QString &letters);
QString refText(const Ref &r);
/** Without the "=". Null if it makes no sense, and then `why` says so. */
NodeP parseFormula(const QString &text, QString *why, const std::function<bool(const QString &, QString *)> &named = {});
/** The same formula with every reference passed through `change`. Returning
    false makes it #REF!. */
QString rewriteFormula(const QString &text, const std::function<bool(Ref &)> &change);
void eachRef(const Node *n, const std::function<void(const Ref &)> &f);

/** What a formula is written of, for showing it and for changing words in it. */
struct Piece {
    enum Kind { Number, Text, Name, Function, Reference, Operator, Open, Close, Comma, Error, Bad } kind;
    int from = 0, to = 0;
    Ref ref;
};
QList<Piece> pieces(const QString &formula);

/** What a formula may ask of the book it is in. */
struct World {
    virtual ~World() = default;
    virtual Value cell(const QString &sheet, int r, int c) = 0;
    /** All of it, but no further than anything is written. */
    virtual Value block(const Ref &r) = 0;
    struct Visitor {
        virtual ~Visitor() = default;
        virtual void at(int r, int c, Value::Kind k, double n, const QString &s) = 0;
    };
    /** What is not empty in it, column by column. */
    virtual void each(const Ref &r, Visitor &v) = 0;
    /** How far a sheet is written on. */
    virtual void used(const QString &sheet, int *rows, int *cols) = 0;
    virtual bool knowsSheet(const QString &sheet) = 0;
    /** The first row of one column that holds exactly this, -1 for none, or
        -2 if it has to be looked for. */
    virtual int find(const Ref &, const Value &) { return -2; }
    /** What was already worked out of a large range: a column that is divided by
        its own sum asks for the same sum in every row. */
    virtual bool known(const QString &, Value *) { return false; }
    virtual void keep(const QString &, const Value &) {}
    virtual QString formulaAt(const QString &, int, int) { return {}; }
    /** What the formula in a cell has filled. */
    virtual bool spillOf(const QString &, int, int, Ref *) { return false; }
    virtual int sheetNumber(const QString &) { return 1; }
    virtual int sheetCount() { return 1; }
    virtual bool rowHidden(const QString &, int, bool /*byHand*/) { return false; }

    int sheetRow = 0, sheetCol = 0;             // where the formula is
    int downBy = 0, rightBy = 0;                // and how far from where it was read
    /** One value where one is meant, as before formulas could fill many cells. */
    bool implicit = false;
    bool arrays = false;                        // set if that would have mattered
    bool stop = false;                          // set to give up: something is to be worked out first
};
Value evaluate(const Node *n, World &w);
bool knownFunction(const QString &name);
QStringList functionNames();
/** "number, digits" and what it does, in a few words. */
struct FunctionHelp { QString name, takes, does; };
FunctionHelp functionHelp(const QString &name);
/** One that has to be asked again every time, like NOW. */
bool restlessFunction(const QString &name);
/** Whether two are the same to anybody but a processor. */
bool nearly(double a, double b);
/** -1, 0 or 1: numbers before text before TRUE and FALSE. */
int compareValues(const Value &a, const Value &b);
/** A test as COUNTIF has them: ">5", "a*", "<>". */
struct Criterion {
    Node::Op op = Node::Eq;
    Value what;
    bool wild = false, blank = false;
    explicit Criterion(const Value &v = {});
    bool fits(Value::Kind k, double n, const QString &s) const;
};
/** A number inside of a text, with fifteen digits. */
QString joinedNumber(double v);

/** Days since 1899-12-30, as every file has it. */
double dateNumber(int y, int m, int d);
void fromDateNumber(double v, int *y, int *m, int *d);
/** What was typed, understood: number, date, percent, or text. `format` is the
    one it was typed in, if it says something. */
Value understand(const QString &typed, QString *format = nullptr);
/** A value as `format` shows it. */
QString show(const Value &v, const QString &format);
bool isDateFormat(const QString &format);
/** As it is typed and stored: all the digits that matter and no more. */
QString plainNumber(double v);
