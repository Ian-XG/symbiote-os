#include "DeckModel.h"

#include "Iwa.h"

#include <QSet>

#include <algorithm>

/* .key, only to be read: saving goes to a .pptx. Every layout of the file is a
 * layout here, with what it draws behind the slides, and what stands on a
 * slide says itself how it looks. */

namespace deck {
namespace {

QPointF point(const Msg &m) { return {qBound(-1e5, m.real(1), 1e5), qBound(-1e5, m.real(2), 1e5)}; }
QSizeF sizeOf(const Msg &m) { return {qBound(0., m.real(1), 1e5), qBound(0., m.real(2), 1e5)}; }

struct Reader
{
    State &out;
    QStringList *losses;
    Iwa file;
    QHash<quint64, MediaP> pictures;
    QHash<quint64, int> layouts;                // by the slide they are written as
    Master *m = nullptr;
    int ids = 1, count = 0;
    QVector<quint64> within;        // the groups being read: none of them is in itself

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }

    MediaP media(quint64 id)
    {
        if (!id) return {};
        const auto had = pictures.constFind(id);
        if (had != pictures.cend()) return *had;
        const QByteArray b = file.data(id);
        const MediaP k = b.isEmpty() ? MediaP() : Media::of(b);
        if (!k) lose("Some pictures, of a kind that cannot be shown here");
        pictures.insert(id, k);
        return k;
    }
    static Ink ink(const QColor &c) { return c.isValid() ? Ink::of(c) : Ink(); }

    Fill fill(const Msg &f)
    {
        Fill o;
        if (const Msg g = f.at(2); g.there()) {
            for (const Msg &k : g.all(2)) if (o.stops.size() < 50) o.stops << Fill::Stop{float(qBound(0., k.real(2), 1.)), ink(Iwa::color(k.at(1)))};
            if (o.stops.size() < 2) return o.stops.isEmpty() ? o : Fill::of(o.stops[0].ink);
            std::stable_sort(o.stops.begin(), o.stops.end(), [](const Fill::Stop &a, const Fill::Stop &b) { return a.at < b.at; });
            o.kind = Fill::Gradient, o.radial = g.num(1) == 1;
            // Theirs turns against the clock, in parts of a circle as in sums.
            if (g.at(5).there()) o.angle = float(std::fmod(360 - g.at(5).real(2) * 180 / M_PI + 3600, 360));
            if (const Msg t = g.at(6); t.there()) { const QPointF d = point(t.at(2)) - point(t.at(1)); if (!d.isNull()) o.angle = float(std::fmod(std::atan2(d.y(), d.x()) * 180 / M_PI + 360, 360)); }
            return o;
        }
        if (const Msg p = f.at(3); p.there()) {
            o.media = media(p.ref(6) ? p.ref(6) : p.ref(7));
            if (!o.media) { const QColor c = Iwa::color(p.at(3)); return c.isValid() ? Fill::of(ink(c)) : o; }
            o.kind = Fill::Picture, o.tile = p.num(2) == 1;
            return o;
        }
        if (const QColor c = Iwa::color(f.at(1)); c.isValid() && c.alpha() > 0) return Fill::of(ink(c));
        return o;
    }
    static Line line(const IwaStroke &k)
    {
        Line l;
        if (k.width <= 0) return l;
        l.fill = Fill::of(k.ink.isValid() ? ink(k.ink) : Ink::of(QColor(Qt::black))), l.width = float(k.width);
        if (k.dashed) l.dash = QStringLiteral("dash");
        return l;
    }
    static Line::End end(const Msg &e)
    {
        const QString n = e.str(5).toLower();
        if (!e.there() || n.isEmpty() || n.contains(QLatin1String("none"))) return Line::Plain;
        if (n.contains(QLatin1String("circle"))) return Line::Oval;
        if (n.contains(QLatin1String("diamond")) || n.contains(QLatin1String("square"))) return Line::Diamond;
        return n.contains(QLatin1String("filled")) ? Line::Triangle : Line::Arrow;
    }

    // ── words ──────────────────────────────────────────────────

    static Look look(const IwaLook &l, const QString &link = {})
    {
        Look o;
        o.set = Look::Size | Look::Bold | Look::Italic | Look::Under | Look::Strike;
        o.size = float(l.size), o.bold = l.bold, o.italic = l.italic, o.under = l.under, o.strike = l.strike;
        if (!l.font.isEmpty()) o.set |= Look::Font, o.font = l.font;
        if (l.ink.isValid()) o.set |= Look::Colour, o.ink = ink(l.ink);
        if (l.back.isValid() && l.back.alpha() > 0) o.set |= Look::Mark, o.mark = ink(l.back);
        if (l.raise) o.set |= Look::Base, o.base = l.raise > 0 ? .3f : -.25f;
        if (l.caps) o.set |= Look::Caps, o.caps = l.caps == 1 ? 2 : 1;
        if (!link.isEmpty() && safeLink(link) && !link.startsWith(QLatin1String("slide:"))) o.link = link;
        return o;
    }
    static Stance stance(const IwaPara &p, const IwaMark *mark)
    {
        Stance s;
        s.set = Stance::Align | Stance::Left | Stance::Indent | Stance::Bullet | Stance::Spacing | Stance::Before | Stance::After;
        s.align = p.align == 1 ? Stance::ToRight : p.align == 2 ? Stance::Centre : p.align == 3 ? Stance::Justify : Stance::ToLeft;
        // Over nothing is a part of the line, and under it points.
        s.before = float(-qBound(0., p.before, 400.)), s.after = float(-qBound(0., p.after, 400.));
        s.spacing = p.spaced == 0 && p.spacing > .2 && p.spacing < 10 ? float(p.spacing) : 1;
        if (mark && mark->kind) {
            s.left = float(mark->left), s.indent = float(-mark->hang);
            if (mark->kind == 3) {
                static const char *const kinds[] = {"arabic", "romanUc", "romanLc", "alphaUc", "alphaLc"}, *const ends[] = {"Period", "ParenBoth", "ParenR"};
                const int n = mark->number < 15 ? mark->number : 0;
                s.marks = Stance::Number, s.numbering = QLatin1String(kinds[n / 3]) + QLatin1String(ends[n % 3]);
            } else s.marks = Stance::Sign, s.sign = mark->kind == 2 && !mark->sign.isEmpty() ? mark->sign.left(2) : QStringLiteral("•");
        } else {
            s.marks = Stance::NoMark;
            s.left = float(qBound(0., p.left, 1000.)), s.indent = float(qBound(-1000., p.first - p.left, 1000.));
        }
        return s;
    }
    QVector<Para> paras(const QVector<IwaBlock> &text)
    {
        QVector<Para> out_;
        for (const IwaBlock &b : text) {
            if (out_.size() >= 20000) break;
            Para p;
            p.level = qBound(0, b.level, LEVELS - 1);
            p.stance = stance(b.p, b.level < b.marks.size() ? &b.marks[b.level] : nullptr);
            p.end = look(b.p.look);
            for (const IwaRun &r : b.runs) {
                Run q;
                q.look = look(r.look, r.link), q.text = r.text;
                if (r.thing) {
                    const int t = file.type(r.thing);
                    if (t != 22 && t != 2043 && t != 14 && t != 2009) continue;
                    q.field = QStringLiteral("slidenum"), q.text = QStringLiteral("1");
                }
                p.runs << q;
            }
            out_ << p;
        }
        return out_;
    }
    /** What the text of a box says of the box: 11 of its style. */
    void frame(const QVector<Msg> &style, Words *w)
    {
        w->set = Words::Inset | Words::Anchor | Words::Wrap | Words::FitS;
        w->l = w->t = w->r = w->b = 4;
        for (auto i = style.crbegin(); i != style.crend(); ++i) {
            const Msg p = i->at(11);
            if (p.has(1)) w->fit = p.flag(1) ? Words::Shrink : Words::Fixed;
            if (p.has(2)) w->anchor = quint8(qMin<quint64>(p.num(2), 2));
            if (const Msg q = p.at(6); q.there()) w->l = float(qBound(0., q.real(1), 500.)), w->t = float(qBound(0., q.real(2), 500.)), w->r = float(qBound(0., q.real(3), 500.)), w->b = float(qBound(0., q.real(4), 500.));
            if (const Msg c = p.at(4).at(1); c.there()) { w->columns = qBound(1, c.whole(1, 1), 9), w->gutter = w->columns > 1 ? 24 : 0; if (w->columns > 1) w->set |= Words::Columns; }
            if (p.flag(8) || p.flag(11)) w->turn = QStringLiteral("vert"), w->set |= Words::Turn;
        }
    }

    // ── shapes ─────────────────────────────────────────────────

    static void box(const Msg &g, const QPointF &from, Element *e)
    {
        e->box = QRectF(point(g.at(1)) + from, sizeOf(g.at(2)));
        e->angle = float(std::fmod(3600 - std::fmod(g.real(4), 360), 360));
        const quint64 f = g.num(3);
        e->flipH = f & 4, e->flipV = f & 8;
    }
    static bool near(double a, double b) { return std::abs(a - b) < .02; }

    void path(const Msg &source, Element *e)
    {
        if (source.flag(1)) e->flipH = !e->flipH;
        if (source.flag(2)) e->flipV = !e->flipV;
        if (const Msg p = source.at(3); p.there()) {
            const int n = qBound(3, int(p.at(2).real(1, 5)), 32);
            switch (p.num(1)) {
            case 0: e->geom = QStringLiteral("leftArrow"); return;
            case 1: e->geom = QStringLiteral("rightArrow"); return;
            case 10: e->geom = QStringLiteral("leftRightArrow"); return;
            case 100: e->geom = QStringLiteral("star%1").arg(n); if (!knownShape(e->geom)) e->geom = QStringLiteral("star5"); return;
            case 200: e->geom = QStringLiteral("plus"); return;
            }
            return;
        }
        if (const Msg p = source.at(4); p.there()) {
            const double v = p.real(2);
            if (p.num(1) == 2) { e->geom = QStringLiteral("chevron"); return; }
            if (p.num(1) == 0) {
                const QSizeF z = sizeOf(p.at(3));
                const double least = qMin(z.width(), z.height());
                if (v <= 0 || least <= 0) return;
                e->geom = QStringLiteral("roundRect"), e->setKnob("adj", qBound(0., v / least, .5) * 100000);
                return;
            }
            Stroke k;
            const int n = qBound(3, int(v), 50);
            for (int i = 0; i < n; ++i) { Stroke::Step q; q.what = i ? Stroke::To : Stroke::Move, q.x = float(.5 + .5 * std::sin(2 * M_PI * i / n)), q.y = float(.5 - .5 * std::cos(2 * M_PI * i / n)); k.steps << q; }
            k.steps << Stroke::Step{Stroke::Close};
            e->geom.clear(), e->strokes = {k};
            return;
        }
        if (const Msg c = source.at(6); c.there()) { e->geom = QStringLiteral("wedgeRoundRectCallout"); return; }

        // Drawn: straight and bent lines from one place to the next.
        Stroke k;
        const auto add = [&](Stroke::What w, const QPointF &p = {}, const QPointF &a = {}, const QPointF &b = {}) { if (k.steps.size() < 200000) k.steps << Stroke::Step{w, float(p.x()), float(p.y()), float(a.x()), float(a.y()), float(b.x()), float(b.y())}; };
        QPointF now;
        Msg bezier = source.at(5);
        if (const Msg c = source.at(7); c.there()) bezier = c.at(1);
        if (const Msg d = source.at(8); d.there()) {
            k.size = sizeOf(d.at(2));
            for (const Msg &sub : d.all(1)) {
                const QVector<Msg> nodes = sub.all(1);
                for (qsizetype i = 0; i < nodes.size(); ++i) {
                    const QPointF p = point(nodes[i].at(2));
                    if (!i) add(Stroke::Move, p);
                    else add(Stroke::Cubic, p, point(nodes[i - 1].at(3)), point(nodes[i].at(1)));
                }
                if (sub.flag(2) && nodes.size() > 1) add(Stroke::Cubic, point(nodes[0].at(2)), point(nodes.last().at(3)), point(nodes[0].at(1))), add(Stroke::Close);
            }
        } else if (bezier.there()) {
            k.size = sizeOf(bezier.at(2));
            for (const Msg &s : bezier.at(3).all(1)) {
                const QVector<Msg> p = s.all(2);
                const auto at = [&](int i) { return point(p.value(i)); };
                switch (s.num(1)) {
                case 1: add(Stroke::Move, now = at(0)); break;
                case 2: add(Stroke::To, now = at(0)); break;
                case 3: add(Stroke::Cubic, at(1), now + (at(0) - now) * 2 / 3, at(1) + (at(0) - at(1)) * 2 / 3), now = at(1); break;
                case 4: add(Stroke::Cubic, at(2), at(0), at(1)), now = at(2); break;
                case 5: add(Stroke::Close); break;
                }
            }
        } else return;
        // One that goes nowhere is straight, however it is written.
        for (qsizetype i = 1; i < k.steps.size(); ++i) {
            Stroke::Step &q = k.steps[i];
            const Stroke::Step &b = k.steps[i - 1];
            if (q.what == Stroke::Cubic && b.what != Stroke::Close && near(q.x1, b.x) && near(q.y1, b.y) && near(q.x2, q.x) && near(q.y2, q.y)) q = Stroke::Step{Stroke::To, q.x, q.y};
        }
        QVector<QPointF> on;
        bool bent = false, closed = false;
        int moves = 0;
        for (const Stroke::Step &q : std::as_const(k.steps)) { bent |= q.what == Stroke::Cubic, closed |= q.what == Stroke::Close, moves += q.what == Stroke::Move; if (q.what != Stroke::Close) on << QPointF(q.x, q.y); }
        if (on.size() < 2) return;
        const QSizeF z(qMax(k.size.width(), 1e-3), qMax(k.size.height(), 1e-3));
        if (on.size() == 2 && !closed && !bent) {
            // A line goes from one corner of its box to the other.
            const double sx = k.size.width() > .01 ? e->box.width() / z.width() : 1, sy = k.size.height() > .01 ? e->box.height() / z.height() : 1;
            const QPointF a(on[0].x() * sx, on[0].y() * sy), b(on[1].x() * sx, on[1].y() * sy);
            const QPointF corner = e->box.topLeft();
            e->geom = QStringLiteral("line");
            e->box = QRectF(corner + a, corner + b).normalized();
            e->flipH ^= b.x() < a.x(), e->flipV ^= b.y() < a.y();
            return;
        }
        if (moves == 1 && closed && !bent && (on.size() == 4 || (on.size() == 5 && on[0] == on[4]))) {
            bool corners = true;
            for (int i = 0; i < 4; ++i) corners &= (near(on[i].x() / z.width(), 0) || near(on[i].x() / z.width(), 1)) && (near(on[i].y() / z.height(), 0) || near(on[i].y() / z.height(), 1)) && !(near(on[i].x(), on[(i + 1) % 4].x()) && near(on[i].y(), on[(i + 1) % 4].y())) && (near(on[i].x(), on[(i + 1) % 4].x()) || near(on[i].y(), on[(i + 1) % 4].y()));
            if (corners) return;                // a box, as it is from the start
        }
        if (moves == 1 && closed && on.size() == 5 && on[0] == on[4] && std::count_if(k.steps.cbegin(), k.steps.cend(), [](const Stroke::Step &q) { return q.what == Stroke::Cubic; }) == 4) {
            // An oval touches the middle of each side, and is round between them.
            bool oval = true;
            QPointF was = on[0];
            for (const Stroke::Step &q : std::as_const(k.steps)) {
                if (q.what != Stroke::Cubic) continue;
                const QPointF mid((was.x() + 3 * q.x1 + 3 * q.x2 + q.x) / 8 / z.width() - .5, (was.y() + 3 * q.y1 + 3 * q.y2 + q.y) / 8 / z.height() - .5), at(q.x / z.width() - .5, q.y / z.height() - .5);
                oval &= near(std::hypot(mid.x(), mid.y()), .5) && near(std::hypot(at.x(), at.y()), .5);
                was = QPointF(q.x, q.y);
            }
            if (oval) { e->geom = QStringLiteral("ellipse"); return; }
        }
        k.size = z;
        k.filled = closed;
        e->geom.clear(), e->strokes = {k};
    }
    static void shadow(const Msg &q, Element *e)
    {
        if (!q.there()) return;
        e->shadow = Shadow();
        if (!q.flag(6) && q.has(6)) return;
        QColor c = Iwa::color(q.at(1));
        if (!c.isValid()) c = Qt::black;
        c.setAlphaF(float(qBound(0., c.alphaF() * q.real(5, 1), 1.)));
        e->shadow.on = true, e->shadow.ink = Ink::of(c);
        e->shadow.dist = float(qBound(0., q.real(3, 5), 200.)), e->shadow.blur = float(qBound(0., double(q.whole(4, 1)), 200.));
        e->shadow.angle = float(std::fmod(3600 - std::fmod(q.real(2, 315), 360), 360));
    }

    /** `info`: with words in it, or only a shape. */
    bool shape(quint64 id, const QPointF &from, Element *e)
    {
        Msg t = file.get(id);
        const int type = file.type(id);
        if (type == 7 || type == 12) t = t.at(1);
        const Msg drawn = type == Iwa::Line || type == 3004 ? type == Iwa::Line ? t.at(1) : t : t.at(1);
        box(drawn.at(1).at(1), from, e);
        common(drawn.at(1), e);
        QVector<Msg> looks, words;              // as a shape, and as a box for words
        const int style = file.type(drawn.ref(2));
        const QVector<Msg> up = file.chain(drawn.ref(2), style == 2025 ? 2 : 1);
        for (const Msg &q : up) { if (style == 2025) words << q, looks << q.at(1); else looks << q; }
        Line l;
        Msg head, tail;
        for (auto i = looks.crbegin(); i != looks.crend(); ++i) {
            const Msg p = i->at(11);
            if (const Msg f = p.at(1); f.there()) e->fill = fill(f);
            if (const Msg k = p.at(2); k.there()) l = line(Iwa::stroke(k));
            if (p.has(3)) e->opacity = float(qBound(0., p.real(3), 1.));
            shadow(p.at(4), e);
            if (p.at(6).there()) head = p.at(6);
            if (p.at(7).there()) tail = p.at(7);
        }
        path(drawn.at(3), e);
        e->line = l;
        if (e->isLine() || (!e->strokes.isEmpty() && !e->strokes[0].filled)) {
            e->fill = Fill();
            e->line.head = end(drawn.at(5).there() ? drawn.at(5) : tail), e->line.tail = end(drawn.at(4).there() ? drawn.at(4) : head);
        }
        const quint64 storage = t.ref(4) ? t.ref(4) : t.ref(2);
        if (type != Iwa::Line && type != 3004 && storage) {
            Words &w = e->words;
            frame(words, &w);
            w.paras = paras(file.text(storage));
            e->isText = t.flag(6) || type == 7 || type == 12;
            // A box that grows with its words may not say how high it is.
            if (e->box.height() < 1 && !w.empty()) e->box.setHeight(qMax(20., double(w.paras.size()) * (w.paras[0].runs.isEmpty() ? 18 : w.paras[0].runs[0].look.size) * 1.25)), w.fit = Words::Grow;
            else if (t.flag(6) && w.fit == Words::Fixed) w.fit = Words::Grow;
        }
        if (e->words.paras.isEmpty()) e->words.paras << Para();
        return true;
    }
    static void common(const Msg &drawable, Element *e)
    {
        const QString link = drawable.str(4).left(4000);
        if (safeLink(link) && !link.startsWith(QLatin1String("slide:"))) e->link = link;
        e->locked = drawable.flag(5), e->alt = drawable.str(8).left(2000);
    }

    bool picture(quint64 id, const QPointF &from, Element *e)
    {
        const Msg t = file.get(id);
        const bool film = file.type(id) == Iwa::Movie;
        box(t.at(1).at(1), from, e);
        common(t.at(1), e);
        if (film) {
            lose("Films and sounds: a picture of them stays");
            e->media = media(t.ref(15) ? t.ref(15) : t.ref(16));
        } else {
            e->media = media(t.ref(11) ? t.ref(11) : t.ref(13));
            if (!e->media && t.ref(12)) e->media = media(t.ref(12));
        }
        if (!e->media) return false;
        e->kind = Element::Picture;
        const QVector<Msg> up = file.chain(t.ref(film ? 19 : 3));
        for (auto i = up.crbegin(); i != up.crend(); ++i) {
            const Msg p = i->at(11);
            if (const Msg k = p.at(1); k.there()) e->line = line(Iwa::stroke(k));
            if (p.has(2)) e->opacity = float(qBound(0., p.real(2), 1.));
            shadow(p.at(3), e);
        }
        // What is seen of it: a box within its own.
        if (const Msg mask = file.get(film ? 0 : t.ref(5)); mask.there()) {
            const Msg g = mask.at(1).at(1);
            const QRectF seen = QRectF(point(g.at(1)), sizeOf(g.at(2))) & QRectF({}, e->box.size());
            const QSizeF whole = e->box.size();
            if (seen.width() > .5 && seen.height() > .5 && whole.width() > 0 && whole.height() > 0) {
                e->crop = QRectF(seen.x() / whole.width(), seen.y() / whole.height(), seen.width() / whole.width(), seen.height() / whole.height()) & QRectF(0, 0, 1, 1);
                QPointF off = seen.center() - QPointF(whole.width() / 2, whole.height() / 2);
                if (e->flipH) off.rx() = -off.x();
                if (e->flipV) off.ry() = -off.y();
                QTransform turn;
                turn.rotate(e->angle);
                QRectF to(QPointF(), seen.size());
                to.moveCenter(e->box.center() + turn.map(off));
                e->box = to;
            }
        }
        return true;
    }

    bool table(quint64 id, const QPointF &from, Element *e)
    {
        QString why;
        const IwaTable t = file.table(id, &why);
        if (!why.isEmpty() || t.old || t.rows > 1000 || t.cols > 100) { lose("Some tables"); return false; }
        Msg info = file.get(id);
        if (file.type(id) == 6007) info = info.at(1);
        box(info.at(1).at(1), from, e);
        common(info.at(1), e);
        e->angle = 0, e->flipH = e->flipV = false;
        e->kind = Element::Grid;
        Table *g = new Table;
        e->table = QSharedDataPointer<Table>(g);
        g->head = t.headRows > 0;
        double w = 0, h = 0;
        for (const double v : t.widths) g->cols << float(v), w += v;
        for (const double v : t.heights) g->rows << float(v), h += v;
        g->cells.resize(qsizetype(t.rows) * t.cols);
        for (int r = 0; r < t.rows; ++r) for (int c = 0; c < t.cols; ++c) {
            Cell &k = g->at(r, c);
            if (const auto s = t.sides.constFind(quint64(r) << 32 | quint32(c)); s != t.sides.cend()) for (int i = 0; i < 4; ++i) k.side[i] = line(s->at[i]);
            const IwaCell *x = t.at(r, c);
            if (!x) continue;
            k.fill = x->fill.isValid() && x->fill.alpha() > 0 ? Fill::of(ink(x->fill)) : Fill();
            k.words.set = Words::Anchor | Words::Inset, k.words.anchor = quint8(x->anchor), k.words.l = k.words.t = k.words.r = k.words.b = 4;
            k.words.paras = paras(x->words());
            if (k.words.paras.isEmpty()) { Para p; p.end = look(x->p ? x->p->look : IwaLook()); k.words.paras << p; }
        }
        for (const IwaTable::Join &j : t.joins) {
            bool free = true;
            for (int r = j.r; r < j.r + j.down; ++r) for (int c = j.c; c < j.c + j.across; ++c) free &= !g->at(r, c).covered && g->at(r, c).across == 1 && g->at(r, c).down == 1;
            if (!free) continue;
            for (int r = j.r; r < j.r + j.down; ++r) for (int c = j.c; c < j.c + j.across; ++c) g->at(r, c).covered = r != j.r || c != j.c;
            g->at(j.r, j.c).across = j.across, g->at(j.r, j.c).down = j.down;
        }
        e->box.setSize({w, h});
        return true;
    }

    /** `role`: what it is for, if the slide has a place for it. */
    void thing(quint64 id, const QPointF &from, const QString &role, QVector<Element> *to, int deep)
    {
        if (!id || deep > MAX_DEEP || to->size() >= MAX_ELEMENTS || ++count > 400000) return;
        Element e;
        const int type = file.type(id);
        bool ok = false;
        switch (type) {
        case Iwa::Shape: case Iwa::Line: case 3004: case 7: case 12: ok = shape(id, from, &e); break;
        case Iwa::Image: case Iwa::Movie: ok = picture(id, from, &e); break;
        case Iwa::Table: case 6007: ok = table(id, from, &e); break;
        case Iwa::Chart: lose("Charts"); break;
        case Iwa::Group: {
            const Msg g = file.get(id);
            box(g.at(1).at(1), from, &e);
            common(g.at(1), &e);
            e.kind = Element::Group;
            within << id;
            for (const quint64 k : g.refs(2)) if (!within.contains(k)) thing(k, e.box.topLeft(), {}, &e.parts, deep + 1);
            within.removeLast();
            ok = !e.parts.isEmpty();
            if (ok && e.box.isEmpty()) e.box = around(e.parts);
            break;
        }
        default: break;
        }
        if (!ok) return;
        e.id = ++ids;
        e.box = QRectF(qBound(-20000., e.box.x(), 20000.), qBound(-20000., e.box.y(), 20000.), qBound(0., e.box.width(), 20000.), qBound(0., e.box.height(), 20000.));
        if (!role.isEmpty()) {
            if (role != QLatin1String("sldNum") && e.words.empty()) return;
            e.role = role, e.index = role == QLatin1String("body") ? 1 : role == QLatin1String("sldNum") ? 12 : 0;
        }
        *to << e;
    }

    struct Page { Fill ground; bool grounded = false, title = true, body = true, number = false; };
    Page page(const Msg &slide)
    {
        Page p;
        const QVector<Msg> up = file.chain(slide.ref(1));
        for (auto i = up.crbegin(); i != up.crend(); ++i) {
            const Msg q = i->at(11);
            if (const Msg f = q.at(1); f.there()) p.ground = fill(f), p.grounded = true;
            if (q.has(4)) p.title = q.flag(4);
            if (q.has(5)) p.body = q.flag(5);
            if (q.has(6)) p.number = q.flag(6);
        }
        return p;
    }
    /** All that is on one, from the back to the front. */
    void on(const Msg &slide, const Page &p, QVector<Element> *to, bool places)
    {
        const quint64 title = slide.ref(5), body = slide.ref(6), number = slide.ref(20), object = slide.ref(30);
        QVector<quint64> order = slide.refs(42);
        for (const quint64 k : slide.refs(7)) if (!order.contains(k)) order << k;
        for (const quint64 k : {title, body}) if (k && !order.contains(k)) order << k;
        if (number && !order.contains(number)) order << number;
        QSet<quint64> been;
        for (const quint64 k : std::as_const(order)) {
            if (been.contains(k) || k == object) continue;
            been << k;
            const bool place = k == title || k == body || k == number;
            if (place && (!places || (k == title && !p.title) || (k == body && !p.body) || (k == number && !p.number))) continue;
            thing(k, {}, k == title ? QStringLiteral("title") : k == body ? QStringLiteral("body") : k == number ? QStringLiteral("sldNum") : QString(), to, 0);
        }
    }

    int layoutOf(quint64 id)
    {
        const auto had = layouts.constFind(id);
        if (had != layouts.cend()) return *had;
        const Msg t = file.get(id);
        Layout l;
        l.name = t.str(10).simplified().left(100);
        if (l.name.isEmpty()) l.name = QStringLiteral("Layout %1").arg(layouts.size() + 1);
        const Page p = page(t);
        l.grounded = p.grounded, l.ground = p.ground;
        on(t, p, &l.elements, false);
        // Where words go that are still to be written.
        const auto place = [&](quint64 k, const QString &role, bool shown) {
            if (!k || !shown) return;
            Element e;
            if (!shape(k, {}, &e)) return;
            e.id = ++ids, e.role = role, e.index = role == QLatin1String("body") ? 1 : 0;
            const QVector<IwaBlock> text = file.text(file.get(k).at(1).ref(4) ? file.get(k).at(1).ref(4) : file.get(k).at(1).ref(2));
            IwaPara usual = text.isEmpty() ? IwaPara() : text[0].p;
            QVector<IwaMark> marks = text.isEmpty() ? QVector<IwaMark>() : text[0].marks;
            const QVector<quint64> each = role == QLatin1String("body") ? t.refs(31) : QVector<quint64>();
            for (int i = 0; i < LEVELS; ++i) {
                const IwaPara q = i < each.size() && each[i] ? file.para(each[i]) : usual;
                e.words.levels << Level{stance(q, i < marks.size() ? &marks[i] : nullptr), look(q.look)};
            }
            e.words.paras = {Para()};
            e.isText = true;
            l.elements << e;
            (role == QLatin1String("title") ? m->title : m->body) = e.words.levels;
        };
        place(t.ref(5), QStringLiteral("title"), p.title);
        place(t.ref(6), QStringLiteral("body"), p.body);
        l.type = p.title && t.ref(5) ? p.body && t.ref(6) ? QStringLiteral("obj") : QStringLiteral("titleOnly") : QStringLiteral("blank");
        m->layouts << l;
        layouts.insert(id, int(m->layouts.size()) - 1);
        return int(m->layouts.size()) - 1;
    }

    void nodes(quint64 id, QVector<quint64> *to, int deep, QSet<quint64> *been) const
    {
        if (deep > 20 || been->contains(id) || to->size() > MAX_SLIDES) return;
        been->insert(id);
        const Msg n = file.get(id);
        if (n.ref(2)) *to << id;
        for (const quint64 k : n.refs(1)) nodes(k, to, deep + 1, been);
    }

    QString read(const QString &path)
    {
        if (const QString why = file.open(path); !why.isEmpty()) return why;
        Msg show;
        for (const quint64 id : file.of(1)) if (const quint64 k = file.get(id).ref(2); file.type(k) == 2) show = file.get(k);
        if (!show.there()) return QStringLiteral("There is no presentation in this file");
        const QSizeF z = sizeOf(show.at(4));
        out.size = z.width() < 72 || z.height() < 72 ? QSizeF(1024, 768) : QSizeF(qMin(z.width(), 8000.), qMin(z.height(), 8000.));

        MasterP master(new Master(*makeTheme(QStringLiteral("paper"), out.size)));
        m = master.data();
        m->stamp = newStamp(), m->key.clear(), m->name = QStringLiteral("Theme"), m->elements.clear(), m->layouts.clear();

        QVector<quint64> all;
        QSet<quint64> been;
        const Msg tree = show.at(3);
        for (const quint64 k : tree.refs(2)) nodes(k, &all, 0, &been);
        if (all.isEmpty()) nodes(tree.ref(1), &all, 0, &been);
        if (all.size() > MAX_SLIDES) all.resize(MAX_SLIDES);
        bool moves = false, goes = false;
        for (const quint64 k : std::as_const(all)) {
            const Msg node = file.get(k), t = file.get(node.ref(2));
            if (!t.there()) { lose("Some slides, which could not be read"); continue; }
            SlideP s(new Slide);
            s->layout = layoutOf(t.ref(17));
            ids = 1;
            const Page p = page(t);
            if (p.grounded && !(p.ground == m->layouts[s->layout].ground)) s->grounded = true, s->ground = p.ground;
            on(t, p, &s->elements, true);
            s->hidden = node.flag(4);
            s->nextId = ids + 1;
            QStringList notes;
            if (const quint64 n = file.get(t.ref(27)).ref(1)) for (const IwaBlock &b : file.text(n)) notes << b.text();
            s->notes = notes.join(u'\n').trimmed();
            moves |= !t.refs(2).isEmpty();
            const Msg go = t.at(4).at(2);
            const Msg how = go.at(8);
            const QString effect = how.there() ? how.str(2) : go.str(2);
            if (!effect.isEmpty() && !effect.endsWith(QLatin1String("none"), Qt::CaseInsensitive)) {
                s->transition.kind = effect.contains(QLatin1String("dissolve"), Qt::CaseInsensitive) || effect.contains(QLatin1String("fade"), Qt::CaseInsensitive) ? Transition::Fade : effect.contains(QLatin1String("push"), Qt::CaseInsensitive) ? Transition::Push : effect.contains(QLatin1String("magic"), Qt::CaseInsensitive) ? Transition::Morph : Transition::Fade;
                s->transition.ms = 600;
                goes = true;
            }
            out.slides << s;
        }
        if (moves) lose("Things that move one by one: all of a slide comes at once");
        if (goes) lose("How one slide goes to the next: something like it takes its place");
        if (out.slides.isEmpty()) return QStringLiteral("There are no slides in this file");

        // The theme is what the first slides look like.
        const Layout &first = m->layouts[out.slides[0]->layout];
        if (first.ground.kind == Fill::Solid && first.ground.ink.kind == Ink::Rgb) m->ground = first.ground, m->colours[Bg1] = first.ground.ink.rgb | 0xff000000u;
        m->colours[Tx1] = qGray(m->colours[Bg1]) < 128 ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
        if (!m->title.isEmpty() && !m->title[0].r.font.isEmpty()) m->headFont = m->title[0].r.font;
        if (!m->body.isEmpty() && !m->body[0].r.font.isEmpty()) m->bodyFont = m->body[0].r.font;
        out.masters << master;
        m = nullptr;
        return {};
    }
};

} // namespace

QString readKey(const QString &path, State *out, QStringList *losses)
{
    State s;
    Reader r{s, losses, {}, {}, {}, nullptr, 1, 0, {}};
    const QString why = r.read(path);
    if (why.isEmpty()) *out = s;
    return why;
}

} // namespace deck
