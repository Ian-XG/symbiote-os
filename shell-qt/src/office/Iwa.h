#pragma once

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QList>
#include <QRectF>
#include <QString>
#include <QVector>

#include <memory>

#include "Zip.h"

/* What the documents of Pages, Numbers and Keynote have in common, since 2013.
 *
 * In the file there are parts packed on their own, and in those things with a
 * number, which name each other by it. A thing is a message: fields with a
 * number and a value, some of which are messages again. Nothing says what a
 * number means, so that is written here next to where it is asked for. */

struct Msg
{
    QByteArray whose;                           // so that it stays for as long as it is looked at
    const uchar *d = nullptr;
    qsizetype n = 0;

    struct Field { int id = 0, wire = 0; quint64 v = 0; const uchar *d = nullptr; qsizetype n = 0; };
    /** The next one from `i` on. False at the end, and where it makes no sense. */
    bool next(qsizetype *i, Field *f) const;

    bool there() const { return d != nullptr; }
    bool has(int id) const;
    quint64 num(int id, quint64 otherwise = 0) const;
    int whole(int id, int otherwise = 0) const;
    bool flag(int id) const { return num(id) != 0; }
    double real(int id, double otherwise = 0) const;
    QString str(int id) const;
    QByteArray bytes(int id) const;
    Msg at(int id) const;
    QVector<Msg> all(int id) const;
    QVector<double> reals(int id) const;        // of one that is repeated
    QVector<quint64> nums(int id) const;
    QStringList strs(int id) const;
    /** The number of the thing that is named there, and of all of them. */
    quint64 ref(int id) const { return at(id).num(1); }
    QVector<quint64> refs(int id) const;
};

/** How letters look, with all that the styles under it say. */
struct IwaLook
{
    bool bold = false, italic = false, strike = false;
    int under = 0, raise = 0, caps = 0;         // caps: 1 all, 2 small
    double size = 12;
    QString font;
    QColor ink, back;
    bool operator==(const IwaLook &o) const
    { return bold == o.bold && italic == o.italic && strike == o.strike && under == o.under && raise == o.raise && caps == o.caps && size == o.size && font == o.font && ink == o.ink && back == o.back; }
};
struct IwaPara
{
    QString name, key;                          // of its style: as it is read, and as programs know it
    int align = 4;                              // left, right, centre, both, as it is written
    double first = 0, left = 0, right = 0, before = 0, after = 0, spacing = 1;
    int spaced = 0;                             // how `spacing` counts: 0 is lines, and the rest points
    int outline = 0;
    bool breaks = false;                        // begins a page
    IwaLook look;
};
struct IwaRun { QString text; IwaLook look; QString link; quint64 thing = 0; };
struct IwaMark { int kind = 0, number = 0; QString sign; double left = 0, hang = 0; };      // kind: none, picture, sign, number
struct IwaBlock
{
    IwaPara p;
    QVector<IwaRun> runs;
    int level = 0;
    quint64 list = 0;
    QVector<IwaMark> marks;                     // of each level of that list
    bool marked() const { return level < marks.size() && marks[level].kind; }
    QString text() const { QString t; for (const IwaRun &r : runs) t += r.text; return t; }
};

struct IwaStroke { double width = 0; QColor ink; bool dashed = false; };
struct IwaCell
{
    enum Kind { Empty, Number, Text, Date, Bool, Time, Error } kind = Empty;
    double n = 0;                               // of a date, seconds since 2001; of a time, seconds
    QString plain;
    QVector<IwaBlock> rich;                     // and then `plain` is empty
    quint32 formula = 0;                        // that gave it, by its number in the table
    std::shared_ptr<const Msg> format;
    std::shared_ptr<const IwaPara> p;
    QColor fill;
    quint8 anchor = 0;                          // top, middle, bottom
    bool wrap = true;
    QString said() const;                       // its value in words
    QVector<IwaBlock> words() const;            // and these as they look
};
struct IwaTable
{
    QString name;
    bool named = false;
    int rows = 0, cols = 0, headRows = 0, headCols = 0, footRows = 0;
    QByteArray key;                             // what formulas elsewhere call it
    QHash<quint64, Msg> formulas;
    QHash<quint64, IwaCell> cells;              // row << 32 | column
    QVector<double> widths, heights;
    QVector<int> hiddenRows, hiddenCols;
    struct Join { int r, c, down, across; };
    QVector<Join> joins;
    struct Sides { IwaStroke at[4]; };           // left, top, right, bottom
    QHash<quint64, Sides> sides;
    IwaPara usual;
    bool keepsHead = false;                     // its first rows stay while the rest moves
    bool old = false;                           // written by a program from before 2018
    const IwaCell *at(int r, int c) const { const auto i = cells.constFind(quint64(r) << 32 | quint32(c)); return i == cells.cend() ? nullptr : &*i; }
};

double iwaDecimal(const uchar *b);

class Iwa
{
public:
    /** Returns why not, or nothing. */
    QString open(const QString &path);
    /** Whether this is one of them, by what is in it: a file, or a folder. */
    static bool is(const QString &path);

    Msg get(quint64 id) const { return m_all.value(id).in; }
    int type(quint64 id) const { return m_all.value(id).type; }
    QVector<quint64> of(int type) const;
    /** A picture or the like, by its number. */
    QByteArray data(quint64 id) const;

    /** A thing and the ones its style goes back to, the nearest one first. */
    QVector<Msg> chain(quint64 id, int super = 1) const;
    IwaLook look(quint64 style, const IwaLook &over) const;
    IwaPara para(quint64 style) const;
    QVector<IwaBlock> text(quint64 storage) const;
    /** `id`: what stands on the page, or the table itself. */
    IwaTable table(quint64 id, QString *why, bool inside = true) const;

    static QColor color(const Msg &c);
    static IwaStroke stroke(const Msg &s);
    static QString family(const QString &face, bool *bold, bool *italic);

    enum { Shape = 2011, Image = 3005, Movie = 3007, Group = 3008, Line = 3009, Table = 6000, Chart = 5021 };

private:
    void put(const QByteArray &part);
    struct Thing { int type = 0; Msg in; };
    QHash<quint64, Thing> m_all;
    QHash<quint64, QString> m_files;
    Zip m_zip;
    QString m_folder;
    qint64 m_size = 0;
};
