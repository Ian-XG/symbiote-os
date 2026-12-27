#pragma once

#include "SheetCore.h"

#include <QColor>
#include <QFont>
#include <QHash>
#include <QPainter>

/** The colours of the page: always those of the theme, or of paper. */
struct Inks
{
    QColor ink, paper, muted;
    bool dark = false;
    QColor shade(double a) const { QColor c = ink; c.setAlphaF(float(a)); return c; }
    /** Mixed with the paper, for what must hide what is under it. */
    QColor over(double a) const;
};

/** Where rows or columns are, in pixels at 100%. */
class SheetAxis
{
public:
    void set(double usual, const QMap<int, double> &sizes, const QMap<int, double> &grown, const QMap<int, quint8> &hidden, int count);
    double at(int i) const;                     // where it begins
    double size(int i) const { return at(i + 1) - at(i); }
    int of(double p) const;                     // which one is there
    int next(int i, int step) const;            // the next that can be seen
    double length() const { return at(m_count); }
private:
    double m_usual = 20;
    int m_count = 0;
    std::vector<int> m_where;
    std::vector<double> m_more;                 // all differences up to and with it
};

/** Looks that depend on what is in the cells, worked out as they are needed. */
class SheetRules
{
public:
    SheetRules(SheetCore &core) : m_core(core) {}
    void forget() { m_ready.clear(); m_sheet = 0; }
    struct Over { bool any = false; Style look; QColor fill; double bar = -1; QColor barInk; };
    Over at(const SheetData &s, int r, int c, const Cell *x);
private:
    struct Ready {
        std::vector<NodeP> f;
        QList<double> marks;                    // the borders of a scale, the threshold of the ten highest, the average
        QHash<QString, int> count;
    };
    void prepare(const SheetData &s);
    bool holds(const SheetData &s, const Rule &r, Ready &q, int row, int col, const Cell *x);
    SheetCore &m_core;
    int m_sheet = 0;
    std::vector<Ready> m_ready;
};

class SheetPainter
{
public:
    SheetPainter(SheetCore &core, SheetRules &rules) : m_core(core), m_rules(rules) {}
    Inks inks;
    double zoom = 1;
    bool lines = true;                          // the thin ones between cells

    /** The cells of `box`, with the first of them at `origin`. `clip` is what may be drawn on. */
    void cells(QPainter &p, const SheetData &s, const SheetAxis &rows, const SheetAxis &cols, const Box &box, QPointF origin, const QRectF &clip, int skipR = -1, int skipC = -1);
    QFont font(const Style &s) const;
    /** How high a row wants to be for what is in it, and how wide a column. */
    double wantsHeight(const SheetData &s, int r, const SheetAxis &cols) const;
    double wantsWidth(const SheetData &s, int c, int rows = MAX_ROWS) const;
    static QColor colorOf(quint32 c, const Inks &i, const QColor &fill);
    static QString family(const QString &name);

private:
    struct Put { QRectF where, room; QString text; const Style *look; Style own; QColor ink; Qt::Alignment h; double size; };
    QString fitting(const Value &v, const Style &s, const QFont &f, double room, bool *hashes) const;
    SheetCore &m_core;
    SheetRules &m_rules;
};

/** A chart, live with what is in the cells. */
void paintChart(QPainter &p, const QRectF &where, const Chart &c, SheetCore &core, const SheetData &s, const Inks &i, double zoom, bool colours);
QString chartKindName(Chart::Kind k);
