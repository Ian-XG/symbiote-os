#include "DeckModel.h"

#include <QHash>

/* The outlines of the named shapes. Each is a function of its size and of a
 * few knobs, in hundred thousandths of whatever the knob is about; the names,
 * the knobs and where they start are those of ECMA-376, part 1, 20.1.9 and 10. */
namespace deck {

namespace {

constexpr double PI = 3.14159265358979323846;

struct Pen {
    const Element &e;
    double w, h, s;                             // s: the shorter side
    QVector<Piece> out;
    double knob(const char *n, double otherwise, double most = 1e9, double least = -1e9) const
    { return qBound(least, e.knob(n, otherwise), most) / 100000; }
    Piece &add(const QPainterPath &p, bool fill = true, bool stroke = true, float lit = 0)
    { out.append({p, fill, stroke, lit}); return out.last(); }
    /** Corners as parts of the whole width and height. */
    QPainterPath part(std::initializer_list<QPointF> l) const
    {
        QPainterPath p;
        bool first = true;
        for (const QPointF &q : l) {
            const QPointF at(q.x() * w, q.y() * h);
            first ? p.moveTo(at) : p.lineTo(at);
            first = false;
        }
        p.closeSubpath();
        return p;
    }
    static QPainterPath poly(const QVector<QPointF> &l, bool closed = true)
    {
        QPainterPath p;
        for (int i = 0; i < l.size(); ++i)
            i ? p.lineTo(l[i]) : p.moveTo(l[i]);
        if (closed)
            p.closeSubpath();
        return p;
    }
    QPainterPath rect() const { QPainterPath p; p.addRect(0, 0, w, h); return p; }
    QPainterPath oval() const { QPainterPath p; p.addEllipse(QRectF(0, 0, w, h)); return p; }
    /** Four corners from the top left, clockwise: rounded, or cut if under zero. */
    QPainterPath corners(double a, double b, double c, double d, bool inward = false) const
    {
        QPainterPath p;
        const auto turn = [&](QPointF from, QPointF corner, QPointF to, double r) {
            if (r <= 0 || inward) {
                p.lineTo(from);
                if (inward && r > 0) {
                    const QRectF o(corner.x() - r, corner.y() - r, 2 * r, 2 * r);
                    const double a0 = std::atan2(-(from.y() - corner.y()), from.x() - corner.x()) * 180 / PI;
                    p.arcTo(o, a0, 90);
                } else {
                    p.lineTo(to);
                }
                return;
            }
            const double k = 0.5522847498;
            p.lineTo(from);
            p.cubicTo(from + (corner - from) * k, to + (corner - to) * k, to);
        };
        const double A = std::fabs(a), B = std::fabs(b), C = std::fabs(c), D = std::fabs(d);
        p.moveTo(A, 0);
        turn({w - B, 0}, {w, 0}, {w, B}, b);
        turn({w, h - C}, {w, h}, {w - C, h}, c);
        turn({D, h}, {0, h}, {0, h - D}, d);
        turn({0, A}, {0, 0}, {A, 0}, a);
        p.closeSubpath();
        return p;
    }
    QPainterPath star(int points, double inner, double hf = 1, double vf = 1, double turn = -90) const
    {
        QVector<QPointF> l;
        const double rx = w / 2 * hf, ry = h / 2 * vf, cx = w / 2, cy = h / 2 * vf;
        for (int i = 0; i < points * 2; ++i) {
            const double a = (turn + 180.0 * i / points) * PI / 180, r = i % 2 ? inner : 1;
            l << QPointF(cx + rx * r * std::cos(a), cy + ry * r * std::sin(a));
        }
        return poly(l);
    }
    QPainterPath many(int sides, double hf = 1, double vf = 1, double turn = -90) const
    {
        QVector<QPointF> l;
        for (int i = 0; i < sides; ++i) {
            const double a = (turn + 360.0 * i / sides) * PI / 180;
            l << QPointF(w / 2 + w / 2 * hf * std::cos(a), h / 2 * vf + h / 2 * vf * std::sin(a));
        }
        return poly(l);
    }
    /** From where the eye sees an angle to where the ellipse has it. Degrees, clockwise. */
    static double param(double deg, double rx, double ry)
    {
        const double a = deg * PI / 180;
        return std::atan2(rx * std::sin(a), ry * std::cos(a)) * 180 / PI;
    }
    void arc(QPainterPath &p, const QRectF &r, double from, double to, bool move) const
    {
        const double a = param(from, r.width(), r.height());
        double b = param(to, r.width(), r.height());
        while (b <= a + 1e-6)
            b += 360;
        if (move)
            p.arcMoveTo(r, -a);
        p.arcTo(r, -a, -(b - a));
    }
    QPainterPath arrow(double shaft, double head, bool both, double notch = 0) const    // to the right, in w by h
    {
        const double y1 = h / 2 - h * shaft / 2, y2 = h - y1;
        QVector<QPointF> l;
        if (both)
            l << QPointF(0, h / 2) << QPointF(head, 0) << QPointF(head, y1);
        else
            l << QPointF(0, y1);
        l << QPointF(w - head, y1) << QPointF(w - head, 0) << QPointF(w, h / 2) << QPointF(w - head, h) << QPointF(w - head, y2);
        if (both)
            l << QPointF(head, y2) << QPointF(head, h);
        else
            l << QPointF(0, y2);
        if (notch > 0)
            l << QPointF(notch, h / 2);
        return poly(l);
    }
};

/** The same drawing standing up: drawn w for h, then turned. */
QVector<Piece> turned(const QVector<Piece> &in, double w, double h, int quarter)
{
    QTransform t;
    if (quarter == 1)      t = QTransform(0, 1, -1, 0, w, 0);
    else if (quarter == 2) t = QTransform(-1, 0, 0, -1, w, h);
    else                   t = QTransform(0, -1, 1, 0, 0, h);
    QVector<Piece> out = in;
    for (Piece &p : out)
        p.path = t.map(p.path);
    return out;
}

using Draw = void (*)(Pen &);

void drawCloud(Pen &p)
{
    static const double puffs[][4] = {{.09, .33, .30, .42}, {.24, .08, .30, .40}, {.44, .02, .26, .36}, {.62, .04, .28, .38},
                                      {.70, .26, .28, .40}, {.62, .48, .30, .40}, {.36, .55, .34, .42}, {.12, .48, .32, .38}, {.02, .38, .26, .30}};
    QPainterPath all;
    all.addRect(.22 * p.w, .22 * p.h, .56 * p.w, .52 * p.h);
    for (const auto &q : puffs) {
        QPainterPath one;
        one.addEllipse(QRectF(q[0] * p.w, q[1] * p.h, q[2] * p.w, q[3] * p.h));
        all = all.united(one);
    }
    p.add(all.simplified());
}

/** A bubble with a tail to wherever the first two knobs say. */
QPainterPath bubble(const Pen &p, QPainterPath body)
{
    const double x = p.w / 2 + p.w * p.knob("adj1", -20833), y = p.h / 2 + p.h * p.knob("adj2", 62500);
    const double cx = p.w / 2, cy = p.h / 2, dx = x - cx, dy = y - cy;
    const bool upright = std::fabs(dy) * p.w >= std::fabs(dx) * p.h;
    QPainterPath tail;
    if (upright) {
        const double at = dx < 0 ? p.w * .29 : p.w * .71, half = p.w * .125, edge = dy < 0 ? p.h * .1 : p.h * .9;
        tail = Pen::poly({{at - half, edge}, {x, y}, {at + half, edge}});
    } else {
        const double at = dy < 0 ? p.h * .29 : p.h * .71, half = p.h * .125, edge = dx < 0 ? p.w * .1 : p.w * .9;
        tail = Pen::poly({{edge, at - half}, {x, y}, {edge, at + half}});
    }
    return body.contains(QPointF(x, y)) ? body : body.united(tail);
}

void drawConnector(Pen &p, int bends, bool curved)
{
    QPainterPath q;
    q.moveTo(0, 0);
    const double x1 = p.w * p.knob("adj1", 50000), y2 = p.h * p.knob("adj2", 50000), x3 = p.w * p.knob("adj3", 50000);
    QVector<QPointF> l{{0, 0}};
    if (bends == 2)      l << QPointF(p.w, 0);
    else if (bends == 3) l << QPointF(x1, 0) << QPointF(x1, p.h);
    else if (bends == 4) l << QPointF(x1, 0) << QPointF(x1, y2) << QPointF(p.w, y2);
    else                 l << QPointF(x1, 0) << QPointF(x1, y2) << QPointF(x3, y2) << QPointF(x3, p.h);
    l << QPointF(p.w, p.h);
    if (!curved) {
        p.add(Pen::poly(l, false), false);
        return;
    }
    // Through the middles of its legs, each corner pulling at it.
    for (int i = 1; i + 1 < l.size(); ++i) {
        const QPointF to = i + 2 == l.size() ? l.last() : (l[i] + l[i + 1]) / 2, from = q.currentPosition();
        q.cubicTo(from + (l[i] - from) * .62, to + (l[i] - to) * .62, to);
    }
    p.add(q, false);
}

const QHash<QString, Draw> &shapes()
{
    static const QHash<QString, Draw> all = {
        {"rect", [](Pen &p) { p.add(p.rect()); }},
        {"ellipse", [](Pen &p) { p.add(p.oval()); }},
        {"line", [](Pen &p) { p.add(Pen::poly({{0, 0}, {p.w, p.h}}, false), false); }},
        {"straightConnector1", [](Pen &p) { p.add(Pen::poly({{0, 0}, {p.w, p.h}}, false), false); }},
        {"bentConnector2", [](Pen &p) { drawConnector(p, 2, false); }}, {"bentConnector3", [](Pen &p) { drawConnector(p, 3, false); }},
        {"bentConnector4", [](Pen &p) { drawConnector(p, 4, false); }}, {"bentConnector5", [](Pen &p) { drawConnector(p, 5, false); }},
        {"curvedConnector2", [](Pen &p) { drawConnector(p, 2, true); }}, {"curvedConnector3", [](Pen &p) { drawConnector(p, 3, true); }},
        {"curvedConnector4", [](Pen &p) { drawConnector(p, 4, true); }}, {"curvedConnector5", [](Pen &p) { drawConnector(p, 5, true); }},

        {"roundRect", [](Pen &p) { const double r = p.s * p.knob("adj", 16667, 50000, 0); p.add(p.corners(r, r, r, r)); }},
        {"round1Rect", [](Pen &p) { p.add(p.corners(0, p.s * p.knob("adj", 16667, 50000, 0), 0, 0)); }},
        {"round2SameRect", [](Pen &p) { const double a = p.s * p.knob("adj1", 16667, 50000, 0), b = p.s * p.knob("adj2", 0, 50000, 0); p.add(p.corners(a, a, b, b)); }},
        {"round2DiagRect", [](Pen &p) { const double a = p.s * p.knob("adj1", 16667, 50000, 0), b = p.s * p.knob("adj2", 0, 50000, 0); p.add(p.corners(a, b, a, b)); }},
        {"snip1Rect", [](Pen &p) { p.add(p.corners(0, -p.s * p.knob("adj", 16667, 50000, 0), 0, 0)); }},
        {"snip2SameRect", [](Pen &p) { const double a = -p.s * p.knob("adj1", 16667, 50000, 0), b = -p.s * p.knob("adj2", 0, 50000, 0); p.add(p.corners(a, a, b, b)); }},
        {"snip2DiagRect", [](Pen &p) { const double a = -p.s * p.knob("adj1", 0, 50000, 0), b = -p.s * p.knob("adj2", 16667, 50000, 0); p.add(p.corners(a, b, a, b)); }},
        {"snipRoundRect", [](Pen &p) { p.add(p.corners(p.s * p.knob("adj1", 16667, 50000, 0), -p.s * p.knob("adj2", 16667, 50000, 0), 0, 0)); }},
        {"plaque", [](Pen &p) { const double r = p.s * p.knob("adj", 16667, 50000, 0); p.add(p.corners(r, r, r, r, true)); }},

        {"triangle", [](Pen &p) { const double x = p.knob("adj", 50000, 100000, 0); p.add(p.part({{x, 0}, {1, 1}, {0, 1}})); }},
        {"rtTriangle", [](Pen &p) { p.add(p.part({{0, 0}, {1, 1}, {0, 1}})); }},
        {"diamond", [](Pen &p) { p.add(p.part({{.5, 0}, {1, .5}, {.5, 1}, {0, .5}})); }},
        {"parallelogram", [](Pen &p) { const double d = qMin(p.s * p.knob("adj", 25000, 1e9, 0), p.w); p.add(Pen::poly({{d, 0}, {p.w, 0}, {p.w - d, p.h}, {0, p.h}})); }},
        {"trapezoid", [](Pen &p) { const double d = qMin(p.s * p.knob("adj", 25000, 1e9, 0), p.w / 2); p.add(Pen::poly({{d, 0}, {p.w - d, 0}, {p.w, p.h}, {0, p.h}})); }},
        {"pentagon", [](Pen &p) { p.add(p.many(5, p.knob("hf", 105146), p.knob("vf", 110557))); }},
        {"hexagon", [](Pen &p) { const double d = qMin(p.s * p.knob("adj", 25000, 1e9, 0), p.w / 2), y = p.h / 2 * (1 - qMin(1., p.knob("vf", 115470) * std::sin(PI / 3)));
                                 p.add(Pen::poly({{0, p.h / 2}, {d, y}, {p.w - d, y}, {p.w, p.h / 2}, {p.w - d, p.h - y}, {d, p.h - y}})); }},
        {"heptagon", [](Pen &p) { p.add(p.many(7, p.knob("hf", 102572), p.knob("vf", 105210))); }},
        {"octagon", [](Pen &p) { const double d = -p.s * p.knob("adj", 29289, 50000, 0); p.add(p.corners(d, d, d, d)); }},
        {"decagon", [](Pen &p) { p.add(p.many(10, 1, 1.05146, 0).translated(0, -p.h * .02573)); }},
        {"dodecagon", [](Pen &p) { p.add(p.many(12, 1.0353, 1.0353, 15).translated(0, -p.h * .0176)); }},

        {"star4", [](Pen &p) { p.add(p.star(4, p.knob("adj", 12500, 50000, 0) * 2)); }},
        {"star5", [](Pen &p) { p.add(p.star(5, p.knob("adj", 19098, 50000, 0) * 2, p.knob("hf", 105146), p.knob("vf", 110557))); }},
        {"star6", [](Pen &p) { p.add(p.star(6, p.knob("adj", 28868, 50000, 0) * 2, p.knob("hf", 115470))); }},
        {"star7", [](Pen &p) { p.add(p.star(7, p.knob("adj", 34601, 50000, 0) * 2, p.knob("hf", 102572), p.knob("vf", 105210))); }},
        {"star8", [](Pen &p) { p.add(p.star(8, p.knob("adj", 37500, 50000, 0) * 2)); }},
        {"star10", [](Pen &p) { p.add(p.star(10, p.knob("adj", 42533, 50000, 0) * 2, p.knob("hf", 105146))); }},
        {"star12", [](Pen &p) { p.add(p.star(12, p.knob("adj", 37500, 50000, 0) * 2)); }},
        {"star16", [](Pen &p) { p.add(p.star(16, p.knob("adj", 37500, 50000, 0) * 2)); }},
        {"star24", [](Pen &p) { p.add(p.star(24, p.knob("adj", 37500, 50000, 0) * 2)); }},
        {"star32", [](Pen &p) { p.add(p.star(32, p.knob("adj", 37500, 50000, 0) * 2)); }},
        {"irregularSeal1", [](Pen &p) { p.add(p.star(12, .62)); }},
        {"irregularSeal2", [](Pen &p) { p.add(p.star(14, .66, 1, 1, -80)); }},

        {"homePlate", [](Pen &p) { const double d = qMin(p.s * p.knob("adj", 50000, 1e9, 0), p.w); p.add(Pen::poly({{0, 0}, {p.w - d, 0}, {p.w, p.h / 2}, {p.w - d, p.h}, {0, p.h}})); }},
        {"chevron", [](Pen &p) { const double d = qMin(p.s * p.knob("adj", 50000, 1e9, 0), p.w); p.add(Pen::poly({{0, 0}, {p.w - d, 0}, {p.w, p.h / 2}, {p.w - d, p.h}, {0, p.h}, {d, p.h / 2}})); }},
        {"rightArrow", [](Pen &p) { p.add(p.arrow(p.knob("adj1", 50000, 100000, 0), qMin(p.w, p.s * p.knob("adj2", 50000, 1e9, 0)), false)); }},
        {"leftRightArrow", [](Pen &p) { p.add(p.arrow(p.knob("adj1", 50000, 100000, 0), qMin(p.w / 2, p.s * p.knob("adj2", 50000, 1e9, 0)), true)); }},
        {"notchedRightArrow", [](Pen &p) { const double a = p.knob("adj1", 50000, 100000, 0), d = qMin(p.w, p.s * p.knob("adj2", 50000, 1e9, 0)); p.add(p.arrow(a, d, false, a * d)); }},
        {"stripedRightArrow", [](Pen &p) {
             const double a = p.knob("adj1", 50000, 100000, 0), d = qMin(p.w * .84, p.s * p.knob("adj2", 50000, 1e9, 0)), y = p.h * (1 - a) / 2, u = p.s / 32;
             QPainterPath q = Pen::poly({{u * 5, y}, {p.w - d, y}, {p.w - d, 0}, {p.w, p.h / 2}, {p.w - d, p.h}, {p.w - d, p.h - y}, {u * 5, p.h - y}});
             q.addRect(0, y, u, p.h - 2 * y);
             q.addRect(u * 2, y, u * 2, p.h - 2 * y);
             p.add(q); }},
        {"quadArrow", [](Pen &p) {
             const double a = p.s * p.knob("adj1", 22500, 100000, 0) / 2, b = p.s * p.knob("adj2", 22500, 50000, 0), c = p.s * p.knob("adj3", 22500, 50000, 0), x = p.w / 2, y = p.h / 2;
             p.add(Pen::poly({{0, y}, {c, y - b}, {c, y - a}, {x - a, y - a}, {x - a, c}, {x - b, c}, {x, 0}, {x + b, c}, {x + a, c}, {x + a, y - a}, {p.w - c, y - a}, {p.w - c, y - b},
                              {p.w, y}, {p.w - c, y + b}, {p.w - c, y + a}, {x + a, y + a}, {x + a, p.h - c}, {x + b, p.h - c}, {x, p.h}, {x - b, p.h - c}, {x - a, p.h - c}, {x - a, y + a}, {c, y + a}, {c, y + b}})); }},
        {"bentUpArrow", [](Pen &p) {
             const double a = p.s * p.knob("adj1", 25000, 100000, 0), b = p.s * p.knob("adj2", 25000, 50000, 0), c = p.s * p.knob("adj3", 25000, 50000, 0), x = p.w - b;
             p.add(Pen::poly({{0, p.h - a}, {x - a / 2, p.h - a}, {x - a / 2, c}, {p.w - 2 * b, c}, {x, 0}, {p.w, c}, {x + a / 2, c}, {x + a / 2, p.h}, {0, p.h}})); }},
        {"bentArrow", [](Pen &p) {
             const double a = p.s * p.knob("adj1", 25000, 100000, 0), b = p.s * p.knob("adj2", 25000, 50000, 0), c = p.s * p.knob("adj3", 25000, 50000, 0), r = p.s * p.knob("adj4", 43750, 100000, 0), y = b - a / 2;
             QPainterPath q;
             q.moveTo(0, p.h);
             q.lineTo(0, y + r);
             q.quadTo(0, y, r, y);
             q.lineTo(p.w - c, y);
             q.lineTo(p.w - c, 0);
             q.lineTo(p.w, b);
             q.lineTo(p.w - c, 2 * b);
             q.lineTo(p.w - c, y + a);
             const double in = qMax(0., r - a);
             q.lineTo(a + in, y + a);
             q.quadTo(a, y + a, a, y + a + in);
             q.lineTo(a, p.h);
             q.closeSubpath();
             p.add(q); }},

        {"donut", [](Pen &p) { const double d = p.s * p.knob("adj", 25000, 50000, 0); QPainterPath q = p.oval(); q.addEllipse(QRectF(d, d, p.w - 2 * d, p.h - 2 * d)); p.add(q); }},
        {"noSmoking", [](Pen &p) {
             const double d = p.s * p.knob("adj", 18750, 50000, 0);
             QPainterPath in, bar;
             in.addEllipse(QRectF(d, d, p.w - 2 * d, p.h - 2 * d));
             QTransform t;
             t.translate(p.w / 2, p.h / 2);
             t.rotate(std::atan2(p.h, p.w) * 180 / PI);
             bar.addRect(QRectF(-p.w - p.h, -d / 2, 2 * (p.w + p.h), d));
             p.add(p.oval().subtracted(in.subtracted(t.map(bar)))); }},
        {"blockArc", [](Pen &p) {
             const double a = p.e.knob("adj1", 10800000) / 60000, b = p.e.knob("adj2", 0) / 60000, d = p.s * p.knob("adj3", 25000, 50000, 0);
             QPainterPath q, in;
             p.arc(q, QRectF(0, 0, p.w, p.h), a, b, true);
             in.moveTo(0, 0);
             p.arc(in, QRectF(d, d, p.w - 2 * d, p.h - 2 * d), a, b, true);
             q.connectPath(in.toReversed());
             q.closeSubpath();
             p.add(q); }},
        {"pie", [](Pen &p) { QPainterPath q; q.moveTo(p.w / 2, p.h / 2); p.arc(q, QRectF(0, 0, p.w, p.h), p.e.knob("adj1", 0) / 60000, p.e.knob("adj2", 16200000) / 60000, false); q.closeSubpath(); p.add(q); }},
        {"chord", [](Pen &p) { QPainterPath q; p.arc(q, QRectF(0, 0, p.w, p.h), p.e.knob("adj1", 2700000) / 60000, p.e.knob("adj2", 16200000) / 60000, true); q.closeSubpath(); p.add(q); }},
        {"arc", [](Pen &p) {
             QPainterPath line, fill;
             const double a = p.e.knob("adj1", 16200000) / 60000, b = p.e.knob("adj2", 0) / 60000;
             fill.moveTo(p.w / 2, p.h / 2);
             p.arc(fill, QRectF(0, 0, p.w, p.h), a, b, false);
             fill.closeSubpath();
             p.arc(line, QRectF(0, 0, p.w, p.h), a, b, true);
             p.add(fill, true, false);
             p.add(line, false, true); }},
        {"teardrop", [](Pen &p) {
             const double k = p.knob("adj", 100000, 200000, 0), x = p.w / 2 * (1 + k), y = p.h / 2 * (1 - k);
             QPainterPath q;
             q.moveTo(p.w, p.h / 2);
             q.arcTo(QRectF(0, 0, p.w, p.h), 0, -270);
             q.quadTo((p.w / 2 + x) / 2, 0, x, y);
             q.quadTo(p.w, (p.h / 2 + y) / 2, p.w, p.h / 2);
             p.add(q); }},

        {"frame", [](Pen &p) { const double d = p.s * p.knob("adj1", 12500, 50000, 0); QPainterPath q = p.rect(); q.addRect(d, d, p.w - 2 * d, p.h - 2 * d); p.add(q); }},
        {"halfFrame", [](Pen &p) { const double a = p.s * p.knob("adj1", 33333, 1e6, 0), b = p.s * p.knob("adj2", 33333, 1e6, 0); p.add(Pen::poly({{0, 0}, {p.w, 0}, {p.w - a * p.w / p.h, a}, {b, a}, {b, p.h - b * p.h / p.w}, {0, p.h}})); }},
        {"corner", [](Pen &p) { const double a = p.s * p.knob("adj1", 50000, 1e6, 0), b = p.s * p.knob("adj2", 50000, 1e6, 0); p.add(Pen::poly({{0, 0}, {b, 0}, {b, p.h - a}, {p.w, p.h - a}, {p.w, p.h}, {0, p.h}})); }},
        {"diagStripe", [](Pen &p) { const double a = p.knob("adj", 50000, 100000, 0); p.add(p.part({{0, a}, {a, 0}, {1, 0}, {0, 1}})); }},
        {"plus", [](Pen &p) { const double d = p.s * p.knob("adj", 25000, 50000, 0), W = p.w, H = p.h; p.add(Pen::poly({{d, 0}, {W - d, 0}, {W - d, d}, {W, d}, {W, H - d}, {W - d, H - d}, {W - d, H}, {d, H}, {d, H - d}, {0, H - d}, {0, d}, {d, d}})); }},
        {"mathPlus", [](Pen &p) { const double t = p.s * p.knob("adj1", 23520, 73490, 0) / 2, x = p.w / 2, y = p.h / 2, a = p.w * .36745, b = p.h * .36745;
                                  p.add(Pen::poly({{x - t, y - b}, {x + t, y - b}, {x + t, y - t}, {x + a, y - t}, {x + a, y + t}, {x + t, y + t}, {x + t, y + b}, {x - t, y + b}, {x - t, y + t}, {x - a, y + t}, {x - a, y - t}, {x - t, y - t}})); }},
        {"mathMinus", [](Pen &p) { const double t = p.h * p.knob("adj1", 23520, 100000, 0) / 2, a = p.w * .36745; QPainterPath q; q.addRect(p.w / 2 - a, p.h / 2 - t, 2 * a, 2 * t); p.add(q); }},
        {"mathEqual", [](Pen &p) { const double t = p.h * p.knob("adj1", 23520, 36745, 0), g = p.h * p.knob("adj2", 11760, 50000, 0) / 2, a = p.w * .36745; QPainterPath q; q.addRect(p.w / 2 - a, p.h / 2 - g - t, 2 * a, t); q.addRect(p.w / 2 - a, p.h / 2 + g, 2 * a, t); p.add(q); }},
        {"mathMultiply", [](Pen &p) {
             const double t = p.s * p.knob("adj1", 23520, 51965, 0) / 2, r = p.s * .36;
             QPainterPath a;
             a.addRect(-r * 1.3, -t, 2.6 * r, 2 * t);
             a.addRect(-t, -r * 1.3, 2 * t, 2.6 * r);
             QTransform m;
             m.translate(p.w / 2, p.h / 2);
             m.rotate(45);
             p.add(m.map(a.simplified())); }},
        {"mathDivide", [](Pen &p) {
             const double t = p.h * p.knob("adj1", 23520, 36745, 0) / 2, r = p.h * p.knob("adj3", 11760, 36745, 0), a = p.w * .36745, g = p.h * p.knob("adj2", 5880, 36745, 0);
             QPainterPath q;
             q.addRect(p.w / 2 - a, p.h / 2 - t, 2 * a, 2 * t);
             q.addEllipse(QPointF(p.w / 2, p.h / 2 - t - g - r), r, r);
             q.addEllipse(QPointF(p.w / 2, p.h / 2 + t + g + r), r, r);
             p.add(q); }},

        {"can", [](Pen &p) {
             const double d = p.s * p.knob("adj", 25000, 50000, 0);
             QPainterPath body, lid;
             body.moveTo(0, d / 2);
             body.lineTo(0, p.h - d / 2);
             body.arcTo(QRectF(0, p.h - d, p.w, d), 180, 180);
             body.lineTo(p.w, d / 2);
             body.arcTo(QRectF(0, 0, p.w, d), 0, -180);
             lid.addEllipse(QRectF(0, 0, p.w, d));
             p.add(body);
             p.add(lid, true, true, .4f); }},
        {"cube", [](Pen &p) {
             const double d = p.s * p.knob("adj", 25000, 100000, 0), W = p.w, H = p.h;
             p.add(Pen::poly({{0, d}, {W - d, d}, {W - d, H}, {0, H}}));
             p.add(Pen::poly({{0, d}, {d, 0}, {W, 0}, {W - d, d}}), true, true, .2f);
             p.add(Pen::poly({{W - d, d}, {W, 0}, {W, H - d}, {W - d, H}}), true, true, -.2f); }},
        {"bevel", [](Pen &p) {
             const double d = p.s * p.knob("adj", 12500, 50000, 0), W = p.w, H = p.h;
             QPainterPath in;
             in.addRect(d, d, W - 2 * d, H - 2 * d);
             p.add(in);
             p.add(Pen::poly({{0, 0}, {W, 0}, {W - d, d}, {d, d}}), true, true, .2f);
             p.add(Pen::poly({{0, 0}, {d, d}, {d, H - d}, {0, H}}), true, true, .4f);
             p.add(Pen::poly({{0, H}, {d, H - d}, {W - d, H - d}, {W, H}}), true, true, -.2f);
             p.add(Pen::poly({{W, 0}, {W, H}, {W - d, H - d}, {W - d, d}}), true, true, -.4f); }},
        {"foldedCorner", [](Pen &p) {
             const double d = p.s * p.knob("adj", 16667, 50000, 0), W = p.w, H = p.h;
             p.add(Pen::poly({{0, 0}, {W, 0}, {W, H - d}, {W - d, H}, {0, H}}));
             p.add(Pen::poly({{W - d, H}, {W - d * .8, H - d * .8}, {W, H - d}}), true, true, -.2f); }},
        {"heart", [](Pen &p) {
             QPainterPath q;
             q.moveTo(p.w / 2, p.h * .25);
             q.cubicTo(p.w * .708, -p.h / 3, p.w * 1.521, p.h * .25, p.w / 2, p.h);
             q.cubicTo(-p.w * .521, p.h * .25, p.w * .292, -p.h / 3, p.w / 2, p.h * .25);
             p.add(q); }},
        {"lightningBolt", [](Pen &p) { p.add(p.part({{.392, 0}, {.595, .281}, {.513, .312}, {.768, .551}, {.68, .587}, {1, 1}, {.463, .687}, {.567, .644}, {.232, .455}, {.351, .389}, {0, .18}})); }},
        {"sun", [](Pen &p) {
             const double r = .5 - p.knob("adj", 25000, 46875, 12500);
             QPainterPath q;
             q.addEllipse(QRectF((.5 - r) * p.w, (.5 - r) * p.h, 2 * r * p.w, 2 * r * p.h));
             for (int i = 0; i < 8; ++i) {
                 const double a = i * PI / 4, b = .13, o = r + .09;
                 const auto at = [&](double A, double R) { return QPointF(p.w * (.5 + R * std::cos(A)), p.h * (.5 + R * std::sin(A))); };
                 q.addPath(Pen::poly({at(a, .5), at(a - b * .5 / o, o), at(a + b * .5 / o, o)}));
             }
             p.add(q); }},
        {"moon", [](Pen &p) {
             const double x = p.w * p.knob("adj", 50000, 87500, 0);
             QPainterPath q;
             q.moveTo(p.w, 0);
             q.arcTo(QRectF(0, 0, 2 * p.w, p.h), 90, 180);
             q.arcTo(QRectF(x, 0, 2 * (p.w - x), p.h), 270, -180);
             p.add(q); }},
        {"cloud", drawCloud},
        {"smileyFace", [](Pen &p) {
             p.add(p.oval());
             QPainterPath eyes, mouth;
             eyes.addEllipse(QPointF(p.w * .34, p.h * .36), p.w * .052, p.h * .052);
             eyes.addEllipse(QPointF(p.w * .66, p.h * .36), p.w * .052, p.h * .052);
             const double y = p.h * .767, d = p.h * p.knob("adj", 4653, 4653, -4653) * 2;
             mouth.moveTo(p.w * .23, y - d / 2);
             mouth.quadTo(p.w / 2, y + d * 1.5, p.w * .77, y - d / 2);
             p.add(eyes, true, true, -.2f);
             p.add(mouth, false, true); }},

        {"leftBracket", [](Pen &p) { const double r = p.s * p.knob("adj", 8333, 50000, 0) * 1.; QPainterPath q; q.moveTo(p.w, 0); q.arcTo(QRectF(0, 0, 2 * p.w, 2 * r), 90, 90); q.lineTo(0, p.h - r); q.arcTo(QRectF(0, p.h - 2 * r, 2 * p.w, 2 * r), 180, 90); p.add(q); }},
        {"rightBracket", [](Pen &p) { const double r = p.s * p.knob("adj", 8333, 50000, 0); QPainterPath q; q.moveTo(0, 0); q.arcTo(QRectF(-p.w, 0, 2 * p.w, 2 * r), 90, -90); q.lineTo(p.w, p.h - r); q.arcTo(QRectF(-p.w, p.h - 2 * r, 2 * p.w, 2 * r), 0, -90); p.add(q); }},
        {"leftBrace", [](Pen &p) {
             const double y = p.h * p.knob("adj2", 50000, 100000, 0), r = qMin(p.s * p.knob("adj1", 8333, 1e6, 0), qMin(y, p.h - y) / 2), x = p.w / 2;
             QPainterPath q;
             q.moveTo(p.w, 0);
             q.quadTo(x, 0, x, r); q.lineTo(x, y - r); q.quadTo(x, y, 0, y); q.quadTo(x, y, x, y + r); q.lineTo(x, p.h - r); q.quadTo(x, p.h, p.w, p.h);
             p.add(q, false); }},
        {"rightBrace", [](Pen &p) {
             const double y = p.h * p.knob("adj2", 50000, 100000, 0), r = qMin(p.s * p.knob("adj1", 8333, 1e6, 0), qMin(y, p.h - y) / 2), x = p.w / 2;
             QPainterPath q;
             q.moveTo(0, 0);
             q.quadTo(x, 0, x, r); q.lineTo(x, y - r); q.quadTo(x, y, p.w, y); q.quadTo(x, y, x, y + r); q.lineTo(x, p.h - r); q.quadTo(x, p.h, 0, p.h);
             p.add(q, false); }},
        {"bracketPair", [](Pen &p) {
             const double r = p.s * p.knob("adj", 16667, 50000, 0);
             p.add(p.corners(r, r, r, r), true, false);
             QPainterPath q;
             q.moveTo(r, 0); q.quadTo(0, 0, 0, r); q.lineTo(0, p.h - r); q.quadTo(0, p.h, r, p.h);
             q.moveTo(p.w - r, 0); q.quadTo(p.w, 0, p.w, r); q.lineTo(p.w, p.h - r); q.quadTo(p.w, p.h, p.w - r, p.h);
             p.add(q, false); }},
        {"bracePair", [](Pen &p) {
             const double r = p.s * p.knob("adj", 8333, 25000, 0), y = p.h / 2;
             QPainterPath q;
             q.moveTo(2 * r, 0); q.quadTo(r, 0, r, r); q.lineTo(r, y - r); q.quadTo(r, y, 0, y); q.quadTo(r, y, r, y + r); q.lineTo(r, p.h - r); q.quadTo(r, p.h, 2 * r, p.h);
             const double W = p.w;
             q.moveTo(W - 2 * r, 0); q.quadTo(W - r, 0, W - r, r); q.lineTo(W - r, y - r); q.quadTo(W - r, y, W, y); q.quadTo(W - r, y, W - r, y + r); q.lineTo(W - r, p.h - r); q.quadTo(W - r, p.h, W - 2 * r, p.h);
             p.add(q, false); }},

        {"wedgeRectCallout", [](Pen &p) { p.add(bubble(p, p.rect())); }},
        {"wedgeRoundRectCallout", [](Pen &p) { const double r = p.s * p.knob("adj3", 16667, 50000, 0); p.add(bubble(p, p.corners(r, r, r, r))); }},
        {"wedgeEllipseCallout", [](Pen &p) { p.add(bubble(p, p.oval())); }},
        {"cloudCallout", [](Pen &p) {
             drawCloud(p);
             const QPointF c(p.w / 2, p.h / 2), t(p.w * (.5 + p.knob("adj1", -20833)), p.h * (.5 + p.knob("adj2", 62500)));
             for (int i = 0; i < 3; ++i) {
                 QPainterPath q;
                 const double r = p.s * (.028 + .022 * (2 - i));
                 q.addEllipse(c + (t - c) * (.78 + .11 * i), r, r);
                 p.add(q);
             } }},
        {"borderCallout1", [](Pen &p) {
             p.add(p.rect());
             p.add(Pen::poly({{p.w * p.knob("adj2", -8333), p.h * p.knob("adj1", 18750)}, {p.w * p.knob("adj4", -38333), p.h * p.knob("adj3", 112500)}}, false), false); }},

        {"flowChartProcess", [](Pen &p) { p.add(p.rect()); }},
        {"flowChartAlternateProcess", [](Pen &p) { const double r = p.s * .16667; p.add(p.corners(r, r, r, r)); }},
        {"flowChartDecision", [](Pen &p) { p.add(p.part({{.5, 0}, {1, .5}, {.5, 1}, {0, .5}})); }},
        {"flowChartInputOutput", [](Pen &p) { p.add(p.part({{.2, 0}, {1, 0}, {.8, 1}, {0, 1}})); }},
        {"flowChartPredefinedProcess", [](Pen &p) { p.add(p.rect()); QPainterPath q; q.moveTo(p.w / 8, 0); q.lineTo(p.w / 8, p.h); q.moveTo(p.w * .875, 0); q.lineTo(p.w * .875, p.h); p.add(q, false); }},
        {"flowChartInternalStorage", [](Pen &p) { p.add(p.rect()); QPainterPath q; q.moveTo(p.w / 8, 0); q.lineTo(p.w / 8, p.h); q.moveTo(0, p.h / 8); q.lineTo(p.w, p.h / 8); p.add(q, false); }},
        {"flowChartDocument", [](Pen &p) { QPainterPath q; q.moveTo(0, 0); q.lineTo(p.w, 0); q.lineTo(p.w, p.h * .8); q.cubicTo(p.w / 2, p.h * .8, p.w / 2, p.h * 1.1, 0, p.h * .934); q.closeSubpath(); p.add(q); }},
        {"flowChartMultidocument", [](Pen &p) {
             for (int i = 2; i >= 0; --i) {
                 const double x = p.w * .07 * i, y = p.h * .08 * (2 - i), W = p.w * .86, H = p.h * .84;
                 QPainterPath q;
                 q.moveTo(x, y); q.lineTo(x + W, y); q.lineTo(x + W, y + H * .8); q.cubicTo(x + W / 2, y + H * .8, x + W / 2, y + H * 1.1, x, y + H * .934); q.closeSubpath();
                 p.add(q);
             } }},
        {"flowChartTerminator", [](Pen &p) { const double r = p.s / 2; p.add(p.corners(r, r, r, r)); }},
        {"flowChartPreparation", [](Pen &p) { p.add(p.part({{0, .5}, {.2, 0}, {.8, 0}, {1, .5}, {.8, 1}, {.2, 1}})); }},
        {"flowChartManualInput", [](Pen &p) { p.add(p.part({{0, .2}, {1, 0}, {1, 1}, {0, 1}})); }},
        {"flowChartManualOperation", [](Pen &p) { p.add(p.part({{0, 0}, {1, 0}, {.8, 1}, {.2, 1}})); }},
        {"flowChartConnector", [](Pen &p) { p.add(p.oval()); }},
        {"flowChartOffpageConnector", [](Pen &p) { p.add(p.part({{0, 0}, {1, 0}, {1, .8}, {.5, 1}, {0, .8}})); }},
        {"flowChartPunchedCard", [](Pen &p) { p.add(p.part({{.2, 0}, {1, 0}, {1, 1}, {0, 1}, {0, .2}})); }},
        {"flowChartSummingJunction", [](Pen &p) { p.add(p.oval()); const double a = .1464; QPainterPath q; q.moveTo(a * p.w, a * p.h); q.lineTo((1 - a) * p.w, (1 - a) * p.h); q.moveTo((1 - a) * p.w, a * p.h); q.lineTo(a * p.w, (1 - a) * p.h); p.add(q, false); }},
        {"flowChartOr", [](Pen &p) { p.add(p.oval()); QPainterPath q; q.moveTo(p.w / 2, 0); q.lineTo(p.w / 2, p.h); q.moveTo(0, p.h / 2); q.lineTo(p.w, p.h / 2); p.add(q, false); }},
        {"flowChartCollate", [](Pen &p) { p.add(p.part({{0, 0}, {1, 0}, {.5, .5}, {1, 1}, {0, 1}, {.5, .5}})); }},
        {"flowChartSort", [](Pen &p) { p.add(p.part({{.5, 0}, {1, .5}, {.5, 1}, {0, .5}})); p.add(Pen::poly({{0, p.h / 2}, {p.w, p.h / 2}}, false), false); }},
        {"flowChartExtract", [](Pen &p) { p.add(p.part({{.5, 0}, {1, 1}, {0, 1}})); }},
        {"flowChartMerge", [](Pen &p) { p.add(p.part({{0, 0}, {1, 0}, {.5, 1}})); }},
        {"flowChartDelay", [](Pen &p) { QPainterPath q; q.moveTo(0, 0); q.lineTo(p.w / 2, 0); q.arcTo(QRectF(0, 0, p.w, p.h), 90, -180); q.lineTo(0, p.h); q.closeSubpath(); p.add(q); }},
        {"flowChartOnlineStorage", [](Pen &p) { QPainterPath q; q.moveTo(p.w / 6, 0); q.lineTo(p.w, 0); q.arcTo(QRectF(p.w * 5 / 6, 0, p.w / 3, p.h), 90, 180); q.lineTo(p.w / 6, p.h); q.arcTo(QRectF(0, 0, p.w / 3, p.h), 270, -180); p.add(q); }},
        {"flowChartDisplay", [](Pen &p) { QPainterPath q; q.moveTo(0, p.h / 2); q.lineTo(p.w / 6, 0); q.lineTo(p.w * 5 / 6, 0); q.arcTo(QRectF(p.w * 2 / 3, 0, p.w / 3, p.h), 90, -180); q.lineTo(p.w / 6, p.h); q.closeSubpath(); p.add(q); }},
        {"flowChartMagneticDisk", [](Pen &p) {
             QPainterPath body, lid;
             const double d = p.h / 3;
             body.moveTo(0, d / 2); body.lineTo(0, p.h - d / 2); body.arcTo(QRectF(0, p.h - d, p.w, d), 180, 180); body.lineTo(p.w, d / 2); body.arcTo(QRectF(0, 0, p.w, d), 0, 180); p.add(body);
             lid.arcMoveTo(QRectF(0, 0, p.w, d), 180); lid.arcTo(QRectF(0, 0, p.w, d), 180, 180);
             p.add(lid, false); }},

        {"wave", [](Pen &p) {
             const double a = p.h * p.knob("adj1", 12500, 20000, 0), k = a * 10 / 3;
             QPainterPath q;
             q.moveTo(0, a); q.cubicTo(p.w / 3, a - k, p.w * 2 / 3, a + k, p.w, a); q.lineTo(p.w, p.h - a); q.cubicTo(p.w * 2 / 3, p.h - a + k, p.w / 3, p.h - a - k, 0, p.h - a); q.closeSubpath();
             p.add(q); }},
        {"doubleWave", [](Pen &p) {
             const double a = p.h * p.knob("adj1", 6250, 12500, 0), k = a * 10 / 3, m = p.w / 2;
             QPainterPath q;
             q.moveTo(0, a);
             for (int i = 0; i < 2; ++i) q.cubicTo(m * i + m / 3, a - k, m * i + m * 2 / 3, a + k, m * (i + 1), a);
             q.lineTo(p.w, p.h - a);
             for (int i = 1; i >= 0; --i) q.cubicTo(m * i + m * 2 / 3, p.h - a + k, m * i + m / 3, p.h - a - k, m * i, p.h - a);
             q.closeSubpath();
             p.add(q); }},
        {"ribbon2", [](Pen &p) {
             const double y = p.h * p.knob("adj1", 16667, 33333, 0), x = p.w * p.knob("adj2", 50000, 75000, 25000) / 2, m = p.w / 2, u = p.w / 8;
             p.add(Pen::poly({{0, y}, {m - x + u, y}, {m - x + u, p.h}, {0, p.h}, {u, (p.h + y) / 2}}), true, true, 0);
             p.add(Pen::poly({{p.w, y}, {m + x - u, y}, {m + x - u, p.h}, {p.w, p.h}, {p.w - u, (p.h + y) / 2}}), true, true, 0);
             p.add(Pen::poly({{m - x, p.h - y}, {m - x + u, p.h}, {m - x + u, p.h - y}}), true, true, -.3f);
             p.add(Pen::poly({{m + x, p.h - y}, {m + x - u, p.h}, {m + x - u, p.h - y}}), true, true, -.3f);
             QPainterPath q;
             q.addRect(m - x, 0, 2 * x, p.h - y);
             p.add(q); }},
    };
    return all;
}

struct Turned { const char *of; int quarter; };
const QHash<QString, Turned> &others()
{
    static const QHash<QString, Turned> all = {
        {"leftArrow", {"rightArrow", 2}}, {"downArrow", {"rightArrow", 1}}, {"upArrow", {"rightArrow", 3}}, {"upDownArrow", {"leftRightArrow", 1}},
        {"ribbon", {"ribbon2", 2}},
        {"flowChartPunchedTape", {"doubleWave", 0}}, {"flowChartMagneticDrum", {"flowChartMagneticDisk", 1}},
        {"verticalScroll", {"foldedCorner", 0}}, {"horizontalScroll", {"foldedCorner", 0}},
    };
    return all;
}

QPainterPath byHand(const Stroke &s, double w, double h)
{
    QPainterPath p;
    const double x = s.size.width() > 0 ? w / s.size.width() : 1, y = s.size.height() > 0 ? h / s.size.height() : 1;
    for (const Stroke::Step &t : s.steps)
        switch (t.what) {
        case Stroke::Move: p.moveTo(t.x * x, t.y * y); break;
        case Stroke::To: p.lineTo(t.x * x, t.y * y); break;
        case Stroke::Cubic: p.cubicTo(t.x1 * x, t.y1 * y, t.x2 * x, t.y2 * y, t.x * x, t.y * y); break;
        case Stroke::Close: p.closeSubpath(); break;
        }
    return p;
}

} // namespace

bool knownShape(const QString &geom) { return shapes().contains(geom) || others().contains(geom); }

QVector<Piece> outline(const Element &e, const QSizeF &size)
{
    const double w = qMax(0., size.width()), h = qMax(0., size.height());
    QVector<Piece> out;
    if (e.geom.isEmpty()) {
        for (const Stroke &s : e.strokes)
            out.append({byHand(s, w, h), s.filled, s.stroked, 0});
    } else if (const auto o = others().constFind(e.geom); o != others().constEnd() && o->quarter) {
        const bool stands = o->quarter % 2;
        Pen p{e, stands ? h : w, stands ? w : h, qMin(w, h), {}};
        shapes().value(QString::fromLatin1(o->of))(p);
        out = turned(p.out, w, h, o->quarter);
    } else {
        Pen p{e, w, h, qMin(w, h), {}};
        const QString g = o != others().constEnd() ? QString::fromLatin1(o->of) : e.geom;
        const Draw d = shapes().value(g);
        d ? d(p) : void(p.add(p.rect()));
        out = p.out;
    }
    if (e.flipH || e.flipV) {
        const QTransform t(e.flipH ? -1 : 1, 0, 0, e.flipV ? -1 : 1, e.flipH ? w : 0, e.flipV ? h : 0);
        for (Piece &p : out)
            p.path = t.map(p.path);
    }
    return out;
}

QRectF wordsIn(const Element &e, const QSizeF &size)
{
    const double w = size.width(), h = size.height(), s = qMin(w, h);
    const QString &g = e.geom;
    const auto in = [&](double l, double t, double r, double b) {
        if (e.flipH) std::swap(l, r);
        if (e.flipV) std::swap(t, b);
        return QRectF(w * l, h * t, w * (1 - l - r), h * (1 - t - b));
    };
    constexpr double o = 0.14645;               // the square in a circle
    if (g == QLatin1String("ellipse") || g == QLatin1String("flowChartConnector") || g == QLatin1String("wedgeEllipseCallout") || g == QLatin1String("donut")
        || g == QLatin1String("smileyFace") || g == QLatin1String("teardrop") || g == QLatin1String("noSmoking"))
        return in(o, o, o, o);
    if (g == QLatin1String("roundRect") || g == QLatin1String("wedgeRoundRectCallout") || g == QLatin1String("flowChartAlternateProcess")) {
        const double r = s * qBound(0., e.knob(g == QLatin1String("roundRect") ? "adj" : "adj3", 16667), 50000.) / 100000 * 0.29289;
        return QRectF(r, r, w - 2 * r, h - 2 * r);
    }
    if (g == QLatin1String("diamond") || g == QLatin1String("flowChartDecision"))
        return in(.25, .25, .25, .25);
    if (g == QLatin1String("triangle") || g == QLatin1String("flowChartExtract")) {
        const double a = qBound(0., e.knob("adj", 50000), 100000.) / 100000;
        return in(a / 2, .5, (1 - a) / 2, 0);
    }
    if (g == QLatin1String("rtTriangle"))
        return in(1 / 12., 7 / 12., 5 / 12., 1 / 12.);
    if (g == QLatin1String("hexagon") || g == QLatin1String("octagon") || g == QLatin1String("heptagon") || g == QLatin1String("decagon") || g == QLatin1String("dodecagon"))
        return in(.12, .12, .12, .12);
    if (g == QLatin1String("pentagon"))
        return in(.19, .23, .19, 0);
    if (g == QLatin1String("star5"))
        return in(.31, .38, .31, .24);
    if (g.startsWith(QLatin1String("star")))
        return in(.24, .24, .24, .24);
    if (g == QLatin1String("parallelogram") || g == QLatin1String("trapezoid") || g == QLatin1String("flowChartInputOutput"))
        return in(.17, .12, .17, .12);
    if (g == QLatin1String("cloud") || g == QLatin1String("cloudCallout") || g == QLatin1String("heart"))
        return in(.17, .22, .2, .28);
    if (g == QLatin1String("can")) {
        const double d = s * qBound(0., e.knob("adj", 25000), 50000.) / 100000 / qMax(1., h);
        return in(0, d, 0, d / 2);
    }
    if (g == QLatin1String("cube")) {
        const double d = s * qBound(0., e.knob("adj", 25000), 100000.) / 100000;
        return QRectF(0, d, w - d, h - d);
    }
    if (g == QLatin1String("rightArrow") || g == QLatin1String("leftArrow")) {
        const double a = (1 - qBound(0., e.knob("adj1", 50000), 100000.) / 100000) / 2, d = qMin(1., s * e.knob("adj2", 50000) / 100000 / qMax(1., w)) * (1 - a) * .5;
        return g[0] == u'r' ? in(0, a, d, a) : in(d, a, 0, a);
    }
    if (g == QLatin1String("downArrow") || g == QLatin1String("upArrow")) {
        const double a = (1 - qBound(0., e.knob("adj1", 50000), 100000.) / 100000) / 2, d = qMin(1., s * e.knob("adj2", 50000) / 100000 / qMax(1., h)) * (1 - a) * .5;
        return g[0] == u'd' ? in(a, 0, a, d) : in(a, d, a, 0);
    }
    if (g == QLatin1String("homePlate"))
        return in(0, 0, qMin(1., s * e.knob("adj", 50000) / 100000 / qMax(1., w)) / 2, 0);
    if (g == QLatin1String("chevron")) {
        const double d = qMin(.45, s * e.knob("adj", 50000) / 100000 / qMax(1., w));
        return in(d, 0, d, 0);
    }
    if (g == QLatin1String("foldedCorner") || g == QLatin1String("flowChartDocument"))
        return in(0, 0, 0, .17);
    if (g == QLatin1String("plus"))
        return in(0, .25, 0, .25);
    if (g == QLatin1String("frame") || g == QLatin1String("bevel")) {
        const double d = s * .125;
        return QRectF(d, d, w - 2 * d, h - 2 * d);
    }
    return QRectF(0, 0, w, h);
}

Stroke smooth(const QVector<QPointF> &raw, QRectF *box)
{
    // Leave out what the hand did not mean: points closer than a step to the last.
    QVector<QPointF> p;
    for (const QPointF &q : raw)
        if (p.isEmpty() || QLineF(p.last(), q).length() > 2.5)
            p << q;
    if (p.size() == 1 && raw.size() > 1)
        p << raw.last();
    if (p.size() == 1)
        p << p[0] + QPointF(.1, .1);
    for (int pass = 0; pass < 2 && p.size() > 4; ++pass) {
        const QVector<QPointF> o = p;
        for (int i = 1; i + 1 < p.size(); ++i)
            p[i] = (o[i - 1] + 2 * o[i] + o[i + 1]) / 4;
    }
    QRectF r(p[0], QSizeF(0, 0));
    for (const QPointF &q : p) {
        r.setLeft(qMin(r.left(), q.x()));
        r.setRight(qMax(r.right(), q.x()));
        r.setTop(qMin(r.top(), q.y()));
        r.setBottom(qMax(r.bottom(), q.y()));
    }
    r.setWidth(qMax(.1, r.width()));
    r.setHeight(qMax(.1, r.height()));
    *box = r;
    Stroke s;
    s.size = r.size();
    s.filled = false;
    const auto step = [&](Stroke::What w, QPointF at, QPointF a = {}, QPointF b = {}) {
        at -= r.topLeft();
        a -= r.topLeft();
        b -= r.topLeft();
        s.steps.append({w, float(at.x()), float(at.y()), float(a.x()), float(a.y()), float(b.x()), float(b.y())});
    };
    step(Stroke::Move, p[0]);
    for (int i = 0; i + 1 < p.size(); ++i) {
        const QPointF a = p[qMax(0, i - 1)], b = p[i], c = p[i + 1], d = p[qMin(int(p.size()) - 1, i + 2)];
        step(Stroke::Cubic, c, b + (c - a) / 6, c - (d - b) / 6);
    }
    return s;
}

} // namespace deck
