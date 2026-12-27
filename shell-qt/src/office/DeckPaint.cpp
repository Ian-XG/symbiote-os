#include "DeckPaint.h"

#include <QBuffer>
#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QLocale>
#include <QPaintEngine>
#include <QPdfWriter>

namespace deck {

static constexpr double FINE = 10;              // steps to the point in which text is measured

// ── letters ────────────────────────────────────────────────────────────────

/* The font a file asks for is often not here. What stands in for it is as wide
 * as it, or is made so, or every line would break somewhere else. */
static QPair<QString, double> standIn(const QString &wanted)
{
    static QMutex lock;
    static QHash<QString, QPair<QString, double>> known;
    QMutexLocker hold(&lock);
    if (const auto it = known.constFind(wanted); it != known.constEnd())
        return *it;
    const auto here = [](const QString &f) { return QFontDatabase::hasFamily(f); };
    QPair<QString, double> out{wanted, 1};
    if (wanted.isEmpty() || !here(wanted)) {
        const QString w = wanted.toLower();
        struct Row { const char *name; const char *twin; double inter; };
        static const Row rows[] = {
            {"calibri light", "Carlito", .885}, {"calibri", "Carlito", .885}, {"aptos", "Aptos", .94}, {"arial narrow", "Liberation Sans Narrow", .78},
            {"arial", "Liberation Sans", .945}, {"helvetica", "Liberation Sans", .945}, {"segoe ui", "Selawik", .93}, {"tahoma", "DejaVu Sans Condensed", .92},
            {"gill sans", "Gillius ADF", .87}, {"century gothic", "", .99}, {"trebuchet", "Fira Sans", .93}, {"corbel", "", .87}, {"candara", "", .88},
        };
        static const char *serifs[][2] = {{"cambria", "Caladea"}, {"times", "Liberation Serif"}, {"georgia", "Gelasio"}, {"garamond", "EB Garamond"},
                                          {"palatino", "TeX Gyre Pagella"}, {"book antiqua", "TeX Gyre Pagella"}, {"constantia", "Gelasio"}, {"serif", "Liberation Serif"}};
        static const char *monos[] = {"consol", "courier", "mono", "code", "menlo", "terminal"};
        out = {QStringLiteral("Inter"), .94};
        bool done = false;
        for (const char *m : monos)
            if (w.contains(QLatin1String(m)) && !done) {
                const QString l = QStringLiteral("Liberation Mono");
                out = here(l) && w.contains(QLatin1String("courier")) ? qMakePair(l, 1.) : qMakePair(QStringLiteral("JetBrains Mono"), .93);
                done = true;
            }
        for (const Row &r : rows)
            if (!done && w.startsWith(QLatin1String(r.name))) {
                const QString twin = QString::fromLatin1(r.twin);
                out = !twin.isEmpty() && here(twin) ? qMakePair(twin, 1.) : qMakePair(QStringLiteral("Inter"), r.inter);
                done = true;
            }
        for (const auto &r : serifs)
            if (!done && w.contains(QLatin1String(r[0]))) {
                for (const QString &f : {QString::fromLatin1(r[1]), QStringLiteral("Liberation Serif"), QStringLiteral("DejaVu Serif")})
                    if (here(f) && !done) {
                        out = {f, f.startsWith(QLatin1String("DejaVu")) ? .87 : 1.};
                        done = true;
                    }
            }
    }
    known.insert(wanted, out);
    return out;
}

QFont fontFor(const QString &family, double size)
{
    const auto f = standIn(family);
    QFont q(f.first);
    q.setPixelSize(qBound(1, qRound(size * f.second * FINE), 40000));
    q.setHintingPreference(QFont::PreferNoHinting);
    q.setStyleStrategy(QFont::PreferAntialias);
    return q;
}

static QFont fontOf(const Scene &in, const Look &l, double scale)
{
    const double size = qBound(1.f, l.size, 1000.f) * scale;     // raised and lowered ones Qt makes smaller by itself
    QString family = in.font(l.font.isEmpty() ? QStringLiteral("+mn-lt") : l.font);
    QFont::Weight weight = l.bold ? QFont::Bold : QFont::Normal;
    // A cut that is a family of its own in one place is a weight in another.
    static const QPair<QLatin1String, QFont::Weight> cuts[] = {
        {QLatin1String(" ExtraLight"), QFont::ExtraLight}, {QLatin1String(" Thin"), QFont::Thin}, {QLatin1String(" Light"), QFont::Light},
        {QLatin1String(" SemiBold"), QFont::DemiBold}, {QLatin1String(" Semibold"), QFont::DemiBold}, {QLatin1String(" Medium"), QFont::Medium},
        {QLatin1String(" ExtraBold"), QFont::ExtraBold}, {QLatin1String(" Black"), QFont::Black}};
    for (const auto &c : cuts)
        if (family.endsWith(c.first) && family != QLatin1String("Arial Black")) {
            family.chop(c.first.size());
            weight = l.bold ? QFont::Weight(qMin(900, c.second + 300)) : c.second;
            break;
        }
    QFont f = fontFor(family, size);
    f.setWeight(weight);
    f.setItalic(l.italic);
    f.setUnderline(l.under || !l.link.isEmpty());
    f.setStrikeOut(l.strike);
    if (l.spacing != 0)
        f.setLetterSpacing(QFont::AbsoluteSpacing, l.spacing * scale * FINE);
    if (l.caps)
        f.setCapitalization(l.caps == 2 ? QFont::AllUppercase : QFont::SmallCaps);
    return f;
}

static QString roman(int n)
{
    static const struct { int v; const char *s; } parts[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"}, {50, "l"},
                                                             {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
    QString s;
    n = qBound(1, n, 3999);
    for (const auto &p : parts)
        for (; n >= p.v; n -= p.v)
            s += QLatin1String(p.s);
    return s;
}

QString numberMark(const QString &kind, int n)
{
    QString s;
    if (kind.startsWith(QLatin1String("alpha"))) {
        for (int v = qMax(1, n); v > 0; v = (v - 1) / 26)
            s.prepend(QChar(u'a' + (v - 1) % 26));
    } else if (kind.startsWith(QLatin1String("roman"))) {
        s = roman(n);
    } else {
        s = QString::number(n);
    }
    if (kind.contains(QLatin1String("Uc")))
        s = s.toUpper();
    return kind.endsWith(QLatin1String("ParenBoth")) ? u'(' + s + u')' : kind.endsWith(QLatin1String("ParenR")) ? s + u')'
         : kind.endsWith(QLatin1String("Plain")) ? s : kind.endsWith(QLatin1String("Minus")) ? u'-' + s + u'-' : s + u'.';
}

/** The marks of fonts made of pictures, as the letters they stand for. */
static QString plainSign(const QString &sign, const QString &font)
{
    if (sign.isEmpty())
        return QStringLiteral("•");
    const ushort c = sign[0].unicode() & 0xff;
    if (font.startsWith(QLatin1String("Wingdings"))) {
        switch (c) {
        case 0xa7: return QStringLiteral("▪");
        case 0xfc: return QStringLiteral("✓");
        case 0xfb: return QStringLiteral("✗");
        case 0xd8: return QStringLiteral("➢");
        case 0xe0: case 0xe8: return QStringLiteral("→");
        case 'n': return QStringLiteral("■");
        case 'l': return QStringLiteral("●");
        case 'q': case 'o': case 0xa8: return QStringLiteral("□");
        case 'v': return QStringLiteral("❖");
        case 'u': return QStringLiteral("◆");
        case 0x9f: return QStringLiteral("•");
        }
        return QStringLiteral("•");
    }
    if (font == QLatin1String("Symbol") || (sign[0].unicode() >= 0xf000 && sign[0].unicode() <= 0xf0ff))
        return c == '-' ? QStringLiteral("–") : QStringLiteral("•");
    return sign;
}

static QString shown(const Run &r, const Scene &in, bool raw)
{
    if (raw || r.field.isEmpty())
        return r.text;
    if (r.field == QLatin1String("slidenum"))
        return in.slide ? QString::number(in.number) : r.text;
    if (r.field.startsWith(QLatin1String("datetime"))) {
        const QDate d = QDate::currentDate();
        const QLocale l;
        return r.field == QLatin1String("datetime") || r.field == QLatin1String("datetime1") ? l.toString(d, QLocale::ShortFormat) : l.toString(d, QStringLiteral("d MMMM yyyy"));
    }
    return r.text;
}

/** Everything but the shrinking to fit. It is given up, too tall, once it is
    taller than `enough`: whoever only asks whether it fits need not wait. */
static std::shared_ptr<Laid> layAt(const Scene &in, const Words &words, const Levels &levels, const Words &f, const QSizeF &room, double scale, double tight, bool raw, double enough = 1e18)
{
    auto out = std::make_shared<Laid>();
    out->scale = scale;
    const int columns = qBound(1, f.columns, 16);
    const double W = qMax(1., (room.width() - (columns - 1) * f.gutter) / columns);
    int counters[LEVELS] = {}, start = 0;
    QString kinds[LEVELS];
    if (columns > 1)
        enough = 1e18;                          // it is not one below the other
    double y = 0, wide = 0;
    static const Para blank;
    const int n = qMax(1, int(words.paras.size()));
    struct Edge { double left, right; };
    for (int i = 0; i < n; ++i) {
        const Para &p = words.paras.isEmpty() ? blank : words.paras[i];
        const int level = qBound(0, p.level, LEVELS - 1);
        Level style = levels.value(level);
        if (words.levels.size() == LEVELS) {
            style.p.over(words.levels[level].p);
            style.r.over(words.levels[level].r);
        }
        style.p.over(p.stance);
        const Stance &s = style.p;

        Laid::Par par;
        par.start = start;
        par.rtl = s.rtl;
        QString text;
        QVector<QTextLayout::FormatRange> formats;
        QVector<QPair<QPair<int, int>, QString>> links;
        Look first = style.r;
        first.over(p.runs.isEmpty() ? p.end : p.runs.first().look);
        for (const Run &r : p.runs) {
            Look l = style.r;
            l.over(r.look);
            const QString t = shown(r, in, raw);
            QTextLayout::FormatRange fr;
            fr.start = text.size();
            fr.length = t.size();
            fr.format.setFont(fontOf(in, l, scale));
            QColor ink = in.colour(l.ink);
            if (!l.link.isEmpty() && !(r.look.set & Look::Colour))
                ink = in.colour(Ink::of(Hlink));
            fr.format.setForeground(ink);
            if (l.mark.kind != Ink::None && l.set & Look::Mark)
                fr.format.setBackground(in.colour(l.mark));
            if (l.base != 0)
                fr.format.setVerticalAlignment(l.base > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
            if (!l.link.isEmpty())
                links.append({{fr.start, fr.start + fr.length}, l.link});
            formats << fr;
            text += t;
        }
        par.size = p.size();
        start += par.size + 1;

        const QFont base = fontOf(in, first, scale);
        par.text = std::make_unique<QTextLayout>(text, base);
        par.text->setCacheEnabled(true);
        par.text->setFormats(formats);
        QTextOption o;
        o.setWrapMode(f.wrap ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::ManualWrap);
        o.setAlignment(!f.wrap ? Qt::AlignLeft : s.align == Stance::Centre ? Qt::AlignHCenter : s.align == Stance::ToRight ? Qt::AlignRight
                       : s.align == Stance::Justify ? Qt::AlignJustify : Qt::AlignLeft);
        if (s.rtl)
            o.setTextDirection(Qt::RightToLeft);
        o.setTabStopDistance(72 * FINE);
        if (!s.tabs.isEmpty()) {
            QList<qreal> t;
            for (float v : s.tabs)
                t << qMax(1.f, v - s.left) * FINE;
            o.setTabArray(t);
        }
        par.text->setTextOption(o);

        // Its number or its mark.
        double lead = s.left + s.indent;
        for (int k = level + 1; k < LEVELS; ++k)
            counters[k] = 0;
        if (s.marks == Stance::Number && (!text.isEmpty() || raw)) {
            if (kinds[level] != s.numbering)
                counters[level] = 0;
            kinds[level] = s.numbering;
            counters[level] = counters[level] ? counters[level] + 1 : qMax(1, s.from);
            par.mark = numberMark(s.numbering, counters[level]);
        } else {
            if (!text.isEmpty())
                counters[level] = 0;
            if (s.marks == Stance::Sign && (!text.isEmpty() || raw))
                par.mark = plainSign(s.sign, s.signFont);
        }
        if (!par.mark.isEmpty()) {
            Look ml = first;
            ml.under = ml.strike = false;
            ml.link.clear();
            ml.base = 0;
            ml.caps = 0;
            if (s.marks == Stance::Sign) {
                ml.italic = false;
                if (!s.signFont.isEmpty() && s.signFont != QLatin1String("Symbol") && !s.signFont.startsWith(QLatin1String("Wingdings")))
                    ml.font = s.signFont;
            }
            ml.size = s.signSize < 0 ? -s.signSize : ml.size * qBound(.25f, s.signSize, 4.f);
            par.markFont = fontOf(in, ml, scale);
            par.markInk = in.colour(s.set & Stance::BulletInk && s.signInk.kind != Ink::None ? s.signInk : ml.ink);
            const double mw = QFontMetricsF(par.markFont).horizontalAdvance(par.mark) / FINE;
            par.markAt.setX(lead);
            lead = qMax(double(s.left), lead + mw + (s.indent < 0 ? 1 : 4));
        }

        const double size = first.size * scale;
        const auto gap = [&](float v) { return v < 0 ? -v * tight : v * size * 1.2 * tight; };
        if (i)
            y += gap(s.before);
        par.text->beginLayout();
        for (int k = 0;; ++k) {
            QTextLine line = par.text->createLine();
            if (!line.isValid())
                break;
            const double left = qMax(0., k ? double(s.left) : lead);
            line.setLeadingIncluded(false);
            line.setLineWidth(f.wrap ? qMax(1., W - left) * FINE : 1e7);
            const double up = line.ascent() / FINE, h = (line.ascent() + line.descent()) / FINE;
            const double pct = s.spacing > 0 ? s.spacing * (tight < 1 ? .5 + tight / 2 : 1) : 1;
            const double tall = s.spacing < 0 ? -s.spacing : h * pct;
            // What is taken away or added goes above the letters.
            double drop = s.spacing < 0 ? (tall - h) * .8 : tall - h;
            double full = tall;
            if (out->rows.isEmpty() && drop > 0) {
                full -= drop;
                drop = 0;
            }
            const double x = s.rtl ? 0 : left;
            line.setPosition(QPointF(x * FINE, (y + drop) * FINE));
            if (!k)
                par.markAt.setY(y + drop + up);
            out->rows.append({i, k, x, y, full});
            if (!f.wrap)
                wide = qMax(wide, left + line.naturalTextWidth() / FINE);
            y += full;
            if (y > enough)
                break;
        }
        par.text->endLayout();
        if (y > enough) {
            out->tall = y;
            return out;
        }
        if (i + 1 < n)
            y += gap(s.after);
        out->pars.push_back(std::move(par));
        const int row0 = int(out->rows.size()) - out->pars.back().text->lineCount();
        for (const auto &l : links) {
            const QTextLayout &t = *out->pars.back().text;
            for (int j = qMax(0, t.lineForTextPosition(l.first.first).lineNumber()); j < t.lineCount(); ++j) {
                const QTextLine line = t.lineAt(j);
                const int a = qMax(l.first.first, line.textStart()), b = qMin(l.first.second, line.textStart() + line.textLength());
                if (line.textStart() >= l.first.second)
                    break;
                if (a < b) {
                    const Laid::Row &r = out->rows[row0 + j];
                    const double x1 = line.cursorToX(a) / FINE, x2 = line.cursorToX(b) / FINE;
                    out->links.append({QRectF(qMin(x1, x2), r.y, std::fabs(x2 - x1), r.h), l.second});
                }
            }
        }
    }

    // Lines that are not to be broken: each to its side of the widest one.
    if (!f.wrap) {
        out->wide = wide;
        for (size_t i = 0; i < out->pars.size(); ++i) {
            const Para &p = words.paras.isEmpty() ? blank : words.paras[int(i)];
            Stance s = levels.value(qBound(0, p.level, LEVELS - 1)).p;
            if (words.levels.size() == LEVELS)
                s.over(words.levels[qBound(0, p.level, LEVELS - 1)].p);
            s.over(p.stance);
            QTextLayout &t = *out->pars[i].text;
            const double k = s.align == Stance::Centre ? .5 : s.align == Stance::ToRight ? 1 : 0;
            for (int j = 0; j < t.lineCount(); ++j) {
                QTextLine l = t.lineAt(j);
                const QPointF at = l.position();
                l.setPosition(QPointF(at.x() + (wide * FINE - at.x() - l.naturalTextWidth()) * k, at.y()));
            }
        }
    } else {
        out->wide = room.width();
    }

    if (columns > 1) {                          // the lines go on beside, where these end
        int c = 0;
        double top = 0, most = 0;
        for (Laid::Row &r : out->rows) {
            if (c + 1 < columns && r.y - top + r.h > room.height() + .5) {
                top = r.y;
                ++c;
            }
            const QPointF by(c * (W + f.gutter), -top);
            Laid::Par &p = out->pars[size_t(r.par)];
            QTextLine l = p.text->lineAt(r.line);
            l.setPosition(l.position() + by * FINE);
            if (!r.line)
                p.markAt += by;
            r.x += by.x();
            r.y += by.y();
            most = qMax(most, r.y + r.h);
        }
        y = most;
    }
    out->tall = y;
    return out;
}

LaidP lay(const Scene &in, const Words &words, const Levels &levels, const Words &f, const QRectF &area, bool raw)
{
    const bool lying = f.turn.contains(QLatin1String("ert")) || f.turn == QLatin1String("vert");
    QRectF a = area.adjusted(f.l, f.t, -f.r, -f.b);
    if (lying)                                  // the insets stay where they are; what turns is the text
        a = area.adjusted(f.l, f.t, -f.r, -f.b);
    QSizeF room = lying ? QSizeF(a.height(), a.width()) : a.size();
    room = room.expandedTo(QSizeF(1, 0));
    const bool shrinks = f.fit == Words::Shrink && room.height() > 4;
    const double most = room.height() + .5;
    auto t = layAt(in, words, levels, f, room, 1, 1, raw, shrinks ? most : 1e18);
    if (shrinks && t->tall > most) {
        double low = .2, high = 1;
        for (int i = 0; i < 7; ++i) {
            const double k = (low + high) / 2;
            const auto u = layAt(in, words, levels, f, room, k, qMax(.8, k), raw, most);
            if (u->tall > most) {
                high = k;
            } else {
                low = k;
                t = u;
            }
        }
        if (t->scale == 1)
            t = layAt(in, words, levels, f, room, low, .8, raw);
    }
    const double spare = room.height() - t->tall;
    const double y = f.anchor == 1 ? spare / 2 : f.anchor == 2 ? spare : 0;
    double x = 0;
    if (!f.wrap && !words.paras.isEmpty()) {    // it keeps to the side it is set to
        Stance s = levels.value(qBound(0, words.paras[0].level, LEVELS - 1)).p;
        s.over(words.paras[0].stance);
        x = (room.width() - t->wide) * (s.align == Stance::Centre ? .5 : s.align == Stance::ToRight ? 1 : 0);
    }
    QTransform m;
    if (f.turn == QLatin1String("vert270"))
        m = QTransform(0, -1, 1, 0, a.x(), a.bottom());
    else if (lying)
        m = QTransform(0, 1, -1, 0, a.right(), a.y());
    else
        m = QTransform::fromTranslate(a.x(), a.y());
    t->place = QTransform::fromTranslate(x, y) * m;
    return t;
}

LaidP lay(const Scene &in, const Element &e, bool raw)
{
    return lay(in, e.words, in.levels(e), in.frame(e), wordsIn(e, e.box.size()), raw);
}

void Laid::draw(QPainter &p) const
{
    p.save();
    p.setTransform(place, true);
    p.scale(1 / FINE, 1 / FINE);
    for (const Par &q : pars) {
        q.text->draw(&p, QPointF(0, 0));
        if (!q.mark.isEmpty()) {
            p.setFont(q.markFont);
            p.setPen(q.markInk);
            double x = q.markAt.x();
            if (q.rtl)
                x = wide - x - QFontMetricsF(q.markFont).horizontalAdvance(q.mark) / FINE;
            p.drawText(QPointF(x, q.markAt.y()) * FINE, q.mark);
        }
    }
    p.restore();
}

int Laid::rowOf(int pos) const
{
    int best = 0;
    for (int i = 0; i < rows.size(); ++i) {
        const Par &p = pars[size_t(rows[i].par)];
        const int from = p.start + p.text->lineAt(rows[i].line).textStart();
        if (pos >= from && pos <= p.start + p.size)
            best = i;
    }
    return best;
}

int Laid::rowStart(int row) const
{
    const Par &p = pars[size_t(rows[row].par)];
    return p.start + qMin(p.size, p.text->lineAt(rows[row].line).textStart());
}

int Laid::rowEnd(int row) const
{
    const Par &p = pars[size_t(rows[row].par)];
    const QTextLine l = p.text->lineAt(rows[row].line);
    const bool last = rows[row].line + 1 >= p.text->lineCount();
    return p.start + qMin(p.size, l.textStart() + l.textLength() - (last ? 0 : 1));
}

QRectF Laid::caret(int pos) const
{
    if (rows.isEmpty())
        return {};
    const Row &r = rows[rowOf(pos)];
    const Par &p = pars[size_t(r.par)];
    const QTextLine l = p.text->lineAt(r.line);
    const double x = l.cursorToX(qBound(0, pos - p.start, int(p.text->text().size()))) / FINE;
    const double h = (l.ascent() + l.descent()) / FINE;
    return QRectF(x, l.y() / FINE, 0, h);
}

QVector<QRectF> Laid::marked(int from, int to) const
{
    QVector<QRectF> out;
    if (from > to)
        std::swap(from, to);
    for (int i = 0; i < rows.size() && from < to; ++i) {
        const Row &r = rows[i];
        const Par &p = pars[size_t(r.par)];
        const QTextLine l = p.text->lineAt(r.line);
        const int a = p.start + l.textStart(), b = a + l.textLength();
        const bool last = r.line + 1 >= p.text->lineCount();
        if (to <= a || from >= b + (last ? 1 : 0))
            continue;
        const double x1 = l.cursorToX(qMax(from, a) - p.start) / FINE;
        double x2 = l.cursorToX(qMin(to, b) - p.start) / FINE;
        if (last && to > b)
            x2 += 4;                            // the end of the paragraph is taken too
        out << QRectF(qMin(x1, x2), r.y, qMax(1., std::fabs(x2 - x1)), r.h);
    }
    return out;
}

int Laid::at(const QPointF &q) const
{
    if (rows.isEmpty())
        return 0;
    const QPointF t = place.inverted().map(q);
    int best = 0;
    double far = 1e18;
    for (int i = 0; i < rows.size(); ++i) {
        const Row &r = rows[i];
        const double dy = t.y() < r.y ? r.y - t.y() : t.y() > r.y + r.h ? t.y() - r.y - r.h : 0;
        const QTextLine l = pars[size_t(r.par)].text->lineAt(r.line);
        const double x1 = l.x() / FINE, x2 = x1 + l.width() / FINE;
        const double dx = t.x() < x1 ? x1 - t.x() : t.x() > x2 ? t.x() - x2 : 0;
        const double d = dy * 1000 + dx;
        if (d < far) {
            far = d;
            best = i;
        }
    }
    const Row &r = rows[best];
    const Par &p = pars[size_t(r.par)];
    return qBound(rowStart(best), p.start + p.text->lineAt(r.line).xToCursor(t.x() * FINE), rowEnd(best));
}

int Laid::beside(int pos, int by, double x) const
{
    const int r = rowOf(pos) + by;
    if (r < 0 || r >= rows.size())
        return -1;
    const Par &p = pars[size_t(rows[r].par)];
    return qBound(rowStart(r), p.start + p.text->lineAt(rows[r].line).xToCursor(x * FINE), rowEnd(r));
}

int Laid::next(int pos, bool back, bool word) const
{
    for (size_t i = 0; i < pars.size(); ++i) {
        const Par &p = pars[i];
        if (pos > p.start + p.size)
            continue;
        const int o = pos - p.start;
        const auto mode = word ? QTextLayout::SkipWords : QTextLayout::SkipCharacters;
        if (back)
            return o > 0 ? p.start + qMin(p.text->previousCursorPosition(o, mode), p.size) : qMax(0, pos - 1);
        return o < p.size ? p.start + qMin(p.text->nextCursorPosition(o, mode), p.size) : i + 1 < pars.size() ? pos + 1 : pos;
    }
    return pos;
}

QString Laid::linkAt(const QPointF &q) const
{
    const QPointF t = place.inverted().map(q);
    for (const auto &l : links)
        if (l.first.contains(t))
            return l.second;
    return {};
}

// ── fills, lines, shadows ──────────────────────────────────────────────────

static double zoomOf(const QPainter &p) { return std::sqrt(std::fabs(p.worldTransform().determinant())); }
static bool onPaper(const QPainter &p) { return p.paintEngine() && p.paintEngine()->type() == QPaintEngine::Pdf; }

/** The part of a picture that is used, unpacked as large as it is needed. */
static QImage partOf(const Media &m, const QRectF &crop, const QSizeF &target, double zoom, QRectF *source)
{
    const double cw = qMax(.0005, crop.width()), ch = qMax(.0005, crop.height());
    const QSize need(int(qMin(20000., std::ceil(target.width() * zoom / cw))), int(qMin(20000., std::ceil(target.height() * zoom / ch))));
    const QImage i = m.at(need);
    *source = QRectF(crop.x() * i.width(), crop.y() * i.height(), cw * i.width(), ch * i.height());
    return i;
}

static void fillWith(QPainter &p, const Scene &in, const QPainterPath &path, const Fill &f, const QRectF &box, float lit = 0)
{
    const auto shade = [lit](QColor c) {
        if (lit == 0)
            return c;
        const auto mix = [lit](int v) { return lit > 0 ? int(v + (255 - v) * lit) : int(v * (1 + lit)); };
        return QColor(mix(c.red()), mix(c.green()), mix(c.blue()), c.alpha());
    };
    switch (f.kind) {
    case Fill::None:
        return;
    case Fill::Solid:
        p.fillPath(path, shade(in.colour(f.ink)));
        return;
    case Fill::Gradient: {
        if (f.stops.isEmpty())
            return;
        const QPointF c = box.center();
        const auto fill = [&](QGradient &g) {
            for (const Fill::Stop &s : f.stops)
                g.setColorAt(qBound(0.f, s.at, 1.f), shade(in.colour(s.ink)));
            p.fillPath(path, g);
        };
        if (f.radial) {
            QRadialGradient g(c, std::hypot(box.width(), box.height()) / 2);
            fill(g);
        } else {
            const double a = f.angle * 3.14159265358979 / 180, l = (std::fabs(box.width() * std::cos(a)) + std::fabs(box.height() * std::sin(a))) / 2;
            const QPointF d(std::cos(a) * l, std::sin(a) * l);
            QLinearGradient g(c - d, c + d);
            fill(g);
        }
        return;
    }
    case Fill::Picture: {
        if (!f.media)
            return;
        p.save();
        p.setOpacity(p.opacity() * f.alpha);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (f.tile) {
            const QImage i = f.media->at(f.media->size);
            QBrush b(i);
            const double k = f.tileScale * .75 * f.media->size.width() / qMax(1, i.width());       // 96 of its dots to the inch
            b.setTransform(QTransform(k, 0, 0, k, box.x(), box.y()));
            p.fillPath(path, b);
        } else {
            QRectF from;
            const QImage i = partOf(*f.media, f.crop, box.size(), onPaper(p) ? 3 : zoomOf(p), &from);
            const bool plain = path == [&] { QPainterPath q; q.addRect(box); return q; }();
            if (plain || onPaper(p)) {
                if (!plain)
                    p.setClipPath(path, Qt::IntersectClip);
                p.drawImage(box, i, from);
            } else if (!i.isNull() && from.width() > 0 && from.height() > 0) {
                // As a brush, since a clip has no soft edge.
                QBrush b(i);
                b.setTransform(QTransform::fromTranslate(-from.x(), -from.y()) * QTransform::fromScale(box.width() / from.width(), box.height() / from.height())
                               * QTransform::fromTranslate(box.x(), box.y()));
                p.fillPath(path, b);
            }
        }
        p.restore();
        return;
    }
    case Fill::Pattern: {
        const QColor front = in.colour(f.stops.value(0).ink), back = in.colour(f.stops.value(1).ink);
        p.fillPath(path, back);
        const QString &n = f.pattern;
        Qt::BrushStyle s = Qt::Dense5Pattern;
        if (n.startsWith(QLatin1String("pct"))) {
            const int v = n.mid(3).toInt();
            s = v < 10 ? Qt::Dense7Pattern : v < 25 ? Qt::Dense6Pattern : v < 45 ? Qt::Dense5Pattern : v < 60 ? Qt::Dense4Pattern : v < 75 ? Qt::Dense3Pattern : v < 90 ? Qt::Dense2Pattern : Qt::Dense1Pattern;
        } else if (n.contains(QLatin1String("orz"))) s = Qt::HorPattern;
        else if (n.contains(QLatin1String("ert"))) s = Qt::VerPattern;
        else if (n.contains(QLatin1String("UpDiag"))) s = Qt::BDiagPattern;
        else if (n.contains(QLatin1String("DnDiag"))) s = Qt::FDiagPattern;
        else if (n.contains(QLatin1String("rid"))) s = Qt::CrossPattern;
        else if (n.contains(QLatin1String("iamond")) || n.contains(QLatin1String("trellis"))) s = Qt::DiagCrossPattern;
        QBrush b(front, s);
        const double z = 1 / qMax(.01, zoomOf(p));
        b.setTransform(QTransform::fromScale(z, z));
        p.fillPath(path, b);
        return;
    }
    }
}

static QPen penOf(const Scene &in, const Line &l)
{
    if (l.fill.kind == Fill::None)
        return Qt::NoPen;
    const Ink &i = l.fill.kind == Fill::Solid ? l.fill.ink : l.fill.stops.value(0).ink;
    QPen pen(in.colour(i), qMax(.1f, l.width));
    pen.setCapStyle(l.roundCap ? Qt::RoundCap : Qt::FlatCap);
    pen.setJoinStyle(l.roundCap ? Qt::RoundJoin : Qt::MiterJoin);
    pen.setMiterLimit(6);
    static const QHash<QString, QVector<qreal>> dashes = {
        {"dot", {1, 3}}, {"dash", {4, 3}}, {"lgDash", {8, 3}}, {"dashDot", {4, 3, 1, 3}}, {"lgDashDot", {8, 3, 1, 3}}, {"lgDashDotDot", {8, 3, 1, 3, 1, 3}},
        {"sysDash", {3, 1}}, {"sysDot", {1, 1}}, {"sysDashDot", {3, 1, 1, 1}}, {"sysDashDotDot", {3, 1, 1, 1, 1, 1}}};
    if (const auto d = dashes.constFind(l.dash); d != dashes.constEnd()) {
        QVector<qreal> v = *d;
        if (l.roundCap)                         // the round ends are part of the length
            for (int k = 0; k < v.size(); ++k)
                v[k] = k % 2 ? v[k] + 1 : qMax(.01, v[k] - 1);
        pen.setDashPattern(v);
    }
    return pen;
}

/** The head at the end of a path, and the path cut back so as not to stick out of it. */
static void head(QPainter &p, QPainterPath &path, Line::End end, bool start, double width, const QColor &ink)
{
    if (end == Line::Plain || path.elementCount() < 2)
        return;
    const int n = path.elementCount(), a = start ? 0 : n - 1;
    const QPointF tip = path.elementAt(a);
    QPointF from = tip;
    for (int k = 1; k < n && QLineF(from, tip).length() < .01; ++k)
        from = path.elementAt(start ? k : n - 1 - k);
    const double l = QLineF(from, tip).length();
    if (l < .01)
        return;
    const QPointF d = (tip - from) / l, s(-d.y(), d.x());
    const double size = qMax(6., width * 3.6), half = size * .46;
    QPainterPath h;
    double back = size * .8;
    switch (end) {
    case Line::Triangle: h.moveTo(tip); h.lineTo(tip - d * size + s * half); h.lineTo(tip - d * size - s * half); h.closeSubpath(); break;
    case Line::Stealth: h.moveTo(tip); h.lineTo(tip - d * size * 1.15 + s * half); h.lineTo(tip - d * size * .8); h.lineTo(tip - d * size * 1.15 - s * half); h.closeSubpath(); break;
    case Line::Diamond: h.moveTo(tip + d * half); h.lineTo(tip + s * half); h.lineTo(tip - d * half); h.lineTo(tip - s * half); h.closeSubpath(); back = 0; break;
    case Line::Oval: h.addEllipse(tip, half * .9, half * .9); back = 0; break;
    default: {
        QPen pen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        QPainterPath q;
        q.moveTo(tip - d * size + s * half * 1.1);
        q.lineTo(tip - d * width * .5);
        q.lineTo(tip - d * size - s * half * 1.1);
        p.strokePath(q, pen);
        back = width * .6;
    }
    }
    if (!h.isEmpty())
        p.fillPath(h, ink);
    const QPointF to = tip - d * qMin(back, l * .95);
    path.setElementPositionAt(a, to.x(), to.y());
}

static void soften(QImage &i, int r)
{
    // Three plain averages are as good as a bell curve.
    if (r < 1)
        return;
    const int w = i.width(), h = i.height();
    QVector<uchar> line(qMax(w, h));
    const auto pass = [&](uchar *at, int step, int n) {
        int sum = 0;
        for (int k = 0; k < n; ++k)
            line[k] = at[k * step];
        for (int k = -r; k <= r; ++k)
            sum += k >= 0 && k < n ? line[k] : 0;
        for (int k = 0; k < n; ++k) {
            at[k * step] = uchar(sum / (2 * r + 1));
            sum += (k + r + 1 < n ? line[k + r + 1] : 0) - (k - r >= 0 ? line[k - r] : 0);
        }
    };
    for (int t = 0; t < 3; ++t) {
        for (int y = 0; y < h; ++y)
            pass(i.scanLine(y), 1, w);
        for (int x = 0; x < w; ++x)
            pass(i.bits() + x, i.bytesPerLine(), h);
    }
}

static void shade(QPainter &p, const Scene &in, const Shadow &s, const QRectF &box, float angle, const std::function<void(QPainter &)> &draw)
{
    const double zoom = onPaper(p) ? 2 : qBound(.05, zoomOf(p), 8.);
    const double coarse = qMin(zoom, 12 / qMax(1.f, s.blur)), margin = s.blur * 1.3 + 2;
    const QRectF area = box.adjusted(-margin, -margin, margin, margin);
    const QSize px(int(std::ceil(area.width() * coarse)), int(std::ceil(area.height() * coarse)));
    if (px.isEmpty() || qint64(px.width()) * px.height() > 30000000)
        return;
    QImage mask(px, QImage::Format_Alpha8);
    mask.fill(0);
    {
        QPainter q(&mask);
        q.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        q.scale(coarse, coarse);
        q.translate(-area.topLeft());
        draw(q);
    }
    soften(mask, qRound(s.blur * coarse * .32));
    const QColor ink = in.colour(s.ink);
    QImage out(px, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < px.height(); ++y) {
        const uchar *m = mask.constScanLine(y);
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < px.width(); ++x)
            o[x] = qPremultiply(qRgba(ink.red(), ink.green(), ink.blue(), m[x] * ink.alpha() / 255));
    }
    const double a = (s.angle - angle) * 3.14159265358979 / 180;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(area.translated(std::cos(a) * s.dist, std::sin(a) * s.dist), out);
    p.restore();
}

double spill(const Scene &in, const Element &e)
{
    double m = 2 + in.line(e).width * 4 + 8;
    eachElement(QVector<Element>{e}, [&m](const Element &x) {
        if (x.shadow.on)
            m = qMax(m, double(x.shadow.blur * 1.4 + x.shadow.dist + 4));
    });
    return m;
}

// ── tables ─────────────────────────────────────────────────────────────────

QRectF Spread::cell(const Table &t, int r, int c) const
{
    const Cell &k = t.at(r, c);
    const int c2 = qMin(int(x.size()) - 1, c + qMax(1, k.across)), r2 = qMin(int(y.size()) - 1, r + qMax(1, k.down));
    return QRectF(QPointF(x[c], y[r]), QPointF(x[c2], y[r2]));
}

Spread spread(const Scene &in, const Element &e, bool raw)
{
    Spread s;
    const Table &t = *e.table;
    const int R = t.rows.size(), C = t.cols.size();
    s.x << 0;
    for (float w : t.cols)
        s.x << s.x.last() + w;
    s.text.resize(size_t(R * C));
    QVector<double> h;
    for (float v : t.rows)
        h << v;
    const Levels levels = in.levels(t, 0);
    const auto width = [&](int r, int c) { return s.x[qMin(C, c + qMax(1, t.at(r, c).across))] - s.x[c]; };
    // How tall each has to be; those over several rows come after.
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 0; r < R; ++r)
            for (int c = 0; c < C; ++c) {
                const Cell &k = t.at(r, c);
                if (k.covered || (k.down > 1) != (pass == 1))
                    continue;
                Words f = k.words;
                f.fit = Words::Fixed;
                f.anchor = 0;
                const auto l = lay(in, k.words, levels, f, QRectF(0, 0, width(r, c), 1e5), raw);
                const int last = qMin(R, r + qMax(1, k.down)) - 1;
                double have = 0;
                for (int i = r; i <= last; ++i)
                    have += h[i];
                const double want = l->tall + f.t + f.b;
                if (want > have + .01 && !k.words.turn.contains(QLatin1String("ert")))
                    h[last] += want - have;
            }
    s.y << 0;
    for (double v : h)
        s.y << s.y.last() + v;
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c) {
            const Cell &k = t.at(r, c);
            if (!k.covered)
                s.text[size_t(r * C + c)] = lay(in, k.words, levels, k.words, s.cell(t, r, c), raw);
        }
    return s;
}

static void paintTable(QPainter &p, const Scene &in, const Element &e, const Manner &how)
{
    const Table &t = *e.table;
    const Spread s = spread(in, e, how.writing == e.id);
    const int R = t.rows.size(), C = t.cols.size();
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c)
            if (!t.at(r, c).covered) {
                QPainterPath q;
                const QRectF b = s.cell(t, r, c);
                q.addRect(b);
                // Without soft edges, or there would be a seam between two of one colour.
                p.setRenderHint(QPainter::Antialiasing, false);
                fillWith(p, in, q, t.at(r, c).fill, b);
                p.setRenderHint(QPainter::Antialiasing);
            }
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c) {
            const Cell &k = t.at(r, c);
            if (k.covered)
                continue;
            const QRectF b = s.cell(t, r, c);
            const QLineF sides[4] = {{b.topLeft(), b.bottomLeft()}, {b.topLeft(), b.topRight()}, {b.topRight(), b.bottomRight()}, {b.bottomLeft(), b.bottomRight()}};
            for (int i = 0; i < 4; ++i)
                if (k.side[i].fill.kind != Fill::None && k.side[i].width > 0) {
                    QPen pen = penOf(in, k.side[i]);
                    if (pen.style() == Qt::SolidLine)
                        pen.setCapStyle(Qt::SquareCap);
                    p.setPen(pen);
                    p.drawLine(sides[i]);
                }
        }
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c)
            if (const LaidP &l = s.text[size_t(r * C + c)])
                l->draw(p);
}

// ── charts ─────────────────────────────────────────────────────────────────

QColor seriesInk(const Scene &in, const Chart &c, int i, bool slice)
{
    const Ink own = slice ? Ink() : c.series.value(i).ink;
    if (own.kind != Ink::None)
        return in.colour(own);
    // After six, the same again and paler.
    const float turn = i / 6;
    return in.colour(Ink::of(Slot(Accent1 + i % 6), turn ? qMax(.4f, 1 - .3f * turn) : 1, turn ? qMin(.5f, .3f * turn) : 0));
}

static QString amount(double v, const QString &format)
{
    if (format.contains(u'%'))
        return QLocale().toString(v * 100, 'f', format.contains(QLatin1String("0.0")) ? 1 : 0) + u'%';
    const double a = std::fabs(v);
    const int digits = a >= 100 || v == std::floor(v) ? 0 : a >= 1 ? (std::fabs(v * 10 - std::round(v * 10)) < 1e-6 ? 1 : 2) : 2;
    QString s = QLocale().toString(v, 'f', digits);
    if (format.contains(u'€'))
        s += QStringLiteral(" €");
    else if (format.contains(u'$'))
        s.prepend(u'$');
    return s;
}

static double niceStep(double span, int parts)
{
    const double raw = qMax(1e-300, span / qMax(1, parts)), mag = std::pow(10, std::floor(std::log10(raw))), n = raw / mag;
    return (n <= 1 ? 1 : n <= 2 ? 2 : n <= 2.5 ? 2.5 : n <= 5 ? 5 : 10) * mag;
}

static void paintChart(QPainter &p, const Scene &in, const Element &e)
{
    const Chart &c = *e.chart;
    const QRectF whole(QPointF(0, 0), e.box.size());
    const QColor ink = in.colour(Ink::of(Tx1));
    QColor quiet = ink, faint = ink;
    quiet.setAlphaF(.62f);
    faint.setAlphaF(.14f);
    const double small = qBound(7., qMin(whole.width() / 34, whole.height() / 19), 13.);
    const QString face = in.font(QStringLiteral("+mn-lt"));
    const QFont f = fontFor(face, small);
    const QFontMetricsF fm(f);
    const double fh = fm.height() / FINE;
    const auto wide = [&](const QString &t) { return fm.horizontalAdvance(t) / FINE; };
    const auto write = [&](const QFont &font, const QRectF &r, int flags, const QString &t, const QColor &col) {
        p.save();
        p.translate(r.topLeft());
        p.scale(1 / FINE, 1 / FINE);
        p.setFont(font);
        p.setPen(col);
        p.drawText(QRectF(0, 0, r.width() * FINE, r.height() * FINE), flags | Qt::TextDontClip | Qt::TextSingleLine, t);
        p.restore();
    };
    const auto elided = [&](const QString &t, double room) { return fm.elidedText(t, Qt::ElideRight, room * FINE); };
    QRectF area = whole.adjusted(4, 4, -4, -4);
    if (!c.title.isEmpty()) {
        QFont big = fontFor(in.font(QStringLiteral("+mj-lt")), small * 1.35);
        big.setWeight(QFont::DemiBold);
        write(big, QRectF(area.x(), area.y(), area.width(), fh * 1.5), Qt::AlignLeft | Qt::AlignVCenter, c.title, ink);
        area.setTop(area.top() + fh * 2.2);
    }
    const bool round = c.kind == Chart::Pie || c.kind == Chart::Ring;
    const int S = c.series.size();
    int N = c.cats.size();
    for (const Chart::Series &s : c.series)
        N = qMax(N, int(s.values.size()));
    if (!S || !N)
        return write(f, area, Qt::AlignCenter, QStringLiteral("No numbers yet"), quiet);

    // ── which is which
    QStringList names;
    if (round)
        for (int i = 0; i < N; ++i)
            names << c.cats.value(i, QString::number(i + 1));
    else
        for (const Chart::Series &s : c.series)
            names << s.name;
    if (c.legend && round) {
        const double w = qMin(area.width() * .42, [&] { double m = 0; for (const QString &n : names) m = qMax(m, wide(n)); return m; }() + small * 2);
        const double step = qMin(fh * 1.55, area.height() / N);
        double y = area.center().y() - step * N / 2;
        for (int i = 0; i < N; ++i, y += step) {
            const QColor k = seriesInk(in, c, i, true);
            p.fillRect(QRectF(area.right() - w, y + step / 2 - small * .35, small * .7, small * .7), k);
            write(f, QRectF(area.right() - w + small * 1.3, y, w - small * 1.3, step), Qt::AlignLeft | Qt::AlignVCenter, elided(names[i], w - small * 1.3), ink);
        }
        area.setRight(area.right() - w - small);
    } else if (c.legend && !(S == 1 && !c.title.isEmpty() && c.title == names[0])) {
        double x = area.left();
        for (int i = 0; i < S && x < area.right(); ++i) {
            const QString t = elided(names[i], area.width() / qMin(S, 4));
            p.fillRect(QRectF(x, area.bottom() - fh * .5 - small * .35, small * .7, small * .7), seriesInk(in, c, i, false));
            write(f, QRectF(x + small * 1.15, area.bottom() - fh, wide(t) + 2, fh), Qt::AlignLeft | Qt::AlignVCenter, t, ink);
            x += small * 1.15 + wide(t) + small * 1.8;
        }
        area.setBottom(area.bottom() - fh * 1.9);
    }
    if (area.width() < 10 || area.height() < 10)
        return;

    if (round) {
        double sum = 0;
        const QVector<double> &v = c.series[0].values;
        for (double d : v)
            sum += std::isfinite(d) ? qMax(0., d) : 0;
        if (sum <= 0)
            return;
        const double d = qMin(area.width(), area.height()) - 2;
        const QRectF o(area.center().x() - d / 2, area.center().y() - d / 2, d, d);
        const double hole = c.kind == Chart::Ring ? qBound(.1f, c.hole, .9f) : 0;
        double at = 90;
        const QColor gap = in.ground().kind == Fill::Solid ? in.colour(in.ground().ink) : in.colour(Ink::of(Bg1));
        for (int i = 0; i < v.size(); ++i) {
            const double part = (std::isfinite(v[i]) ? qMax(0., v[i]) : 0) / sum * 360;
            if (part <= 0)
                continue;
            QPainterPath q;
            q.moveTo(o.center());
            part > 359.99 ? q.addEllipse(o) : q.arcTo(o, at, -part);
            q.closeSubpath();
            if (hole > 0) {
                QPainterPath in2;
                in2.addEllipse(o.center(), d / 2 * hole, d / 2 * hole);
                q = q.subtracted(in2);
            }
            const QColor k = seriesInk(in, c, i, true);
            p.fillPath(q, k);
            p.strokePath(q, QPen(gap, qMax(.75, d / 180)));
            if (c.labels && part > 14) {
                const double a = (at - part / 2) * 3.14159265358979 / 180, r = d / 2 * (hole > 0 ? (1 + hole) / 2 : .66);
                const QPointF m = o.center() + QPointF(std::cos(a) * r, -std::sin(a) * r);
                write(f, QRectF(m.x() - 30, m.y() - fh / 2, 60, fh), Qt::AlignCenter, QString::number(qRound(part / 3.6)) + u'%', qGray(k.rgb()) > 140 ? Qt::black : Qt::white);
            }
            at -= part;
        }
        return;
    }

    // ── how far it reaches
    const bool lying = c.kind == Chart::Bars, dots = c.kind == Chart::Scatter;
    const bool piled = c.stack != Chart::Beside && !dots;
    double low = 0, high = 0, xLow = 1e300, xHigh = -1e300;
    bool any = false;
    for (int i = 0; i < N; ++i) {
        double up = 0, down = 0;
        for (const Chart::Series &s : c.series) {
            const double v = s.values.value(i, NAN);
            if (!std::isfinite(v))
                continue;
            if (dots) {
                const double x = s.xs.value(i, i + 1);
                xLow = qMin(xLow, x);
                xHigh = qMax(xHigh, x);
            }
            if (piled) {
                (v >= 0 ? up : down) += v;
            } else {
                low = any ? qMin(low, v) : v;
                high = any ? qMax(high, v) : v;
                any = true;
            }
        }
        if (piled) {
            low = qMin(low, down);
            high = qMax(high, up);
            any = true;
        }
    }
    const bool solid = c.kind == Chart::Columns || c.kind == Chart::Bars || c.kind == Chart::Area;
    if (solid || low > 0)
        low = qMin(0., low);
    high = qMax(high, solid ? 0. : high);
    const bool parts = piled && c.stack == Chart::Percent;
    if (parts) {
        low = low < 0 ? -1 : 0;
        high = 1;
    }
    if (high - low < 1e-12)
        high = low + 1;
    const int steps = qBound(2, int((lying ? area.width() / (small * 6) : area.height() / (fh * 2.6))), 6);
    const double step = niceStep(high - low, steps);
    if (!parts) {
        low = std::floor(low / step + 1e-9) * step;
        high = std::ceil(high / step - 1e-9) * step;
    }
    const auto say = [&](double v) { return parts ? QString::number(qRound(v * 100)) + u'%' : amount(std::fabs(v) < step * 1e-9 ? 0 : v, c.format); };
    double side = 0;
    if (lying) {
        for (int i = 0; i < N; ++i)
            side = qMax(side, wide(c.cats.value(i, QString::number(i + 1))));
        side = qMin(side, area.width() * .35);
    } else if (c.axis) {
        for (double v = low; v <= high + step * .01; v += step)
            side = qMax(side, wide(say(v)));
    }
    QRectF plot = area.adjusted(side + (side > 0 ? small * .8 : 0), fh * .6, lying ? -small * 1.5 : -2, -fh * 1.5);
    if (plot.width() < 5 || plot.height() < 5)
        return;
    const auto vy = [&](double v) { return lying ? plot.left() + (v - low) / (high - low) * plot.width() : plot.bottom() - (v - low) / (high - low) * plot.height(); };
    if (c.axis || c.grid)
        for (double v = low; v <= high + step * .01; v += step) {
            const double at = vy(v);
            if (c.grid)
                p.fillRect(lying ? QRectF(at - .3, plot.top(), .6, plot.height()) : QRectF(plot.left(), at - .3, plot.width(), .6), faint);
            if (!c.axis)
                continue;
            if (lying)
                write(f, QRectF(at - 40, plot.bottom() + fh * .4, 80, fh), Qt::AlignHCenter | Qt::AlignVCenter, say(v), quiet);
            else
                write(f, QRectF(area.left(), at - fh / 2, side, fh), Qt::AlignRight | Qt::AlignVCenter, say(v), quiet);
        }
    const double slot = (lying ? plot.height() : plot.width()) / N;
    const auto mid = [&](int i) { return (lying ? plot.top() : plot.left()) + slot * ((lying && c.upward ? N - 1 - i : i) + .5); };
    if (dots) {
        if (xHigh - xLow < 1e-12)
            xHigh = xLow + 1;
        const double xs = niceStep(xHigh - xLow, qBound(2, int(plot.width() / (small * 6)), 8));
        xLow = std::floor(xLow / xs + 1e-9) * xs;
        xHigh = std::ceil(xHigh / xs - 1e-9) * xs;
        for (double v = xLow; v <= xHigh + xs * .01; v += xs)
            write(f, QRectF(plot.left() + (v - xLow) / (xHigh - xLow) * plot.width() - 40, plot.bottom() + fh * .4, 80, fh), Qt::AlignCenter, amount(v, {}), quiet);
    } else {
        // Every so many, if there is no room for all of them.
        double most = 0;
        for (int i = 0; i < N; ++i)
            most = qMax(most, wide(c.cats.value(i)));
        const int every = lying ? qMax(1, int(std::ceil(fh / slot))) : most + small * .6 <= slot ? 1 : N <= 8 ? 1 : qMax(1, int(std::ceil((qMin(most, small * 9) + small) / slot)));
        for (int i = 0; i < N; i += every) {
            const QString t = c.cats.value(i, QString::number(i + 1));
            if (lying)
                write(f, QRectF(area.left(), mid(i) - fh / 2, side, fh), Qt::AlignRight | Qt::AlignVCenter, elided(t, side), quiet);
            else
                write(f, QRectF(mid(i) - slot * every / 2, plot.bottom() + fh * .4, slot * every, fh), Qt::AlignCenter, elided(t, slot * every - 1), quiet);
        }
    }

    const auto valueAt = [&](int s, int i) { const double v = c.series[s].values.value(i, NAN); return std::isfinite(v) ? v : NAN; };
    QVector<double> up(N, 0), down(N, 0), total(N, 0);
    if (parts)
        for (int i = 0; i < N; ++i)
            for (int s = 0; s < S; ++s)
                total[i] += std::isfinite(valueAt(s, i)) ? std::fabs(valueAt(s, i)) : 0;
    const auto label = [&](const QPointF &at, double v, const QColor &col, bool centred) {
        write(f, QRectF(at.x() - 40, centred ? at.y() - fh / 2 : at.y() - fh * 1.15, 80, fh), Qt::AlignCenter, say(v), col);
    };
    if (c.kind == Chart::Columns || c.kind == Chart::Bars) {
        const int beside = piled ? 1 : S;
        const double full = slot / (1 + qBound(0.f, c.gap, 5.f)), bar = full / beside, thin = qMin(bar * .12, 2.);
        for (int s = 0; s < S; ++s)
            for (int i = 0; i < N; ++i) {
                double v = valueAt(s, i);
                if (std::isnan(v))
                    continue;
                const double was = v;
                double from = 0;
                if (piled) {
                    if (parts)
                        v = total[i] > 0 ? v / total[i] : 0;
                    double &pile = v >= 0 ? up[i] : down[i];
                    from = pile;
                    pile += v;
                    v = pile;
                }
                const double a = vy(from), b = vy(v), o = mid(i) - full / 2 + (piled ? 0 : bar * s) + thin / 2, w = qMax(.5, bar - thin);
                const QRectF r = lying ? QRectF(qMin(a, b), o, std::fabs(b - a), w) : QRectF(o, qMin(a, b), w, std::fabs(b - a));
                const QColor k = seriesInk(in, c, s, false);
                p.fillRect(r, k);
                if (c.labels) {
                    if (piled)
                        label(r.center(), parts ? was / total[i] : was, qGray(k.rgb()) > 140 ? Qt::black : Qt::white, true);
                    else if (lying)
                        write(f, QRectF(r.right() + small * .4, r.center().y() - fh / 2, 80, fh), Qt::AlignLeft | Qt::AlignVCenter, say(was), ink);
                    else
                        label(QPointF(r.center().x(), was < 0 ? r.bottom() + fh * 1.2 : r.top()), was, ink, false);
                }
            }
    } else {
        for (int k = 0; k < S; ++k) {
            const int s = c.kind == Chart::Area && !piled ? S - 1 - k : k;
            const QColor col = seriesInk(in, c, s, false);
            QVector<QPolygonF> bits(1);
            QPolygonF under;
            for (int i = 0; i < N; ++i) {
                double v = valueAt(s, i);
                if (std::isnan(v)) {
                    if (!bits.last().isEmpty())
                        bits << QPolygonF();
                    continue;
                }
                if (piled) {
                    if (parts)
                        v = total[i] > 0 ? v / total[i] : 0;
                    under << QPointF(mid(i), vy(up[i]));
                    up[i] += v;
                    v = up[i];
                }
                const double x = dots ? plot.left() + (c.series[s].xs.value(i, i + 1) - xLow) / (xHigh - xLow) * plot.width()
                               : c.kind == Chart::Area && N > 1 ? plot.left() + plot.width() * i / (N - 1) : mid(i);
                if (c.kind == Chart::Area && piled)
                    under.last().setX(x);
                bits.last() << QPointF(x, vy(v));
            }
            for (const QPolygonF &b : std::as_const(bits)) {
                if (b.isEmpty())
                    continue;
                QPainterPath q;
                q.moveTo(b[0]);
                for (int i = 1; i < b.size(); ++i) {
                    if (c.smooth && c.kind != Chart::Area) {
                        const QPointF a = b[qMax(0, i - 2)], u = b[i - 1], w = b[i], z = b[qMin(int(b.size()) - 1, i + 1)];
                        q.cubicTo(u + (w - a) / 6, w - (z - u) / 6, w);
                    } else {
                        q.lineTo(b[i]);
                    }
                }
                const double pen = qMax(1.2, small * .19);
                if (c.kind == Chart::Area) {
                    QPainterPath a = q;
                    if (piled) {
                        for (int i = under.size() - 1; i >= 0; --i)
                            a.lineTo(under[i]);
                    } else {
                        a.lineTo(b.last().x(), vy(0));
                        a.lineTo(b.first().x(), vy(0));
                    }
                    a.closeSubpath();
                    QColor soft = col;
                    if (!piled)
                        soft.setAlphaF(col.alphaF() * .55f);
                    p.fillPath(a, soft);
                } else if (!dots) {
                    p.strokePath(q, QPen(col, pen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                }
                if (dots || (c.dots && c.kind == Chart::Lines))
                    for (const QPointF &d : b) {
                        QPainterPath o;
                        o.addEllipse(d, pen * (dots ? 1.7 : 1.35), pen * (dots ? 1.7 : 1.35));
                        p.fillPath(o, col);
                    }
                if (c.labels && c.kind != Chart::Area)
                    for (const QPointF &d : b)
                        label(d - QPointF(0, pen), low + (plot.bottom() - d.y()) / plot.height() * (high - low), ink, false);
            }
        }
    }
    if (solid || (low < 0 && high > 0)) {
        const double z = vy(0);
        p.fillRect(lying ? QRectF(z - .4, plot.top(), .8, plot.height()) : QRectF(plot.left(), z - .4, plot.width(), .8), quiet);
    }
}

// ── elements ───────────────────────────────────────────────────────────────

/** Its fill and its line, at the corner of the painter. */
static void paintBody(QPainter &p, const Scene &in, const Element &e, bool mask)
{
    const QSizeF size = e.box.size();
    const QRectF box(QPointF(0, 0), size);
    const QVector<Piece> pieces = outline(e, size);
    const Fill f = in.fill(e);
    if (e.kind == Element::Picture) {
        QPainterPath whole;
        for (const Piece &k : pieces)
            whole.addPath(k.path);
        if (f.kind != Fill::None)
            fillWith(p, in, whole, f, box);
        if (e.media) {
            Fill pic;
            pic.kind = Fill::Picture;
            pic.media = e.media;
            pic.crop = e.crop;
            const bool square = e.geom == QLatin1String("rect") || e.geom.isEmpty();
            QPainterPath r;
            r.addRect(box);
            p.save();
            if (e.flipH || e.flipV) {           // the outline has been turned over already
                const QTransform t(e.flipH ? -1 : 1, 0, 0, e.flipV ? -1 : 1, e.flipH ? size.width() : 0, e.flipV ? size.height() : 0);
                p.setTransform(t, true);
                whole = t.map(whole);
            }
            fillWith(p, in, square ? r : whole, pic, box);
            p.restore();
        } else if (!mask) {
            QColor c = in.colour(Ink::of(Tx1));
            c.setAlphaF(.07f);
            p.fillPath(whole, c);
        }
    } else if (f.kind != Fill::None) {
        for (const Piece &k : pieces)
            if (k.fill)
                fillWith(p, in, k.path, f, box, k.lit);
    }
    const Line l = in.line(e);
    const QPen pen = penOf(in, l);
    if (pen.style() == Qt::NoPen)
        return;
    for (const Piece &k : pieces)
        if (k.stroke) {
            QPainterPath q = k.path;
            if (l.head != Line::Plain || l.tail != Line::Plain) {
                head(p, q, l.head, true, l.width, pen.color());
                head(p, q, l.tail, false, l.width, pen.color());
            }
            p.strokePath(q, pen);
        }
}

static const char *promptOf(const QString &role)
{
    const QString k = roleKind(role);
    return role == QLatin1String("subTitle") ? "Subtitle" : k == QLatin1String("title") ? "Title" : role == QLatin1String("pic") ? "Picture"
         : role == QLatin1String("dt") ? "Date" : role == QLatin1String("ftr") ? "Footer" : role == QLatin1String("sldNum") ? "‹#›" : "Text";
}

void paintElement(QPainter &p, const Scene &in, const Element &e, const Manner &how)
{
    if (e.hidden || (how.without && e.id == how.without))
        return;
    p.save();
    p.setTransform(e.turn(), true);
    if (e.opacity < 1)
        p.setOpacity(p.opacity() * qMax(0.f, e.opacity));

    if (e.kind == Element::Group) {
        if (e.flipH || e.flipV) {
            const QPointF c = e.box.center();
            p.translate(c);
            p.scale(e.flipH ? -1 : 1, e.flipV ? -1 : 1);
            p.translate(-c);
        }
        for (const Element &k : e.parts)
            paintElement(p, in, k, how);
        p.restore();
        return;
    }

    p.translate(e.box.topLeft());
    const bool empty = e.isHolder() && e.words.empty() && e.kind == Element::Shape;
    if (e.shadow.on && !(empty && in.fill(e).kind == Fill::None)) {
        Element bare = e;
        bare.shadow.on = false;
        shade(p, in, e.shadow, QRectF(QPointF(0, 0), e.box.size()), e.angle, [&](QPainter &q) {
            if (e.kind == Element::Grid || e.kind == Element::Graph)
                return q.fillRect(QRectF(QPointF(0, 0), e.box.size()), Qt::black);
            paintBody(q, in, bare, true);
            if (e.kind == Element::Shape && in.fill(e).kind == Fill::None && !e.words.empty())
                lay(in, e)->draw(q);
        });
    }
    switch (e.kind) {
    case Element::Shape: {
        paintBody(p, in, e, false);
        if (!e.words.empty()) {
            if (in.frame(e).set & Words::Turn || e.flipV) {
                // Turned over, the letters are on their heads and not in a mirror.
                if (e.flipV) {
                    p.translate(e.box.width() / 2, e.box.height() / 2);
                    p.rotate(180);
                    p.translate(-e.box.width() / 2, -e.box.height() / 2);
                }
            }
            lay(in, e, how.writing == e.id)->draw(p);
        } else if (how.places && e.isHolder()) {
            QColor c = in.colour(Ink::of(Tx1));
            if (how.writing != e.id) {
                Element say = e;
                const Element *h = in.holder(e);
                say.words.paras.clear();
                if (h && !h->words.empty() && roleKind(e.role) != QLatin1String("sldNum"))
                    say.words.paras << h->words.paras.first();
                if (say.words.empty())
                    say.words.insert(0, QString::fromUtf8(promptOf(e.role)));
                p.save();
                p.setOpacity(p.opacity() * .34);
                lay(in, say)->draw(p);
                p.restore();
            }
            c.setAlphaF(.22f);
            QPen pen(c, .75);
            pen.setDashPattern({3, 3});
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(QPointF(0, 0), e.box.size()));
        }
        break;
    }
    case Element::Picture: paintBody(p, in, e, false); break;
    case Element::Grid:
        if (e.table && !e.table->cols.isEmpty() && !e.table->rows.isEmpty())
            paintTable(p, in, e, how);
        break;
    case Element::Graph:
        if (in.fill(e).kind != Fill::None || in.line(e).fill.kind != Fill::None)
            paintBody(p, in, e, false);
        if (e.chart)
            paintChart(p, in, e);
        break;
    case Element::Group: break;
    }
    p.restore();
}

void paintGround(QPainter &p, const Scene &in)
{
    const QRectF all(QPointF(0, 0), in.state->size);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(all, in.colour(Ink::of(Bg1)));
    QPainterPath q;
    q.addRect(all);
    fillWith(p, in, q, in.ground(), all);
    p.restore();
}

void paintSlide(QPainter &p, const Scene &in, const Manner &how)
{
    p.save();
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    if (how.ground)
        paintGround(p, in);
    /* What stands behind is drawn; the places in it are only where the slide's
       own things go. */
    const auto behind = [&](const QVector<Element> &all) {
        for (const Element &e : all)
            if (!e.isHolder())
                paintElement(p, in, e);
    };
    if (in.master && in.layout && in.layout->master && (!in.slide || in.slide->masterShown))
        behind(in.master->elements);
    if (in.layout && (!in.slide || in.slide->masterShown))
        behind(in.layout->elements);
    if (in.slide) {
        for (const Element &e : in.slide->elements)
            paintElement(p, in, e, how);
    } else if (in.layout) {
        // A layout by itself: what goes where.
        for (const Element &e : in.layout->elements)
            if (e.isHolder() && roleKind(e.role) != QLatin1String("dt") && roleKind(e.role) != QLatin1String("ftr") && e.role != QLatin1String("sldNum"))
                paintElement(p, in, e, how);
    }
    p.restore();
}

QImage paintImage(const State &s, int slide, int width, const Manner &how)
{
    const double k = width / s.size.width();
    QImage i(width, qMax(1, qRound(s.size.height() * k)), QImage::Format_RGB32);
    i.fill(Qt::white);
    QPainter p(&i);
    p.scale(k, k);
    paintSlide(p, Scene(s, slide), how);
    return i;
}

QByteArray paintPdf(const State &s)
{
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    QPdfWriter w(&b);
    w.setCreator(QStringLiteral("Symbiote Slides"));
    w.setTitle(s.title);
    w.setPageSize(QPageSize(s.size, QPageSize::Point, QString(), QPageSize::ExactMatch));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    w.setResolution(1200);
    QPainter p;
    bool first = true;
    for (int i = 0; i < s.slides.size(); ++i) {
        if (s.slides.at(i)->hidden)
            continue;
        if (first && !p.begin(&w))
            return {};
        if (!first)
            w.newPage();
        first = false;
        p.save();
        p.scale(1200 / 72., 1200 / 72.);
        paintSlide(p, Scene(s, i));
        p.restore();
    }
    if (first)
        return {};
    p.end();
    return out;
}

} // namespace deck
