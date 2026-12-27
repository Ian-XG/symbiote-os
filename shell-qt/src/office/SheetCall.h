#pragma once

#include "Value.h"

#include <vector>

/* What the functions of a formula are written with; see Functions.cpp. */

struct Eval;

/** Something given to a function: a value, or a place in the book. */
struct Arg {
    Value v;
    Ref ref;
    bool isRef = false, missing = false;
};

/** A block to look things up in, whether it is written in cells or not. */
struct Area {
    World *w = nullptr;
    Arg a;
    int rows = 0, cols = 0;             // what it says it is
    int fullRows = 0, fullCols = 0;     // how far there is anything in it
    Value at(int r, int c) const;
};

struct Call {
    Eval &e;
    World &w;
    std::vector<Arg> a;
    Value bad;
    bool failed = false;

    int count() const { return int(a.size()); }
    bool has(int i) const { return i < count() && !a[size_t(i)].missing; }
    /** These note an error, which then is the answer whatever is returned. */
    double num(int i, double otherwise = 0);
    qint64 whole(int i, qint64 otherwise = 0);
    QString text(int i, const QString &otherwise = {});
    bool yes(int i, bool otherwise = false);
    Value one(int i);                   // a single value
    Area area(int i);
    Value fail(const char *why);
    Value fail(const Value &why);
    /** The numbers in the arguments from `first` on. Words written in the
        formula itself have to be numbers, those in cells are passed over;
        with `all` they are nought, and TRUE is one. */
    std::vector<double> numbers(int first, int last = -1, bool all = false);
};

struct Fn {
    const char *name;
    /** What it takes: s one value (a block makes a block of answers), a anything,
        A the same and worked out as a block, r a place. What is in brackets
        may be repeated. */
    const char *spec;
    int least, most;
    Value (*f)(Call &);
    const char *takes, *does;
    int flags = 0;
};
enum { TakesErrors = 1, Restless = 2, NoLift = 4 };

struct Eval {
    World &w;
    std::vector<std::pair<QString, Arg>> names;
    int forced = 0;

    Arg arg(const Node *n);
    /** With what is in the cells, if it is a place. */
    Value value(const Node *n);
    Value deref(const Arg &a);
    Value scalar(const Arg &a);
    Value call(const Node *n);
    Value run(const Fn &f, std::vector<Arg> &&args);
};

Value blockOf(qint64 rows, qint64 cols);       // or an error, if it is too large
Value firstOf(const Value &v);
/** False, and `*bad` says why, if it is none. */
bool toNumber(const Value &v, double *n, Value *bad);
QString toText(const Value &v);
double tidySum(const std::vector<double> &v);

using FnTable = std::vector<Fn>;
void addMaths(FnTable &t);
void addStatistics(FnTable &t);
void addWords(FnTable &t);
void addTables(FnTable &t);
void addMoney(FnTable &t);
void addNetwork(FnTable &t);
