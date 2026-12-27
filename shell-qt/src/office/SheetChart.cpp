#include "SheetPaint.h"

#include <QFontMetricsF>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

/* Charts in the inks of the page. Without colours, one line is told from
 * another by its shade, its dashes and its name at the end; one area by its
 * shade and its hatching. */

QString chartKindName(Chart::Kind k)
{
    static const char *all[] = {"Columns", "Bars", "Lines", "Areas", "Pie", "Ring", "Points"};
    return QLatin1String(all[qBound(0, int(k), 6)]);
}

namespace {

struct Draw
{
    QPainter &p;
    const Chart &c;
    const Inks &in;
    double z;
    bool colours;
    struct Series { QString name; std::vector<double> x, y; std::vector<bool> has; QColor own; };
    QList<Series> all;
    QStringList cats;
    QFont small, fat;
    QString format;

    QColor hue(int i, const QColor &own) const
    {
        if (own.isValid()) return own;
        if (colours) {
            static const QColor light[] = {0x257de0, 0xf47230, 0x00b894, 0xf2a600, 0xee7fac, 0x008a17, 0x6a4ce2, 0xec4647}, dark[] = {0x338ced, 0xe76624, 0x00a888, 0xd28e05, 0xe24d8b, 0x0aac23, 0x9887ef, 0xeb6263};
            return (in.dark ? dark : light)[i % 8];
        }
        // A thin line or a dot needs more ink than an area.
        static const double strokes[] = {0.9, 0.5, 0.36, 0.7, 0.42, 0.6, 0.8, 0.46};
        if (c.kind == Chart::Lines || c.kind == Chart::Points) return in.over(strokes[i % 8]);
        static const double shade[] = {0.86, 0.46, 0.24, 0.65, 0.66, 0.4, 0.8, 0.5};
        return in.over(shade[i % 8]);
    }
    /** What an area is filled with: hatched from the fifth on, so that they can be told apart. */
    QBrush fill(int i, const QColor &own) const
    {
        const QColor h = hue(i, own);
        if (own.isValid() || colours || i % 8 < 4) return h;
        static const Qt::BrushStyle hatch[] = {Qt::BDiagPattern, Qt::DiagCrossPattern, Qt::HorPattern, Qt::FDiagPattern};
        return QBrush(h, hatch[i % 4]);
    }
    void area(const QPainterPath &path, int i, const QColor &own)
    {
        const QBrush b = fill(i, own);
        p.setPen(Qt::NoPen);
        if (b.style() != Qt::SolidPattern) { p.fillPath(path, in.over(0.07)); }
        p.setBrush(b);
        p.drawPath(path);
        if (b.style() != Qt::SolidPattern) { p.setPen(QPen(hue(i, own), 1)); p.setBrush(Qt::NoBrush); p.drawPath(path); }
    }
    /** Another shape for every one of them, where shades are all there is. */
    void dot(QPointF t, double d, int i, bool plain)
    {
        if (plain || i % 3 == 0) p.drawEllipse(t, d, d);
        else if (i % 3 == 1) p.drawRect(QRectF(t.x() - d * 0.9, t.y() - d * 0.9, d * 1.8, d * 1.8));
        else { const QPointF tri[] = {t + QPointF(0, -d * 1.2), t + QPointF(d * 1.1, d * 0.8), t + QPointF(-d * 1.1, d * 0.8)}; p.drawPolygon(tri, 3); }
    }
    static QPen line(const QColor &c, double w, int i, bool plain)
    {
        QPen pen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        if (!plain && i % 4) pen.setDashPattern(i % 4 == 1 ? QList<qreal>{5, 3} : i % 4 == 2 ? QList<qreal>{1, 2.6} : QList<qreal>{7, 3, 1, 3});
        return pen;
    }

    QString say(double v) const
    {
        if (!format.isEmpty() && !isDateFormat(format) && std::fabs(v) < 1e6) return show(Value::num(v), format).trimmed();
        const double a = std::fabs(v);
        const auto cut = [](double x) { QString t = QString::number(x, 'f', 1); return t.endsWith(QLatin1String(".0")) ? t.chopped(2) : t; };
        if (a >= 1e12) return QString::number(v, 'g', 3);
        if (a >= 1e9) return cut(v / 1e9) + QStringLiteral(" bn");
        if (a >= 1e6) return cut(v / 1e6) + QStringLiteral(" m");
        if (a >= 1e4) return cut(v / 1e3) + QStringLiteral(" k");
        return joinedNumber(QString::number(v, 'g', 6).toDouble());
    }

    struct Scale { double lo = 0, hi = 1, step = 1; };
    static Scale nice(double lo, double hi, bool nought, int marks)
    {
        Scale s;
        if (!(lo <= hi)) lo = 0, hi = 1;
        if (nought) lo = qMin(lo, 0.0), hi = qMax(hi, 0.0);
        if (hi - lo < 1e-300 || hi - lo < std::fabs(hi) * 1e-12) { hi += std::fabs(hi) * 0.1 + (hi == 0); if (!nought) lo -= std::fabs(lo) * 0.1; }
        const double raw = (hi - lo) / qMax(1, marks), ten = std::pow(10, std::floor(std::log10(raw))), f = raw / ten;
        s.step = (f <= 1 ? 1 : f <= 2 ? 2 : f <= 2.5 ? 2.5 : f <= 5 ? 5 : 10) * ten;
        s.lo = std::floor(lo / s.step + 1e-9) * s.step;
        s.hi = std::ceil(hi / s.step - 1e-9) * s.step;
        return s;
    }

    void words(const QRectF &q, int how, const QString &t, const QColor &k, const QFont &f)
    {
        p.setFont(f);
        p.setPen(k);
        p.drawText(q, how, QFontMetricsF(f).elidedText(t, Qt::ElideRight, q.width()));
    }

    /** The names of the lines, beside or under the drawing, which gets what is left. */
    void legend(QRectF *r, const QStringList &names, bool lines)
    {
        if (c.legend.isEmpty() || names.isEmpty()) return;
        const QFontMetricsF m(small);
        const double high = m.height() + 5 * z, mark = 14 * z;
        const auto sign = [&](int i, QPointF at) {
            const QColor own = lines || names.size() == all.size() ? all.value(i).own : QColor();
            if (lines) { p.setPen(line(hue(i, own), 2 * z, i, colours || own.isValid())); p.drawLine(at + QPointF(0, 0), at + QPointF(mark - 3 * z, 0)); }
            else if (c.kind == Chart::Points) { p.setPen(Qt::NoPen); p.setBrush(hue(i, own)); dot(at + QPointF(5 * z, 0), 4 * z, i, colours || own.isValid()); }
            else { QPainterPath k; k.addRoundedRect(QRectF(at.x(), at.y() - 4 * z, 8 * z, 8 * z), 2 * z, 2 * z); area(k, i, own); }
        };
        if (c.legend == QLatin1String("r") || c.legend == QLatin1String("l")) {
            double wide = 0;
            for (const QString &n : names) wide = qMax(wide, m.horizontalAdvance(n));
            wide = qMin(wide + mark + 8 * z, r->width() * 0.34);
            const int most = qMax(1, int(r->height() / high)), n = qMin(most, int(names.size()));
            const QRectF q(c.legend == QLatin1String("r") ? r->right() - wide : r->left(), r->center().y() - n * high / 2, wide, n * high);
            for (int i = 0; i < n; ++i) {
                sign(i, {q.left(), q.top() + (i + 0.5) * high});
                words({q.left() + mark + 2 * z, q.top() + i * high, wide - mark - 2 * z, high}, Qt::AlignLeft | Qt::AlignVCenter, i == most - 1 && names.size() > most ? QStringLiteral("and %1 more").arg(names.size() - most + 1) : names[i], in.muted, small);
            }
            if (c.legend == QLatin1String("r")) r->setRight(q.left() - 12 * z); else r->setLeft(q.right() + 12 * z);
            return;
        }
        double sum = 0;
        QList<double> w;
        for (const QString &n : names) { w << qMin(m.horizontalAdvance(n), r->width() * 0.4) + mark + 14 * z; sum += w.last(); }
        const bool top = c.legend == QLatin1String("t");
        double x = r->left() + qMax(0.0, (r->width() - sum) / 2), y = top ? r->top() : r->bottom() - high;
        for (int i = 0; i < names.size() && x + w[i] - 12 * z <= r->right() + 1; ++i) {
            sign(i, {x, y + high / 2});
            words({x + mark, y, w[i] - mark - 10 * z, high}, Qt::AlignLeft | Qt::AlignVCenter, names[i], in.muted, small);
            x += w[i];
        }
        if (top) r->setTop(r->top() + high + 8 * z); else r->setBottom(r->bottom() - high - 6 * z);
    }

    void round(QRectF r)
    {
        const Series &s = all[0];
        QList<QPair<double, QString>> parts;
        double sum = 0;
        for (size_t i = 0; i < s.y.size(); ++i) if (s.has[i] && s.y[i] > 0) { parts << qMakePair(s.y[i], cats.value(int(i), QString::number(i + 1))); sum += s.y[i]; }
        if (parts.isEmpty()) return words(r, Qt::AlignCenter, QStringLiteral("Nothing to show"), in.muted, small);
        if (parts.size() > 8) {
            // More pieces than anybody can tell apart are one.
            double rest = 0;
            while (parts.size() > 7) rest += parts.takeLast().first;
            parts << qMakePair(rest, QStringLiteral("Others"));
        }
        QStringList names;
        for (const auto &q : std::as_const(parts)) names << q.second;
        legend(&r, names, false);
        const double d = qMin(r.width(), r.height()) - 4 * z;
        const QRectF o(r.center().x() - d / 2, r.center().y() - d / 2, d, d);
        const bool ring = c.kind == Chart::Ring;
        const double hole = d * 0.31;
        double at = 90;
        for (int i = 0; i < parts.size(); ++i) {
            const double turn = parts[i].first / sum * 360;
            QPainterPath k;
            if (ring) { k.arcMoveTo(o, at); k.arcTo(o, at, -turn); k.arcTo(o.adjusted(d / 2 - hole, d / 2 - hole, hole - d / 2, hole - d / 2), at - turn, turn); k.closeSubpath(); }
            else { k.moveTo(o.center()); k.arcTo(o, at, -turn); k.closeSubpath(); }
            area(k, i, QColor());
            p.setPen(QPen(in.paper, 2 * z));
            p.setBrush(Qt::NoBrush);
            if (parts.size() > 1) p.drawPath(k);
            const double mid = (at - turn / 2) * M_PI / 180, far = ring ? (d / 2 + hole) / 2 : d * 0.33;
            if (turn > 20) {
                const QColor h = hue(i, QColor());
                const bool solid = fill(i, QColor()).style() == Qt::SolidPattern;
                const QRectF q(o.center() + QPointF(std::cos(mid) * far - 26 * z, -std::sin(mid) * far - 8 * z), QSizeF(52 * z, 16 * z));
                if (!solid) { p.setPen(Qt::NoPen); p.setBrush(in.paper); p.drawRoundedRect(q.adjusted(8 * z, 0, -8 * z, 0), 8 * z, 8 * z); }
                words(q, Qt::AlignCenter, c.labels ? say(parts[i].first) : QStringLiteral("%1%").arg(qRound(parts[i].first / sum * 100)), !solid ? in.ink : h.lightnessF() > 0.55 ? QColor(20, 20, 20) : QColor(250, 250, 250), fat);
            }
            at -= turn;
        }
        if (ring) {
            QFont big = fat;
            big.setPixelSize(qMax(9, int(hole * 0.34)));
            words({o.center().x() - hole * 0.9, o.center().y() - hole * 0.5, hole * 1.8, hole}, Qt::AlignCenter, say(sum), in.ink, big);
        }
    }

    void axes(QRectF r)
    {
        const bool side = c.kind == Chart::Bars, bars = side || c.kind == Chart::Columns, points = c.kind == Chart::Points, areas = c.kind == Chart::Areas;
        const bool stacked = c.stacked && !points;
        size_t n = 0;
        for (const Series &s : all) n = qMax(n, s.y.size());
        double lo = INFINITY, hi = -INFINITY, xl = INFINITY, xh = -INFINITY;
        std::vector<double> sums(n, 0), minus(n, 0);
        for (const Series &s : all)
            for (size_t i = 0; i < s.y.size(); ++i) {
                if (!s.has[i]) continue;
                if (stacked) (s.y[i] < 0 ? minus : sums)[i] += c.percent ? std::fabs(s.y[i]) : s.y[i];
                else lo = qMin(lo, s.y[i]), hi = qMax(hi, s.y[i]);
                if (points) xl = qMin(xl, s.x[i]), xh = qMax(xh, s.x[i]);
            }
        if (stacked) for (size_t i = 0; i < n; ++i) lo = qMin(lo, minus[i]), hi = qMax(hi, sums[i]);
        if (c.percent && stacked) lo = 0, hi = 100;
        if (!std::isfinite(lo)) return words(r, Qt::AlignCenter, QStringLiteral("Nothing to show"), in.muted, small);

        QStringList names;
        for (int i = 0; i < all.size(); ++i) names << (all[i].name.isEmpty() ? QStringLiteral("Row %1").arg(i + 1) : all[i].name);
        const bool strokes = c.kind == Chart::Lines || (points && c.joined);
        legend(&r, names, strokes);
        const QFontMetricsF m(small);
        if (!c.xTitle.isEmpty()) { words({r.left(), r.bottom() - m.height(), r.width(), m.height()}, Qt::AlignHCenter | Qt::AlignVCenter, c.xTitle, in.muted, small); r.setBottom(r.bottom() - m.height() - 4 * z); }
        if (!c.yTitle.isEmpty()) {
            p.save();
            p.translate(r.left() + m.height() / 2, r.center().y());
            p.rotate(-90);
            words({-r.height() / 2, -m.height() / 2, r.height(), m.height()}, Qt::AlignCenter, c.yTitle, in.muted, small);
            p.restore();
            r.setLeft(r.left() + m.height() + 6 * z);
        }
        const Scale v = nice(lo, hi, bars || areas || lo >= 0 ? (bars || areas || lo < (hi - lo) * 2) : false, qBound(2, int((side ? r.width() : r.height()) / (side ? 80 : 42) / z), 8));
        const auto label = [&](double x) { return c.percent && stacked ? QStringLiteral("%1%").arg(x) : say(x); };
        double wide = 0, longest = 0;
        for (double x = v.lo; x <= v.hi + v.step / 2; x += v.step) wide = qMax(wide, m.horizontalAdvance(label(std::fabs(x) < v.step / 1e6 ? 0 : x)));
        for (const QString &t : std::as_const(cats)) longest = qMax(longest, m.horizontalAdvance(t));
        const double left = side ? qMin(longest, r.width() * 0.32) : wide;
        QRectF q = r.adjusted(left + 8 * z, 4 * z, -4 * z, -(m.height() + 6 * z));
        if (q.width() < 20 * z || q.height() < 16 * z) return;
        const Scale h = points ? nice(xl, xh, xl >= 0 && xl < (xh - xl), qBound(2, int(q.width() / 70 / z), 10)) : Scale();
        const auto V = [&](double x) { return side ? q.left() + (x - v.lo) / (v.hi - v.lo) * q.width() : q.bottom() - (x - v.lo) / (v.hi - v.lo) * q.height(); };
        const double slot = n ? (side ? q.height() : q.width()) / double(n) : 1;
        const bool edge = !bars && n > 1;             // lines go from side to side
        const auto X = [&](size_t i) { return edge ? q.left() + q.width() * double(i) / double(n - 1) : (side ? q.top() : q.left()) + slot * (double(i) + 0.5); };
        const auto H = [&](double x) { return q.left() + (x - h.lo) / (h.hi - h.lo) * q.width(); };

        p.setRenderHint(QPainter::Antialiasing, false);
        for (double x = v.lo; x <= v.hi + v.step / 2; x += v.step) {
            const double at = std::round(V(x)) + 0.5, zero = std::fabs(x) < v.step / 1e6;
            if (c.grid || zero) {
                p.setPen(QPen(in.over(zero ? 0.4 : 0.1), 1));
                if (side) p.drawLine(QPointF(at, q.top()), QPointF(at, q.bottom())); else p.drawLine(QPointF(q.left(), at), QPointF(q.right(), at));
            }
            if (side) words({at - 40 * z, q.bottom() + 4 * z, 80 * z, m.height()}, Qt::AlignCenter, label(zero ? 0 : x), in.muted, small);
            else words({r.left(), at - m.height() / 2, wide + 1, m.height()}, Qt::AlignRight | Qt::AlignVCenter, label(zero ? 0 : x), in.muted, small);
        }
        if (points) {
            for (double x = h.lo; x <= h.hi + h.step / 2; x += h.step) words({H(x) - 40 * z, q.bottom() + 5 * z, 80 * z, m.height()}, Qt::AlignCenter, joinedNumber(QString::number(std::fabs(x) < h.step / 1e6 ? 0 : x, 'g', 6).toDouble()), in.muted, small);
        } else if (side) {
            const int every = qMax(1, int(std::ceil(m.height() / slot)));
            for (size_t i = 0; i < n; i += size_t(every)) words({r.left(), X(i) - m.height() / 2, left + 1, m.height()}, Qt::AlignRight | Qt::AlignVCenter, cats.value(int(i), QString::number(i + 1)), in.muted, small);
        } else {
            const double room = qMin(longest + 10 * z, 90 * z);
            const int every = qMax(1, int(std::ceil(room / (edge ? q.width() / double(n - 1) : slot))));
            for (size_t i = 0; i < n; i += size_t(every)) {
                // The outermost must not run out of the chart.
                const double w = qMax(room, every * (edge ? q.width() / double(n - 1) : slot)) - 4 * z, x = qBound(r.left() + w / 2, X(i), qMax(r.left() + w / 2, r.right() + 4 * z - w / 2));
                words({edge && i == 0 ? q.left() - 2 * z : edge && i == n - 1 ? q.right() - w + 2 * z : x - w / 2, q.bottom() + 5 * z, w, m.height()}, (edge && i == 0 ? Qt::AlignLeft : edge && i == n - 1 ? Qt::AlignRight : Qt::AlignHCenter) | Qt::AlignVCenter, cats.value(int(i), QString::number(i + 1)), in.muted, small);
            }
        }
        p.setRenderHint(QPainter::Antialiasing);

        std::vector<double> up(n, 0), down(n, 0);
        std::vector<QPointF> under;
        for (int k = 0; k < all.size(); ++k) {
            const Series &s = all[k];
            const auto part = [&](size_t i) { const double all_ = sums[i] + std::fabs(minus[i]); return c.percent && stacked ? (all_ > 0 ? std::fabs(s.y[i]) / all_ * 100 : 0) : s.y[i]; };
            if (bars) {
                const double group = qMin(slot * 0.72, (stacked ? 44 : 34 * double(all.size())) * z), w = stacked ? group : group / double(all.size()), gap = !stacked && all.size() > 1 && w > 6 * z ? 2 * z : 0;
                for (size_t i = 0; i < s.y.size(); ++i) {
                    if (!s.has[i]) continue;
                    const double y = part(i);
                    double from = 0;
                    if (stacked) { double &b = y < 0 ? down[i] : up[i]; from = b; b += y; }
                    const double a = V(qMax(v.lo, from)), b = V(from + y), x = X(i) - group / 2 + (stacked ? 0 : k * w);
                    QRectF o = side ? QRectF(QPointF(qMin(a, b), x + gap / 2), QSizeF(std::fabs(b - a), w - gap)) : QRectF(QPointF(x + gap / 2, qMin(a, b)), QSizeF(w - gap, std::fabs(b - a)));
                    const double e = stacked && all.size() > 1 ? 1 * z : 0;
                    if (e) o = side ? o.adjusted(from ? e : 0, 0, -0, 0) : o.adjusted(0, 0, 0, from ? -e : 0);
                    if (o.width() < 0.5 || o.height() < 0.5) continue;
                    // Round where it ends, flat where it stands.
                    const double c4 = qMin(4 * z, qMin(o.width(), o.height()) / 2);
                    QPainterPath path;
                    const bool last = !stacked || [&] { for (int j = k + 1; j < all.size(); ++j) if (i < all[j].y.size() && all[j].has[i] && (all[j].y[i] < 0) == (y < 0) && all[j].y[i] != 0) return false; return true; }();
                    path.addRoundedRect(o, c4, c4);
                    QRectF foot = o;
                    if (!last) path = QPainterPath(), path.addRect(o);
                    else if (side) { if (y >= 0) foot.setRight(o.left() + o.width() / 2); else foot.setLeft(o.right() - o.width() / 2); QPainterPath f; f.addRect(foot); path = path.united(f); }
                    else { if (y >= 0) foot.setTop(o.bottom() - o.height() / 2); else foot.setBottom(o.top() + o.height() / 2); QPainterPath f; f.addRect(foot); path = path.united(f); }
                    area(path, k, s.own);
                    if (c.labels && !(stacked && (side ? o.width() : o.height()) < m.height())) {
                        const QString t = say(s.y[i]);
                        const double tw = m.horizontalAdvance(t) + 2;
                        if (stacked) {
                            const QColor hh = hue(k, s.own);
                            words(QRectF(o.center().x() - tw / 2, o.center().y() - m.height() / 2, tw, m.height()), Qt::AlignCenter, t, fill(k, s.own).style() != Qt::SolidPattern ? in.ink : hh.lightnessF() > 0.55 ? QColor(20, 20, 20) : QColor(250, 250, 250), small);
                        } else if (side) words(QRectF(y >= 0 ? o.right() + 4 * z : o.left() - tw - 4 * z, o.center().y() - m.height() / 2, tw, m.height()), Qt::AlignCenter, t, in.ink, small);
                        else if (tw < slot / qMax<double>(1, double(all.size())) + 14 * z) words(QRectF(o.center().x() - tw / 2, y >= 0 ? o.top() - m.height() - 1 : o.bottom() + 1, tw, m.height()), Qt::AlignCenter, t, in.ink, small);
                    }
                }
                continue;
            }
            const QColor k1 = hue(k, s.own);
            const bool plain = colours || s.own.isValid();
            QPainterPath path;
            std::vector<QPointF> dots;
            bool pen = false;
            for (size_t i = 0; i < s.y.size(); ++i) {
                if (!s.has[i]) { if (stacked || areas) dots.push_back({X(i), V(up[i])}); pen = false; continue; }
                double y = part(i);
                if (stacked) y = up[i] += y;
                const QPointF at(points ? H(s.x[i]) : X(i), V(y));
                if (!pen) path.moveTo(at);
                else if (c.smooth) { const QPointF b = dots.back(); path.cubicTo({(b.x() + at.x()) / 2, b.y()}, {(b.x() + at.x()) / 2, at.y()}, at); }
                else path.lineTo(at);
                pen = true;
                dots.push_back(at);
            }
            if (dots.empty()) continue;
            if (areas) {
                QPainterPath f;
                f.moveTo(dots.front());
                for (const QPointF &d : dots) f.lineTo(d);
                if (stacked && !under.empty()) for (auto i = under.rbegin(); i != under.rend(); ++i) f.lineTo(*i);
                else { f.lineTo(dots.back().x(), V(qBound(v.lo, 0.0, v.hi))); f.lineTo(dots.front().x(), V(qBound(v.lo, 0.0, v.hi))); }
                f.closeSubpath();
                p.save();
                p.setOpacity(stacked ? 1 : 0.28);
                area(f, k, s.own);
                p.restore();
                if (!stacked) { p.setPen(line(k1, 2 * z, k, plain)); p.setBrush(Qt::NoBrush); p.drawPath(path); }
                else { p.setPen(QPen(in.paper, 1.5 * z)); p.setBrush(Qt::NoBrush); p.drawPolyline(dots.data(), int(dots.size())); }
                under = dots;
                continue;
            }
            if (!points || c.joined) { p.setPen(line(k1, 2 * z, k, plain)); p.setBrush(Qt::NoBrush); p.drawPath(path); }
            if (c.marks || (points && !c.joined) || dots.size() == 1) {
                p.setPen(QPen(in.paper, 1.5 * z));
                p.setBrush(k1);
                const double d = (dots.size() > 400 ? 2 : 4) * z;
                for (const QPointF &t : dots) dot(t, d, k, plain);
            }
            if (c.labels && dots.size() <= 40) for (size_t i = 0, j = 0; i < s.y.size(); ++i) if (s.has[i]) { const QPointF t = dots[j++]; words({t.x() - 30 * z, t.y() - m.height() - 5 * z, 60 * z, m.height()}, Qt::AlignCenter, say(s.y[i]), in.ink, small); }
        }
    }
};

} // namespace

void paintChart(QPainter &p, const QRectF &where, const Chart &c, SheetCore &core, const SheetData &s, const Inks &in, double z, bool colours)
{
    p.save();
    p.setPen(QPen(in.over(0.16), 1));
    p.setBrush(in.paper);
    p.drawRoundedRect(where, 10, 10);
    p.setClipRect(where.adjusted(1, 1, -1, -1), Qt::IntersectClip);
    Draw d{p, c, in, z, colours, {}, {}, QFont(QStringLiteral("Inter")), QFont(QStringLiteral("Inter")), {}};
    d.small.setPixelSize(qMax(1, int(std::lround(11 * z))));
    d.fat = d.small;
    d.fat.setWeight(QFont::DemiBold);
    const auto list = [&](const QString &f) {
        QList<Value> out;
        if (f.isEmpty()) return out;
        const Value v = core.ask(f, s, 0, 0);
        if (v.kind != Value::Array) return QList<Value>{v};
        for (qsizetype i = 0; i < qMin<qsizetype>(v.cells->size(), 20000); ++i) out << v.cells->at(i);
        return out;
    };
    const auto formatOf = [&](const QString &f) {
        const QList<Piece> q = pieces(f);
        if (q.isEmpty() || q[0].kind != Piece::Reference) return QString();
        const int on = q[0].ref.sheet.isEmpty() ? -1 : core.indexOf(q[0].ref.sheet);
        const SheetData &t = on < 0 ? s : *core.sheets[size_t(on)];
        return core.style(core.styleAt(t, q[0].ref.r1, q[0].ref.c1)).format;
    };
    for (const ChartLine &l : c.lines) {
        Draw::Series one;
        one.name = l.name.startsWith(u'=') ? show(core.ask(l.name.mid(1), s, 0, 0), {}) : l.name;
        if (l.color) one.own = SheetPainter::colorOf(l.color, in, QColor());
        const QList<Value> y = list(l.y), x = list(l.x);
        if (d.cats.isEmpty() && c.kind != Chart::Points) {
            const QString f = formatOf(l.x);
            for (const Value &v : x) d.cats << show(v, f).trimmed();
        }
        for (qsizetype i = 0; i < y.size(); ++i) {
            one.y.push_back(y[i].kind == Value::Number ? y[i].n : 0);
            one.x.push_back(i < x.size() && x[i].kind == Value::Number ? x[i].n : double(i) + 1);
            one.has.push_back(y[i].kind == Value::Number);
        }
        d.all << one;
        if (d.format.isEmpty()) d.format = formatOf(l.y);
    }
    QRectF r = where.adjusted(16 * z, 13 * z, -16 * z, -12 * z);
    if (!c.title.isEmpty()) {
        QFont t = d.fat;
        t.setPixelSize(qMax(1, int(std::lround(13 * z))));
        const double h = QFontMetricsF(t).height();
        d.words({r.left(), r.top(), r.width(), h}, Qt::AlignLeft | Qt::AlignVCenter, c.title, in.ink, t);
        r.setTop(r.top() + h + 9 * z);
    }
    if (d.all.isEmpty()) d.words(r, Qt::AlignCenter, QStringLiteral("Nothing to show"), in.muted, d.small);
    else if (c.kind == Chart::Pie || c.kind == Chart::Ring) d.round(r);
    else d.axes(r);
    p.restore();
}
