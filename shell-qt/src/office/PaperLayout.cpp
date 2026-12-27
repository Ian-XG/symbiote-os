#include "PaperLayout.h"

#include <QDate>
#include <QPainter>
#include <QTextBlock>
#include <QTextLayout>
#include <QtMath>

#include <numeric>

// Tabs are measured in dots of the screen; there is no public word for it.
extern Q_GUI_EXPORT int qt_defaultDpiY();

static constexpr int DEEPEST = 12;              // tables in tables
static constexpr int MOST_PAGES = 20000;
static constexpr qreal NOTE_GAP = 220, NOTE_IN = 260;   // the rule above the notes; what their number takes

static QImage *paperDevice()
{
    static QImage *dev = [] {
        auto *i = new QImage(1, 1, QImage::Format_RGB32);
        i->setDotsPerMeterX(56693);             // 1440 to the inch
        i->setDotsPerMeterY(56693);
        return i;
    }();
    return dev;
}

QColor PaperLook::seen(const QColor &c, bool behind) const
{
    if (!dark || !c.isValid())
        return c;
    // The same colour, as far from the sheet as it was from white.
    float h, s, l, a;
    c.getHslF(&h, &s, &l, &a);
    const float low = behind ? 0.10f : 0.13f;
    return QColor::fromHslF(qMax(0.f, h), s * (behind ? 0.6f : 0.85f), low + (1 - l) * (0.93f - low), a);
}

PaperLayout::PaperLayout(QTextDocument *d, PaperModel *model) : QAbstractTextDocumentLayout(d), m_model(model)
{
    setPaintDevice(paperDevice());
}

void PaperLayout::setSheets(bool on)
{
    if (m_sheets == on)
        return;
    m_sheets = on;
    again(false);
}

void PaperLayout::setWidth(qreal width)
{
    if (qAbs(m_width - width) < 0.5)
        return;
    m_width = width;
    if (!m_sheets)
        again(false);
}

BlockBox *PaperLayout::box(const QTextBlock &b) const
{
    auto *x = static_cast<BlockBox *>(b.userData());
    if (!x) {
        x = new BlockBox;
        QTextBlock(b).setUserData(x);
    }
    return x;
}

const TableBox *PaperLayout::tableBox(const QTextTable *t) const
{
    const auto it = m_tables.constFind(t->objectIndex());
    return it == m_tables.constEnd() ? nullptr : &*it;
}

void PaperLayout::again(bool all)
{
    if (all)
        for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
            box(b)->width = -1;
    place(0, INT_MAX);
}

void PaperLayout::compose(const QTextBlock &b)
{
    if (!b.isValid())
        return;
    box(b)->width = -1;
    place(b.position(), b.position() + b.length());
}

void PaperLayout::documentChanged(int from, int removed, int added)
{
    const int by = added - removed;
    const QTextBlock end = document()->findBlock(from + added);
    for (QTextBlock b = document()->findBlock(from); b.isValid(); b = b.next()) {
        box(b)->width = -1;
        if (b == end)
            break;
    }
    if (by)
        for (PageBox &p : m_pages) {
            if (p.from > from)
                p.from = qMax(from, p.from + by);
            if (p.startAt > from)
                p.startAt = p.startAt < from + removed ? -1 : p.startAt + by;
        }
    place(from, from + added);
}

/** A painter would measure points by its own device; this is as large anywhere. */
static QFont inTwips(QFont f, qreal times = 1)
{
    f.setPixelSize(qMax(1, qRound((f.pointSizeF() > 0 ? f.pointSizeF() : 10) * TWIP * times)));
    return f;
}

// ── measuring letters ──────────────────────────────────────────

void PaperLayout::shape(const QTextBlock &b, BlockBox *box, qreal width)
{
    QTextLayout *tl = b.layout();
    if (box->width == width && tl->lineCount() > 0)
        return;
    box->width = width;
    box->lines.clear();
    box->heights.clear();
    box->notes.clear();
    const QTextBlockFormat f = b.blockFormat();
    if (f.boolProperty(Prop::Hidden) && b.length() == 1) {
        tl->beginLayout();
        QTextLine l = tl->createLine();
        l.setLineWidth(width);
        tl->endLayout();
        box->lines << BlockBox::Line();
        return;
    }
    const QString text = b.text();
    const qreal left = f.leftMargin() * TWIP, right = f.rightMargin() * TWIP;
    const bool listed = f.intProperty(Prop::List) > 0;
    const qreal first = listed ? box->push : f.textIndent() * TWIP;
    QTextOption o;
    Qt::Alignment al = f.alignment() & Qt::AlignHorizontal_Mask;
    o.setAlignment(al ? al : Qt::AlignLeft);
    o.setUseDesignMetrics(true);
    o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    o.setTextDirection(f.layoutDirection() == Qt::RightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    box->twice = false;
    box->tabs = text.contains(u'\t') || tl->preeditAreaText().contains(u'\t');
    QTextOption o1 = o;
    if (box->tabs) {
        /* Tabs count from the margin and not from where the line begins, and
           the first line may begin elsewhere than the others. */
        const qreal scale = qreal(qt_defaultDpiY()) / 1440;
        const QList<QTextOption::Tab> own = f.tabPositions();
        const auto stops = [&](qreal begin) {
            QList<QTextOption::Tab> out;
            qreal last = begin;
            for (QTextOption::Tab t : own) {
                last = qMax(last, t.position * TWIP);
                if (t.position * TWIP > begin + 1)
                    t.position = (t.position * TWIP - begin) * scale, out << t;
            }
            if (begin < left - 1)
                out << QTextOption::Tab((left - begin) * scale, QTextOption::LeftTab);
            for (qreal x = (qFloor(last / 720 + 0.01) + 1) * 720; x < width + 720 && out.size() < 200; x += 720)
                out << QTextOption::Tab((x - begin) * scale, QTextOption::LeftTab);
            std::sort(out.begin(), out.end(), [](const QTextOption::Tab &a, const QTextOption::Tab &b) { return a.position < b.position; });
            return out;
        };
        box->stops = stops(left);
        box->firstStops = stops(left + first);
        box->twice = first != 0;
        o.setTabs(box->stops);
        o1.setTabs(box->firstStops);
    }
    // Pictures are as high as they are, whatever the spacing of the lines.
    QVector<QPair<int, int>> objects;
    if (text.contains(QChar::ObjectReplacementCharacter))
        eachRun(b, [&](int at, int n, const QTextCharFormat &c) {
            if (c.objectType() == Prop::NoteObject)
                objects << qMakePair(at - b.position(), c.intProperty(Prop::Note));
            else if (c.isImageFormat())
                for (int i = 0; i < n; ++i)
                    objects << qMakePair(at - b.position() + i, 0);
        });
    tl->setTextOption(o1);
    /* A stop may stand beyond the margin (often in headers made for other
       paper); one line reaches out to it, a paragraph of more does not. */
    qreal reach = 0;
    if (box->tabs)
        for (const QTextOption::Tab &t : f.tabPositions())
            if (t.position * TWIP > width - right + 1 && t.position * TWIP < width + 4000)
                reach = qMax(reach, t.position * TWIP - left - first + 2);
    if (reach > 0) {
        tl->beginLayout();
        QTextLine l = tl->createLine();
        if (l.isValid())
            l.setLineWidth(reach);
        const bool all = l.isValid() && !tl->createLine().isValid() && l.textLength() >= text.size();
        tl->endLayout();
        if (!all)
            reach = 0;
    }
    tl->beginLayout();
    const int kind = f.lineHeightType();
    const qreal much = f.lineHeight();
    for (int i = 0; i < 200000; ++i) {
        QTextLine l = tl->createLine();
        if (!l.isValid())
            break;
        const qreal in = i ? 0 : first;
        l.setLineWidth(qMax(120.0, qMax(reach, width - left - right - in)));
        if (!i)
            tl->setTextOption(o);
        const qreal natural = l.ascent() + l.descent() + qMax(0.0, l.leading());
        bool pictured = false;
        for (const auto &ob : std::as_const(objects))
            if (ob.first >= l.textStart() && ob.first < l.textStart() + l.textLength()) {
                if (ob.second)
                    box->notes << qMakePair(i, ob.second);
                else
                    pictured = true;
            }
        BlockBox::Line s;
        s.height = natural;
        if (kind == QTextBlockFormat::ProportionalHeight && much > 0 && !pictured)
            s.height = natural * much / 100;
        else if (kind == QTextBlockFormat::FixedHeight && much > 0)
            s.height = much * TWIP;
        else if (kind == QTextBlockFormat::MinimumHeight)
            s.height = qMax(natural, much * TWIP);
        s.up = s.height - natural;
        l.setPosition(QPointF(left + in, 0));
        box->lines << s;
        box->heights << s.height;
    }
    tl->endLayout();
}

void PaperLayout::resizeInlineObject(QTextInlineObject item, int pos, const QTextFormat &fmt)
{
    const QTextCharFormat f = fmt.toCharFormat();
    if (f.isImageFormat()) {
        const QTextImageFormat i = f.toImageFormat();
        qreal w = qMax(1.0, i.width() * TWIP), h = qMax(1.0, i.height() * TWIP);
        // Never wider than the place it stands in.
        if (auto *b = static_cast<BlockBox *>(document()->findBlock(pos).userData()); b && b->width > 200 && w > b->width) {
            h *= b->width / w;
            w = b->width;
        }
        item.setWidth(w);
        item.setAscent(h);
        item.setDescent(0);
        return;
    }
    QFont font = inTwips(f.font());
    const QFontMetricsF m(font, paperDevice());
    if (f.objectType() == Prop::NoteObject) {
        font = inTwips(f.font(), 0.66);
        item.setWidth(QFontMetricsF(font, paperDevice()).horizontalAdvance(QString::number(qMax(1, noteNumber(f.intProperty(Prop::Note))))) + 10);
    } else if (f.objectType() == Prop::FieldObject) {
        const QString what = f.stringProperty(Prop::Field);
        const int n = what == QLatin1String("NUMPAGES") ? qMax(1, m_look ? m_look->pages : m_model->layout()->pageCount())
                                                        : m_look ? m_model->layout()->page(m_look->page).number : 1;
        item.setWidth(m.horizontalAdvance(QString::number(n)));
    }
    item.setAscent(m.ascent());
    item.setDescent(m.descent());
}

void PaperLayout::drawInlineObject(QPainter *p, const QRectF &r, QTextInlineObject, int, const QTextFormat &fmt)
{
    const QTextCharFormat f = fmt.toCharFormat();
    const PaperLook plain, &look = m_look ? *m_look : plain;
    if (f.isImageFormat()) {
        const QString name = f.toImageFormat().name();
        const Media *m = m_model->media(name);
        if (!m || m->size.isEmpty()) {
            p->setPen(QPen(look.seen(QColor(0xb0, 0xb0, 0xb0)), 10));
            p->setBrush(Qt::NoBrush);
            p->drawRect(r.adjusted(5, 5, -5, -5));
            p->drawLine(r.topLeft(), r.bottomRight());
            p->drawLine(r.topRight(), r.bottomLeft());
            return;
        }
        if (look.forPrint) {
            p->drawImage(r, m_model->picture(name));
            return;
        }
        const QSizeF dots = p->transform().mapRect(QRectF(QPointF(), r.size())).size() * p->device()->devicePixelRatioF();
        p->save();
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        p->drawImage(r, m_model->pictured(name, dots.toSize()));
        p->restore();
        return;
    }
    QFont font = inTwips(f.font());
    p->save();
    p->setPen(f.hasProperty(QTextFormat::ForegroundBrush) ? look.seen(f.foreground().color()) : look.ink());
    const QFontMetricsF m(font, paperDevice());
    if (f.objectType() == Prop::NoteObject) {
        p->setFont(inTwips(f.font(), 0.66));
        p->drawText(QPointF(r.x(), r.top() + m.ascent() * 0.66), QString::number(noteNumber(f.intProperty(Prop::Note))));
    } else if (f.objectType() == Prop::FieldObject) {
        const QString what = f.stringProperty(Prop::Field);
        const PaperLayout *main = m_model->layout();
        const PageBox &pg = main->page(look.page);
        p->setFont(font);
        p->drawText(QPointF(r.x(), r.top() + m.ascent()), what == QLatin1String("NUMPAGES") ? QString::number(main->pageCount())
                    : PaperModel::numeral(pg.number, m_model->s.sections.value(pg.section).numbers));
    }
    p->restore();
}

// ── pages ──────────────────────────────────────────────────────

int PaperLayout::strip(int page, bool foot) const
{
    if (!m_sheets || page < 0 || page >= m_pages.size())
        return 0;
    const PageBox &p = m_pages[page];
    const Section &s = m_model->s.sections[qMin(p.section, int(m_model->s.sections.size()) - 1)];
    const int *ids = foot ? s.footer : s.header;
    if (s.firstDiffers && p.inSection == 0)
        return ids[1];
    if (m_model->s.evenDiffers && p.number % 2 == 0)
        return ids[2];
    return ids[0];
}

QRectF PaperLayout::stripRect(int page, bool foot) const
{
    const PageBox &p = m_pages[page];
    const Section &s = m_model->s.sections[qMin(p.section, int(m_model->s.sections.size()) - 1)];
    const QTextDocument *d = m_model->sub(strip(page, foot));
    const qreal h = d ? PaperModel::layoutOf(d)->height() : 240;
    return foot ? QRectF(p.left, p.top + p.size.height() - s.footerAt * TWIP - h, p.right - p.left, h)
                : QRectF(p.left, p.top + s.headerAt * TWIP, p.right - p.left, h);
}

PageBox PaperLayout::makePage(int i, int section)
{
    PageBox p;
    const QList<Section> &all = m_model->s.sections;
    p.section = qBound(0, section, int(all.size()) - 1);
    const Section &s = all[p.section];
    p.size = s.paper * TWIP;
    p.left = s.margins.left() * TWIP;
    p.right = qMax(p.left + 400, p.size.width() - s.margins.right() * TWIP);
    if (i > 0) {
        const PageBox &b = m_pages[i - 1];
        p.top = b.bottom();
        p.inSection = b.section == p.section ? b.inSection + 1 : 0;
        p.number = b.number + 1;
    }
    if (p.inSection == 0 && s.startAt >= 0)
        p.number = s.startAt;
    qreal head = s.margins.top() * TWIP, foot = s.margins.bottom() * TWIP;
    // A head that is higher than the margin pushes the text down.
    const int *hs = s.header, *fs = s.footer;
    const int which = s.firstDiffers && p.inSection == 0 ? 1 : m_model->s.evenDiffers && p.number % 2 == 0 ? 2 : 0;
    for (const bool atFoot : {false, true})
        if (QTextDocument *d = m_model->sub(atFoot ? fs[which] : hs[which])) {
            PaperLayout *l = PaperModel::layoutOf(d);
            l->setWidth(p.right - p.left);
            if (atFoot)
                foot = qMax(foot, s.footerAt * TWIP + l->height() + 100);
            else
                head = qMax(head, s.headerAt * TWIP + l->height() + 100);
        }
    p.bodyTop = p.top + head;
    p.bodyEnd = qMax(p.bodyTop + 600, p.bottom() - foot);
    p.from = m_topLevel;
    return p;
}

void PaperLayout::newPage(Flow &fl, bool soft)
{
    ++fl.page;
    if (fl.page >= m_made) {
        const PageBox p = makePage(fl.page, m_section);
        if (fl.page < m_pages.size()) {
            m_was = m_pages[fl.page];
            m_wasAt = fl.page;
            m_pages[fl.page] = p;
        } else {
            m_pages.append(p);
        }
        m_made = fl.page + 1;
    }
    fl.y = m_pages[fl.page].bodyTop;
    fl.soft = soft;
    fl.last = QTextBlock();
    fl.lastAfter = fl.lastGap = 0;
    if (fl.table && fl.head > 0) {
        if (fl.table->repeats.isEmpty() || fl.table->repeats.last().first < fl.page)
            fl.table->repeats << qMakePair(fl.page, fl.y);
        fl.y += fl.head;
    }
}

qreal PaperLayout::room(const Flow &fl) const
{
    const PageBox &p = m_pages[fl.page];
    return p.bodyEnd - p.under - fl.y;
}

qreal PaperLayout::noteHeight(int id) const
{
    const QTextDocument *d = m_model->sub(id);
    return d ? PaperModel::layoutOf(d)->height() : 0;
}

QRectF PaperLayout::noteRect(int page, int id) const
{
    const PageBox &p = m_pages[page];
    qreal y = p.bodyEnd - p.under + NOTE_GAP;
    for (int n : p.notes) {
        const qreal h = noteHeight(n);
        if (n == id)
            return QRectF(p.left + NOTE_IN, y, p.right - p.left - NOTE_IN, h);
        y += h;
    }
    return {};
}

int PaperLayout::pageAt(qreal y) const
{
    const auto it = std::upper_bound(m_pages.cbegin(), m_pages.cend(), y, [](qreal v, const PageBox &p) { return v < p.top; });
    return qMax(0, int(it - m_pages.cbegin()) - 1);
}

int PaperLayout::pageOf(int pos) const { return m_sheets ? pageAt(caret(pos).center().y()) : 0; }

/* Set everything on its page, from the first thing that `from` can have moved.
 * What is before it stays, and so does what is after it once a page begins as
 * it did the last time. */
void PaperLayout::place(int from, int changedEnd)
{
    if (m_placing)
        return;
    m_placing = true;
    Flow fl;
    fl.sheets = m_sheets;
    m_counts.clear();
    m_noteCount = 0;
    m_section = 0;
    m_topLevel = 0;
    int start = 0, at = 0;
    if (m_sheets) {
        // One page further back: a heading may come to join what it stands over.
        for (int i = int(m_pages.size()) - 1; i > 0; --i)
            if (m_pages[i].startAt >= 0 && m_pages[i].startAt < from) {
                start = i - 1;
                break;
            }
        while (start > 0 && m_pages[start].startAt < 0)
            --start;
        if (from <= 0 || m_pages.isEmpty())
            start = 0;
        m_made = start + 1;
        if (start == 0) {
            const PageBox p = makePage(0, 0);
            if (m_pages.isEmpty())
                m_pages << p;
            else
                m_pages[0] = p;
            fl.y = p.bodyTop;
        } else {
            PageBox &p = m_pages[start];
            fl.page = start;
            fl.y = p.startY;
            fl.soft = p.startSoft;
            fl.lastAfter = p.startAfter;
            fl.lastGap = p.startGap;
            if (p.startLast)
                fl.last = document()->findBlock(p.startAt - 1);
            p.under = p.startUnder;
            p.notes = p.startNotesHere;
            m_counts = p.counts;
            m_noteCount = p.startNotes;
            m_section = p.section;
            at = p.startAt;
        }
    } else {
        m_pages.clear();
        m_made = 0;
    }
    const qreal firstY = m_sheets ? m_pages[start].top : 0;
    bool same = false;
    int startedOn = -1;
    m_wasAt = -1;
    m_waiting.clear();
    for (QTextBlock b = document()->findBlock(at); b.isValid();) {
        QTextTable *table = outerTable(b.position());
        const int pos = b.position();
        m_topLevel = pos;
        if (m_sheets) {
            if (const int s = table ? 0 : b.blockFormat().intProperty(Prop::SectionStart); s > 0 && s != m_section && s < m_model->s.sections.size()) {
                m_section = s;
                if (fl.page == 0 && startedOn < 0)
                    m_pages[0] = makePage(0, s), fl.y = m_pages[0].bodyTop;
                else if (!m_model->s.sections[s].flows)
                    newPage(fl, false);
            }
            const PageBox &now = m_pages[fl.page];
            const bool atTop = fl.y <= now.bodyTop + 1;
            if (!table && b.blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore) {
                if (!atTop || startedOn == fl.page)
                    newPage(fl, false);
            } else if (!table && !atTop && b.blockFormat().boolProperty(Prop::KeepNext)
                       && !(fl.last.isValid() && fl.last.blockFormat().boolProperty(Prop::KeepNext))) {
                const qreal need = chainHeight(b, now.right - now.left);
                if (need > room(fl) && need < now.bodyEnd - now.bodyTop)
                    newPage(fl, true);
            }
            if (startedOn != fl.page) {
                startedOn = fl.page;
                PageBox &p = m_pages[fl.page];
                if (pos > changedEnd && m_wasAt == fl.page && m_was.startAt == pos && qAbs(m_was.startY - fl.y) < 0.01
                    && m_was.startNotes == m_noteCount && m_was.startUnder == p.under && m_was.startNotesHere == p.notes
                    && m_was.startSoft == fl.soft && m_was.startLast == fl.last.isValid() && m_was.startGap == fl.lastGap && m_was.startAfter == fl.lastAfter
                    && (!fl.last.isValid() || fl.last.position() > changedEnd) && m_was.section == p.section && m_was.number == p.number && m_was.top == p.top
                    && m_was.bodyTop == p.bodyTop && m_was.bodyEnd == p.bodyEnd && m_was.counts == m_counts) {
                    const int seen = p.from;
                    p = m_was;
                    p.from = seen;
                    same = true;
                    break;
                }
                p.startAt = pos;
                p.startY = fl.y;
                p.startUnder = p.under;
                p.startNotesHere = p.notes;
                p.startNotes = m_noteCount;
                p.startSoft = fl.soft;
                p.startLast = fl.last.isValid();
                p.startAfter = fl.lastAfter;
                p.startGap = fl.lastGap;
                p.counts = m_counts;
            }
        }
        const qreal x = m_sheets ? m_pages[fl.page].left : 0;
        const qreal w = m_sheets ? m_pages[fl.page].right - x : m_width;
        if (table) {
            placeTable(table, x, w, fl, 0);
            b = document()->findBlock(table->lastPosition() + 1);
        } else {
            placeBlock(b, x, w, fl);
            b = b.next();
        }
        if (m_made > MOST_PAGES)
            break;
    }
    if (!same && m_sheets)
        m_pages.resize(m_made);
    m_height = m_sheets ? m_pages.last().bottom() : fl.y;
    m_placing = false;
    emit documentSizeChanged(documentSize());
    emit placed(firstY);
}

QTextTable *PaperLayout::outerTable(int pos) const
{
    QTextFrame *f = document()->frameAt(pos), *root = document()->rootFrame();
    while (f && f != root && f->parentFrame() != root)
        f = f->parentFrame();
    return f == root ? nullptr : qobject_cast<QTextTable *>(f);
}

/** Whether both stand in the same cell, or both in none. */
bool PaperLayout::together(const QTextBlock &a, const QTextBlock &b) const
{
    if (!a.isValid() || !b.isValid())
        return false;
    QTextFrame *f = document()->frameAt(a.position());
    if (f != document()->frameAt(b.position()))
        return false;
    auto *t = qobject_cast<QTextTable *>(f);
    return !t || t->cellAt(a.position()) == t->cellAt(b.position());
}

/** What has to be on one page if `b` begins there. */
qreal PaperLayout::chainHeight(QTextBlock b, qreal width)
{
    qreal sum = 0, gap = 0;
    for (int i = 0; i < 12 && b.isValid(); ++i) {
        const QTextBlockFormat f = b.blockFormat();
        BlockBox *bx = box(b);
        if (i && (f.intProperty(Prop::SectionStart) > 0 || f.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore))
            return sum;                         // on another page anyhow, and that perhaps of another width
        const bool table = QTextCursor(b).currentTable();
        if (table)
            return sum + 900;
        shape(b, bx, width);
        qreal all = 0, two = 0;
        for (int l = 0; l < bx->heights.size(); ++l) {
            all += bx->heights[l];
            if (l < 2)
                two += bx->heights[l];
        }
        if (i)
            sum += m_model->s.adds ? f.topMargin() * TWIP : qMax(0.0, f.topMargin() * TWIP - gap);
        if (!f.boolProperty(Prop::KeepNext))
            return sum + (bx->heights.size() <= 3 || f.boolProperty(Prop::KeepLines) ? all : two);
        gap = f.bottomMargin() * TWIP;
        sum += all + gap;
        b = b.next();
    }
    return sum;
}

void PaperLayout::label(const QTextBlock &b, BlockBox *bx)
{
    const QTextBlockFormat f = b.blockFormat();
    const int list = f.intProperty(Prop::List);
    bx->label.clear();
    const auto it = m_model->s.lists.constFind(list);
    if (list <= 0 || it == m_model->s.lists.constEnd())
        return;
    const int lvl = qBound(0, f.intProperty(Prop::Level), 8);
    const ListLevel &lv = it->levels[lvl];
    QVector<int> &n = m_counts[it->family];
    if (n.isEmpty())
        n.fill(INT_MIN, 10);
    if (it->restart && n[9] != list && list > 0) {
        // The first of its kind: it begins again.
        if (!m_counts.contains(-list)) {
            n.fill(INT_MIN, 10);
            m_counts.insert(-list, {1});
        }
        m_counts[it->family][9] = list;
    }
    QVector<int> &c = m_counts[it->family];
    c[lvl] = c[lvl] == INT_MIN ? lv.start : c[lvl] + 1;
    for (int i = lvl + 1; i < 9; ++i)
        c[i] = INT_MIN;
    for (int i = 0; i < lvl; ++i)
        if (c[i] == INT_MIN)
            c[i] = it->levels[i].start;
    QString t = lv.text;
    if (lv.kind != QLatin1String("bullet"))
        for (int i = 0; i <= lvl; ++i)
            t.replace(u'%' + QString::number(i + 1), PaperModel::numeral(c[i], it->levels[i].kind));
    bx->label = t;
    // As the first letters, but neither underlined nor linked.
    QTextCharFormat cf = b.begin().atEnd() ? b.charFormat() : b.begin().fragment().charFormat();
    QTextCharFormat lf;
    // A bullet looks the same whatever the letters are.
    lf.setFontFamilies(lv.kind == QLatin1String("bullet") ? QStringList{QStringLiteral("Inter")} : cf.fontFamilies().toStringList());
    lf.setFontPointSize(cf.fontPointSize());
    lf.setFontWeight(lv.kind == QLatin1String("bullet") ? int(QFont::Normal) : cf.fontWeight());
    if (cf.hasProperty(QTextFormat::ForegroundBrush) && !cf.isAnchor())
        lf.setForeground(cf.foreground());
    bx->labelFormat = lf;
    bx->labelAt = (f.leftMargin() + f.textIndent()) * TWIP;
    // One that is too wide for its place pushes the text on to the next tab.
    const qreal w = QFontMetricsF(inTwips(lf.font()), paperDevice()).horizontalAdvance(t), from = f.leftMargin() * TWIP, end = bx->labelAt + w;
    qreal push = 0;
    if (w > 0 && end > from + 1) {
        qreal to = (qFloor(end / 720 + 0.01) + 1) * 720;
        for (const QTextOption::Tab &s : f.tabPositions())
            if (s.position * TWIP > end)
                to = qMin(to, s.position * TWIP);
        push = to - from;
    }
    if (push != bx->push) {
        bx->push = push;
        bx->width = -1;
    }
}

/** Whether one box is drawn round the two of them. */
bool PaperLayout::joins(const QTextBlock &a, const QTextBlock &b) const
{
    if (!a.isValid() || !b.isValid())
        return false;
    const QTextBlockFormat x = a.blockFormat(), y = b.blockFormat();
    bool any = x.background().style() != Qt::NoBrush;
    for (int p : {Prop::BoxTop, Prop::BoxRight, Prop::BoxBottom, Prop::BoxLeft}) {
        const QString s = x.stringProperty(p);
        any = any || !s.isEmpty();
        if (s != y.stringProperty(p))
            return false;
    }
    return any && x.background() == y.background() && x.leftMargin() == y.leftMargin() && x.rightMargin() == y.rightMargin()
        && !(y.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore) && together(a, b);
}

/** The notes of a row go to the page the row went to. */
void PaperLayout::takeNotes(int page)
{
    PageBox &p = m_pages[page];
    for (int id : std::as_const(m_waiting)) {
        if (p.notes.isEmpty())
            p.under += NOTE_GAP;
        p.under += noteHeight(id);
        p.notes << id;
    }
    m_waiting.clear();
}

void PaperLayout::placeBlock(const QTextBlock &b, qreal x, qreal width, Flow &fl)
{
    BlockBox *bx = box(b);
    label(b, bx);
    for (int k = 0; k < 2; ++k) {
        shape(b, bx, width);
        // A note that has got another number is another width.
        bool other = false;
        for (int i = 0; i < bx->notes.size(); ++i)
            if (int &n = m_numbers[bx->notes[i].second]; n != m_noteCount + i + 1)
                n = m_noteCount + i + 1, other = true;
        if (!other)
            break;
        bx->width = -1;
    }
    m_noteCount += int(bx->notes.size());
    const QTextBlockFormat f = b.blockFormat();
    QTextLayout *tl = b.layout();
    const int n = int(bx->heights.size());
    if (m_sheets && !bx->notes.isEmpty()) {
        const PageBox &p = m_pages[qMin(fl.page, int(m_pages.size()) - 1)];
        for (const auto &note : std::as_const(bx->notes))
            if (const QTextDocument *d = m_model->sub(note.second))
                PaperModel::layoutOf(d)->setWidth(p.right - p.left - NOTE_IN);
    }
    if (!fl.sheets && m_sheets)
        for (const auto &note : std::as_const(bx->notes))
            m_waiting << note.second;
    if (f.boolProperty(Prop::Hidden) && b.length() == 1) {
        bx->at = QPointF(x, fl.y);
        bx->top = bx->bottom = fl.y;
        return;
    }
    const bool snug = f.boolProperty(Prop::Snug) && fl.last.isValid() && PaperModel::styleOf(fl.last) == PaperModel::styleOf(b);
    if (snug && fl.last.blockFormat().boolProperty(Prop::Snug))
        fl.y -= fl.lastAfter;
    else if (fl.last.isValid() && !m_model->s.adds)      // of two spaces the larger counts
        fl.y -= qMin(fl.lastGap, f.topMargin() * TWIP);
    const bool joined = fl.last.isValid() && joins(fl.last, b);
    const BoxLine boxTop = boxLine(f, Prop::BoxTop), boxEnd = boxLine(f, Prop::BoxBottom);
    qreal before = (fl.soft && fl.y <= m_pages[fl.page].bodyTop + fl.head + 1) || snug ? 0 : f.topMargin() * TWIP;
    if (boxTop.on() && !joined)
        before += (boxTop.space + boxTop.width) * TWIP;
    const qreal after = boxEnd.on() && !joins(b, b.next()) ? (boxEnd.space + boxEnd.width) * TWIP : 0;
    fl.y += before;
    fl.soft = false;
    int i = 0, noteAt = 0;
    bool first = true;
    while (i < n) {
        int k = n - i;
        if (fl.sheets) {
            const PageBox &p = m_pages[fl.page];
            const qreal have = p.bodyEnd - fl.y;
            const bool atTop = fl.y <= p.bodyTop + fl.head + before + 1;
            qreal sum = 0, notes = p.under;
            int fit = 0, na = noteAt;
            while (i + fit < n) {
                qreal more = 0;
                for (int j = na; j < bx->notes.size() && bx->notes[j].first == i + fit; ++j)
                    more += noteHeight(bx->notes[j].second);
                if (more > 0 && notes <= 0)
                    more += NOTE_GAP;
                if (sum + bx->heights[i + fit] + notes + more + (i + fit + 1 == n ? after : 0) > have + 2)
                    break;
                notes += more;
                sum += bx->heights[i + fit];
                while (na < bx->notes.size() && bx->notes[na].first == i + fit)
                    ++na;
                ++fit;
            }
            if (i + fit < n) {
                k = fit;
                if (!f.boolProperty(Prop::Loose)) {
                    if (n - (i + k) == 1 && k > 0)
                        --k;                    // not one line alone on the next page
                    if (i == 0 && k < 2)
                        k = 0;                  // nor one alone on this
                }
                if (i == 0 && f.boolProperty(Prop::KeepLines))
                    k = 0;
                if (k <= 0) {
                    if (!atTop && m_made < MOST_PAGES) {
                        newPage(fl, true);
                        fl.soft = false;
                        if (first && boxTop.on())
                            fl.y += (boxTop.space + boxTop.width) * TWIP;
                        before = 0;
                        continue;
                    }
                    k = qMax(1, fit);
                }
            }
        }
        if (first) {
            bx->at = QPointF(x, fl.y);
            bx->top = fl.y - (boxTop.on() && !joined ? boxTop.space * TWIP : 0);
            first = false;
        }
        for (int j = 0; j < k; ++j, ++i) {
            BlockBox::Line &l = bx->lines[i];
            l.top = fl.y - bx->at.y();
            QTextLine tline = tl->lineAt(i);
            tline.setPosition(QPointF(tline.x(), l.top + l.up));
            fl.y += bx->heights[i];
            if (fl.sheets)
                for (; noteAt < bx->notes.size() && bx->notes[noteAt].first == i; ++noteAt) {
                    PageBox &p = m_pages[fl.page];
                    if (p.notes.isEmpty())
                        p.under += NOTE_GAP;
                    p.under += noteHeight(bx->notes[noteAt].second);
                    p.notes << bx->notes[noteAt].second;
                }
        }
        if (i < n) {
            newPage(fl, true);
            fl.soft = false;
        }
    }
    bx->bottom = fl.y + (after > 0 ? boxEnd.space * TWIP : 0);
    fl.lastGap = f.bottomMargin() * TWIP;
    fl.lastAfter = fl.lastGap + after;
    fl.y += fl.lastAfter;
    fl.last = b;
}

// ── tables ─────────────────────────────────────────────────────

void PaperLayout::placeInside(QTextFrame::iterator it, qreal x, qreal width, Flow &fl, int depth)
{
    for (; !it.atEnd(); ++it) {
        if (auto *t = qobject_cast<QTextTable *>(it.currentFrame()))
            placeTable(t, x, width, fl, depth + 1);
        else if (it.currentBlock().isValid())
            placeBlock(it.currentBlock(), x, width, fl);
    }
}

void PaperLayout::shiftInside(QTextFrame::iterator it, qreal by, int depth)
{
    for (; !it.atEnd(); ++it) {
        if (auto *t = qobject_cast<QTextTable *>(it.currentFrame())) {
            TableBox &tb = m_tables[t->objectIndex()];
            tb.top += by, tb.bottom += by;
            for (TableBox::Row &r : tb.rows)
                r.top += by, r.bottom += by;
            if (depth < DEEPEST)
                for (int r = 0; r < t->rows(); ++r)
                    for (int c = 0; c < t->columns(); ++c)
                        if (const QTextTableCell cell = t->cellAt(r, c); cell.row() == r && cell.column() == c)
                            shiftInside(cell.begin(), by, depth + 1);
        } else if (it.currentBlock().isValid()) {
            BlockBox *bx = box(it.currentBlock());
            bx->at.ry() += by;
            bx->top += by, bx->bottom += by;
        }
    }
}

static qreal padOf(const QTextTableCellFormat &f, int prop, qreal otherwise)
{
    return (f.hasProperty(prop) ? f.doubleProperty(prop) : otherwise) * TWIP;
}

/** Lay the cells that begin in a row from `fl` on; returns how far down they
    reach. */
qreal PaperLayout::placeRow(QTextTable *t, TableBox &tb, int row, qreal, Flow &fl, int depth)
{
    const Flow begin = fl;
    qreal end = fl.y;
    int endPage = fl.page;
    const qreal pad = t->format().cellPadding();
    qreal above = 0;                            // the line over the row takes room as well
    for (int c = 0; c < t->columns(); ++c)
        if (const QTextTableCell cell = t->cellAt(row, c); cell.row() == row)
            above = qMax(above, cell.format().doubleProperty(QTextFormat::TableCellTopBorder) * TWIP);
    for (int c = 0; c < t->columns(); ++c) {
        const QTextTableCell cell = t->cellAt(row, c);
        if (cell.row() != row || cell.column() != c)
            continue;
        const QTextTableCellFormat cf = cell.format().toTableCellFormat();
        Flow in = begin;
        in.last = QTextBlock();
        in.lastAfter = 0;
        in.soft = false;
        const qreal l = padOf(cf, QTextFormat::TableCellLeftPadding, pad), r = padOf(cf, QTextFormat::TableCellRightPadding, pad);
        in.y += padOf(cf, QTextFormat::TableCellTopPadding, pad) + above;
        const qreal x0 = tb.cols[c] + l, x1 = tb.cols[qMin(int(tb.cols.size()) - 1, c + cell.columnSpan())] - r;
        placeInside(cell.begin(), x0, qMax(200.0, x1 - x0), in, depth);
        in.y += padOf(cf, QTextFormat::TableCellBottomPadding, pad);
        if (cell.rowSpan() > 1) {
            // It has all its rows to fit in.
            tb.rows[row + cell.rowSpan() - 1].bottom = qMax(tb.rows[row + cell.rowSpan() - 1].bottom, in.y);
            continue;
        }
        end = qMax(end, in.y);
        endPage = qMax(endPage, in.page);
    }
    fl.page = endPage;
    const qreal want = t->cellAt(row, 0).format().doubleProperty(Prop::RowHeight) * TWIP;
    if (want < 0)
        end = begin.y - want;
    else if (endPage == begin.page)
        end = qMax(end, begin.y + want);
    return end;
}

void PaperLayout::placeTable(QTextTable *t, qreal x, qreal width, Flow &fl, int depth)
{
    TableBox tb;
    const QTextTableFormat f = t->format();
    const int rows = t->rows(), cols = t->columns();
    tb.rows.resize(rows);
    // ── how wide
    const QVector<QTextLength> want = f.columnWidthConstraints();
    qreal whole = f.width().type() == QTextLength::PercentageLength ? width * f.width().rawValue() / 100
                : f.width().type() == QTextLength::FixedLength ? f.width().rawValue() * TWIP : 0;
    QVector<qreal> w(cols, -1);
    qreal sum = 0;
    int open = 0;
    for (int c = 0; c < cols; ++c) {
        const QTextLength l = want.value(c);
        if (l.type() == QTextLength::FixedLength && l.rawValue() > 0)
            w[c] = l.rawValue() * TWIP;
        else if (l.type() == QTextLength::PercentageLength && l.rawValue() > 0)
            w[c] = (whole > 0 ? whole : width) * l.rawValue() / 100;
        if (w[c] < 0)
            ++open;
        else
            sum += w[c];
    }
    if (whole <= 0)
        whole = open ? width : sum;
    for (qreal &v : w)
        if (v < 0)
            v = qMax(300.0, (whole - sum) / open);
    if (!open && sum > 0 && qAbs(sum - whole) > 1)
        for (qreal &v : w)
            v *= whole / sum;
    whole = std::accumulate(w.cbegin(), w.cend(), 0.0);
    const Qt::Alignment al = f.alignment() & Qt::AlignHorizontal_Mask;
    tb.x = x + f.doubleProperty(Prop::Indent) * TWIP;
    if (al & Qt::AlignRight)
        tb.x = x + width - whole;
    else if (al & Qt::AlignHCenter)
        tb.x = x + (width - whole) / 2;
    tb.cols << tb.x;
    for (qreal v : std::as_const(w))
        tb.cols << tb.cols.last() + v;
    // ── how high
    tb.heads = qBound(0, f.headerRowCount(), rows - 1);
    fl.y += f.topMargin() * TWIP;
    fl.soft = false;
    fl.last = QTextBlock();
    fl.lastAfter = fl.lastGap = 0;
    tb.top = fl.y;
    const bool sheets = fl.sheets;
    Flow in = fl;
    in.table = &tb;
    in.head = 0;
    if (depth >= DEEPEST) {
        for (TableBox::Row &r : tb.rows)
            r.top = r.bottom = fl.y;
        m_tables.insert(t->objectIndex(), tb);
        return;
    }
    for (int r = 0; r < rows; ++r) {
        const int notes = m_noteCount;
        const QHash<int, QVector<int>> counts = m_counts;
        const auto back = [&] {
            // Laid twice, counted once.
            m_noteCount = notes;
            m_counts = counts;
            if (sheets)
                m_waiting.clear();
        };
        const qreal spans = tb.rows[r].bottom;
        Flow one = in;
        one.sheets = false;
        qreal end = placeRow(t, tb, r, x, one, depth);
        // Down to where the cells that began further up end.
        if (spans > 0)
            end = qMax(end, spans);
        tb.rows[r].top = in.y;
        bool split = false;
        if (sheets) {
            qreal need = end - in.y;
            for (int id : std::as_const(m_waiting))
                need += noteHeight(id);
            const bool whole1 = t->cellAt(r, 0).format().boolProperty(Prop::RowWhole);
            const PageBox &p = m_pages[in.page];
            const qreal left = room(in), page = p.bodyEnd - p.bodyTop - in.head;
            if (need > left + 2) {
                const bool atTop = in.y <= p.bodyTop + in.head + 1;
                if (!atTop && (whole1 || need > page || left < 900 || r < tb.heads) && (need <= page || left < 1600)) {
                    newPage(in, true);
                    in.soft = false;
                    back();
                    one = in;
                    one.sheets = false;
                    for (int q = r; q < rows; ++q)
                        if (tb.rows[q].bottom > 0)
                            tb.rows[q].bottom = 0;
                    end = placeRow(t, tb, r, x, one, depth);
                    tb.rows[r].top = in.y;
                }
                if (end - in.y > room(in) + 2) {
                    back();
                    Flow over = in;
                    end = placeRow(t, tb, r, x, over, depth);
                    in.page = over.page;
                    split = true;
                }
            }
        }
        tb.rows[r].bottom = end;
        if (sheets && !split)
            takeNotes(in.page);
        if (!split) {
            for (int c = 0; c < cols; ++c) {
                const QTextTableCell cell = t->cellAt(r, c);
                const int first = cell.row();
                if (first + cell.rowSpan() - 1 != r || cell.column() != c)
                    continue;
                const QTextCharFormat cf = cell.format();
                const auto va = cf.verticalAlignment();
                if (va != QTextCharFormat::AlignMiddle && va != QTextCharFormat::AlignBottom)
                    continue;
                const QTextTableCellFormat pf = cf.toTableCellFormat();
                BlockBox *last = box(cell.lastCursorPosition().block());
                const qreal used = last->at.y() + (last->lines.isEmpty() ? 0 : last->lines.last().top + last->lines.last().height)
                                 + padOf(pf, QTextFormat::TableCellBottomPadding, f.cellPadding());
                const qreal spare = end - used;
                if (spare > 1 && (!sheets || pageAt(tb.rows[first].top) == pageAt(end - 1)))
                    shiftInside(cell.begin(), va == QTextCharFormat::AlignMiddle ? spare / 2 : spare, depth);
            }
        }
        in.y = end;
        if (r + 1 == tb.heads) {
            tb.headHeight = end - tb.top;
            in.head = tb.headHeight < 6000 ? tb.headHeight : 0;
        }
    }
    tb.bottom = in.y;
    fl.page = in.page;
    fl.y = in.y + f.bottomMargin() * TWIP;
    m_tables.insert(t->objectIndex(), tb);
}

// ── painting ───────────────────────────────────────────────────

/** Tabs of the first line are not those of the others; see shape(). */
class FirstLine
{
public:
    FirstLine(QTextLayout *layout, const BlockBox *box, int line) : tl(box->twice && line == 0 ? layout : nullptr), bx(box)
    {
        if (tl)
            set(bx->firstStops);
    }
    ~FirstLine()
    {
        if (tl)
            set(bx->stops);
    }

private:
    void set(const QList<QTextOption::Tab> &tabs)
    {
        QTextOption o = tl->textOption();
        o.setTabs(tabs);
        tl->setTextOption(o);
    }
    QTextLayout *tl;
    const BlockBox *bx;
};

void PaperLayout::draw(QPainter *p, const PaintContext &)
{
    drawFlow(p, PaperLook());
}

/** The paragraph or table that is at a height. Without sheets everything is
    below what is before it. */
int PaperLayout::elementAt(qreal y) const
{
    if (m_sheets)
        return m_pages[pageAt(y)].from;
    int lo = 0, hi = document()->blockCount() - 1;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        QTextBlock b = document()->findBlockByNumber(mid);
        qreal end = box(b)->bottom;
        if (QTextTable *t = outerTable(b.position())) {
            end = tableBox(t) ? tableBox(t)->bottom : end;
            b = document()->findBlock(t->lastPosition());
        }
        if (end < y)
            lo = b.blockNumber() + 1;
        else
            hi = mid;
    }
    const QTextBlock b = document()->findBlockByNumber(qMin(lo, document()->blockCount() - 1));
    const QTextTable *t = outerTable(b.position());
    return t ? t->firstPosition() : b.position();
}

void PaperLayout::drawBody(QPainter *p, qreal top, qreal bottom, int from, const PaperLook &look)
{
    PaperLook band = look;
    band.clip.setTop(qMax(band.clip.top(), top));
    band.clip.setBottom(qMin(band.clip.bottom(), bottom));
    if (band.clip.height() <= 0)
        return;
    m_look = &band;
    for (QTextBlock b = document()->findBlock(from); b.isValid();) {
        if (QTextTable *t = outerTable(b.position())) {
            const TableBox *tb = tableBox(t);
            if (!tb || tb->top > band.clip.bottom())
                break;
            drawTable(p, t, band, 0);
            b = document()->findBlock(t->lastPosition() + 1);
        } else {
            if (box(b)->top > band.clip.bottom())
                break;
            drawBlock(p, b, band);
            b = b.next();
        }
    }
    m_look = nullptr;
}

void PaperLayout::drawFlow(QPainter *p, const PaperLook &look)
{
    if (m_sheets)
        return;
    PaperLook l = look;
    if (!l.clip.isValid())
        l.clip = QRectF(-1000, 0, m_width + 2000, m_height);
    // Alone at the head of a page, its fields are as wide as what they say there.
    drawBody(p, l.clip.top(), l.clip.bottom(), elementAt(l.clip.top()), l);
}

void PaperLayout::drawPage(QPainter *p, int page, const PaperLook &look)
{
    const PageBox &pg = m_pages[page];
    PaperLook l = look;
    l.page = page;
    l.pages = pageCount();
    p->save();
    p->translate(0, -pg.top);
    if (!l.clip.isValid())
        l.clip = QRectF(0, pg.top, pg.size.width(), pg.size.height());
    // What is not being written in stands back.
    if (l.areaStrip)
        p->setOpacity(0.4);
    drawBody(p, pg.top, pg.bodyEnd - pg.under + 40, pg.from, l);
    if (!pg.notes.isEmpty()) {
        const qreal y = pg.bodyEnd - pg.under + NOTE_GAP * 0.55;
        p->setPen(QPen(look.dark ? QColor(0x66, 0x66, 0x66) : QColor(0x9a, 0x9a, 0x9a), 8));
        p->drawLine(QPointF(pg.left, y), QPointF(pg.left + 2000, y));
        for (int id : pg.notes) {
            const QRectF r = noteRect(page, id);
            PaperLayout *in = PaperModel::layoutOf(m_model->sub(id));
            QTextCharFormat f = m_model->sub(id)->begin().charFormat();
            p->setFont(inTwips(f.font(), 0.8));
            p->setPen(look.ink());
            const BlockBox *first = in->box(m_model->sub(id)->begin());
            const QTextLine line = m_model->sub(id)->begin().layout()->lineAt(0);
            p->drawText(QPointF(pg.left + 20, r.top() + first->at.y() + (line.isValid() ? line.y() + line.ascent() : 0)), QString::number(noteNumber(id)));
            p->save();
            p->translate(r.topLeft());
            PaperLook n = l;
            n.from = id == l.area ? l.areaFrom : -1;
            n.to = id == l.area ? l.areaTo : -1;
            n.table = nullptr;
            n.found.clear();
            n.clip = QRectF(-400, 0, r.width() + 800, r.height());
            in->drawFlow(p, n);
            p->restore();
        }
    }
    for (const bool foot : {false, true}) {
        QTextDocument *d = m_model->sub(strip(page, foot));
        if (!d)
            continue;
        PaperLayout *in = PaperModel::layoutOf(d);
        in->setWidth(pg.right - pg.left);
        const QRectF r = stripRect(page, foot);
        PaperLook n = l;
        const bool here = l.areaStrip && strip(page, foot) == l.area;
        p->setOpacity(l.forPrint || here ? 1 : 0.62);
        n.from = here && page == l.areaPage ? l.areaFrom : -1;
        n.to = here && page == l.areaPage ? l.areaTo : -1;
        n.table = nullptr;
        n.found.clear();
        n.clip = QRectF(-400, 0, r.width() + 800, r.height());
        in->m_look = &n;
        in->again(d->toRawText().contains(QChar::ObjectReplacementCharacter));
        in->m_look = nullptr;
        p->save();
        p->translate(r.topLeft());
        in->drawFlow(p, n);
        p->restore();
    }
    p->restore();
}

static void drawEdge(QPainter *p, const QPointF &a, const QPointF &b, const BoxLine &l, const PaperLook &look)
{
    if (!l.on())
        return;
    QPen pen(l.color.isValid() ? look.seen(l.color) : look.ink(), qMax(5.0, l.width * TWIP), Qt::SolidLine, Qt::FlatCap);
    if (l.kind == QLatin1String("dashed"))
        pen.setDashPattern({4, 3});
    else if (l.kind == QLatin1String("dotted"))
        pen.setDashPattern({1, 1.6});
    p->setPen(pen);
    if (l.kind == QLatin1String("double")) {
        const QPointF by = a.x() == b.x() ? QPointF(l.width * TWIP * 1.2, 0) : QPointF(0, l.width * TWIP * 1.2);
        p->drawLine(a - by, b - by);
        p->drawLine(a + by, b + by);
        return;
    }
    p->drawLine(a, b);
}

void PaperLayout::drawBlock(QPainter *p, const QTextBlock &b, const PaperLook &look)
{
    const BlockBox *bx = box(b);
    const QTextBlockFormat f = b.blockFormat();
    if (bx->bottom < look.clip.top() || bx->top > look.clip.bottom() || (f.boolProperty(Prop::Hidden) && b.length() == 1))
        return;
    QTextLayout *tl = b.layout();
    // ── what is behind it
    const bool filled = f.background().style() != Qt::NoBrush;
    const BoxLine et = boxLine(f, Prop::BoxTop), er = boxLine(f, Prop::BoxRight), eb = boxLine(f, Prop::BoxBottom), el = boxLine(f, Prop::BoxLeft);
    if (filled || et.on() || er.on() || eb.on() || el.on()) {
        const QTextBlock up = b.previous(), down = b.next();
        const bool ju = joins(up, b), jd = joins(b, down);
        qreal top = ju && box(up)->bottom <= bx->top ? box(up)->bottom : bx->top, bottom = bx->bottom;
        const bool cutTop = top < look.clip.top() - 1, cutEnd = bottom > look.clip.bottom() + 1;
        top = qMax(top, look.clip.top());
        bottom = qMin(bottom, look.clip.bottom());
        const qreal x0 = bx->at.x() + f.leftMargin() * TWIP + qMin(0.0, f.intProperty(Prop::List) ? 0 : f.textIndent() * TWIP) - el.space * TWIP;
        const qreal x1 = bx->at.x() + bx->width - f.rightMargin() * TWIP + er.space * TWIP;
        if (filled)
            p->fillRect(QRectF(QPointF(x0, top), QPointF(x1, bottom)), look.seen(f.background().color(), true));
        if (!ju && !cutTop)
            drawEdge(p, {x0, top}, {x1, top}, et, look);
        if (!jd && !cutEnd)
            drawEdge(p, {x0, bottom}, {x1, bottom}, eb, look);
        drawEdge(p, {x0, top}, {x0, bottom}, el, look);
        drawEdge(p, {x1, top}, {x1, bottom}, er, look);
    }
    // ── what is selected
    const int at = b.position(), len = b.length();
    const auto wash = [&](int from, int to, const QColor &c) {
        for (int i = 0; i < tl->lineCount() && i < bx->lines.size(); ++i) {
            const QTextLine l = tl->lineAt(i);
            const int s = l.textStart(), e = s + l.textLength();
            if (to <= s || from > e || (from == e && i + 1 < tl->lineCount()))
                continue;
            const FirstLine tabs(tl, bx, i);
            const qreal y = bx->at.y() + bx->lines[i].top;
            const qreal x0 = l.cursorToX(qMax(from, s));
            qreal x1 = l.cursorToX(qMin(to, e));
            if (to > e && i + 1 == tl->lineCount())
                x1 += 90;                       // the end of the paragraph too
            if (y + bx->lines[i].height >= look.clip.top() && y <= look.clip.bottom())
                p->fillRect(QRectF(bx->at.x() + qMin(x0, x1), y, qAbs(x1 - x0), bx->lines[i].height), c);
        }
    };
    const QColor ink = look.ink();
    const auto weak = [&](qreal a) { QColor c = ink; c.setAlphaF(a); return c; };
    for (const auto &h : look.found)
        if (h.first < at + len && h.first + h.second > at)
            wash(h.first - at, h.first + h.second - at, weak(0.13));
    if (look.from < look.to && look.from < at + len && look.to > at)
        wash(qMax(0, look.from - at), look.to - at, weak(look.dark ? 0.26 : 0.17));
    // ── its number
    if (!bx->label.isEmpty() && !bx->lines.isEmpty()) {
        const QTextLine l = tl->lineAt(0);
        const qreal y = bx->at.y() + l.y();
        if (y + l.height() >= look.clip.top() && y <= look.clip.bottom()) {
            p->setFont(inTwips(bx->labelFormat.font()));
            p->setPen(bx->labelFormat.hasProperty(QTextFormat::ForegroundBrush) ? look.seen(bx->labelFormat.foreground().color()) : ink);
            p->drawText(QPointF(bx->at.x() + bx->labelAt, y + l.ascent()), bx->label);
        }
    }
    // ── the letters
    QList<QTextLayout::FormatRange> over;
    eachRun(b, [&](int from, int n, const QTextCharFormat &c) {
        QTextCharFormat o;
        if (look.dark && c.hasProperty(QTextFormat::ForegroundBrush))
            o.setForeground(look.seen(c.foreground().color()));
        if (look.dark && c.hasProperty(QTextFormat::BackgroundBrush))
            o.setBackground(look.seen(c.background().color(), true));
        if (c.hasProperty(Prop::Removed)) {
            o.setFontStrikeOut(true);
            o.setForeground(weak(0.5));
        } else if (c.hasProperty(Prop::Added)) {
            o.setUnderlineStyle(QTextCharFormat::DotLine);
            o.setUnderlineColor(ink);
        }
        if (look.marks && c.hasProperty(Prop::Comment))
            o.setBackground(weak(c.intProperty(Prop::Comment) == look.remark ? 0.22 : 0.09));
        if (!o.isEmpty())
            over << QTextLayout::FormatRange{from - at, n, o};
    });
    p->setPen(ink);
    if (bx->twice && tl->lineCount() > 0) {
        const QTextLine l = tl->lineAt(0);
        const QRectF one(QPointF(look.clip.left(), bx->at.y() + l.y() + 1), QPointF(look.clip.right(), bx->at.y() + l.y() + l.height() - 1));
        if (one.intersects(look.clip)) {
            const FirstLine tabs(tl, bx, 0);
            tl->draw(p, bx->at, over, one);
        }
        if (tl->lineCount() > 1) {
            QRectF rest = look.clip;
            rest.setTop(qMax(rest.top(), one.bottom() + 2));
            if (rest.height() > 0)
                tl->draw(p, bx->at, over, rest);
        }
    } else {
        tl->draw(p, bx->at, over, look.clip);
    }
    // ── dots that lead to a tab
    if (bx->tabs && !f.tabPositions().isEmpty()) {
        const QString text = b.text();
        const QList<QTextOption::Tab> own = f.tabPositions();
        for (int i = int(text.indexOf(u'\t')); i >= 0; i = int(text.indexOf(u'\t', i + 1))) {
            const QTextLine l = tl->lineForTextPosition(i);
            if (!l.isValid())
                break;
            const FirstLine tabs(tl, bx, l.lineNumber());
            const qreal x0 = l.cursorToX(i), x1 = l.cursorToX(i + 1), y = bx->at.y() + l.y() + l.ascent();
            const QTextOption::Tab *stop = nullptr;
            for (const QTextOption::Tab &t : own)
                if (t.position * TWIP > x0 + 1 && (!stop || t.position < stop->position))
                    stop = &t;
            if (!stop || stop->delimiter != u'.' || y < look.clip.top() || y > look.clip.bottom() + 100)
                continue;
            const qreal size = b.charFormat().fontPointSize() * TWIP, step = qMax(60.0, size * 0.42), dot = qMax(8.0, size * 0.075);
            p->setPen(Qt::NoPen);
            p->setBrush(look.seen(QColor(0x9a, 0x9a, 0x9a)));
            p->setRenderHint(QPainter::Antialiasing);
            for (qreal x = (qCeil((x0 + step) / step)) * step; x < x1 - step * 0.8; x += step)
                p->drawEllipse(QPointF(bx->at.x() + x, y - dot), dot, dot);
            p->setBrush(Qt::NoBrush);
        }
    }
}

void PaperLayout::drawInside(QPainter *p, QTextFrame::iterator it, const PaperLook &look, int depth)
{
    for (; !it.atEnd(); ++it) {
        if (auto *t = qobject_cast<QTextTable *>(it.currentFrame()))
            drawTable(p, t, look, depth + 1);
        else if (it.currentBlock().isValid())
            drawBlock(p, it.currentBlock(), look);
    }
}

void PaperLayout::drawTable(QPainter *p, QTextTable *t, const PaperLook &look, int depth)
{
    const TableBox *tb = tableBox(t);
    if (!tb || depth >= DEEPEST || tb->rows.size() != t->rows() || tb->cols.size() != t->columns() + 1)
        return;
    const auto oneRow = [&](int r, const PaperLook &l) {
        for (int c = 0; c < t->columns(); ++c) {
            const QTextTableCell cell = t->cellAt(r, c);
            // Of one that spans rows the first in sight does the painting.
            if (cell.column() != c || (cell.row() != r && !(tb->rows[r - 1].bottom <= l.clip.top())))
                continue;
            const int last = cell.row() + cell.rowSpan() - 1;
            const QTextTableCellFormat f = cell.format().toTableCellFormat();
            QRectF at(QPointF(tb->cols[c], tb->rows[cell.row()].top), QPointF(tb->cols[c + cell.columnSpan()], tb->rows[last].bottom));
            qreal upper = l.clip.top(), lower = l.clip.bottom();
            if (m_sheets && !m_pages.isEmpty()) {
                // One that goes on on the next page ends with the text of this one.
                const PageBox &pg = m_pages[pageAt(l.clip.center().y())];
                if (at.top() < pg.top)
                    upper = qMax(upper, pg.bodyTop);
                if (at.bottom() > pg.bottom())
                    for (int q = r; q <= last && tb->rows[q].top < pg.bottom(); ++q)
                        lower = tb->rows[q].bottom <= pg.bottom() ? tb->rows[q].bottom : pg.bodyEnd;
            }
            const QRectF seen(QPointF(at.left(), qMax(at.top(), upper)), QPointF(at.right(), qMin(at.bottom(), lower)));
            if (seen.height() <= 0)
                continue;
            if (f.background().style() != Qt::NoBrush)
                p->fillRect(seen, l.seen(f.background().color(), true));
            if (l.table == t && r >= l.row && r < l.row + l.rows && c >= l.col && c < l.col + l.cols) {
                QColor wash = l.ink();
                wash.setAlphaF(l.dark ? 0.24 : 0.15);
                p->fillRect(seen, wash);
            }
            drawInside(p, cell.begin(), l, depth);
            const auto edge = [&](qreal width, const QBrush &brush, QTextFrameFormat::BorderStyle style, const QPointF &a, const QPointF &b) {
                if (width <= 0 || style == QTextFrameFormat::BorderStyle_None)
                    return;
                BoxLine e;
                e.width = width;
                e.color = brush.style() == Qt::NoBrush ? QColor() : brush.color();
                e.kind = style == QTextFrameFormat::BorderStyle_Dashed ? QStringLiteral("dashed")
                       : style == QTextFrameFormat::BorderStyle_Dotted ? QStringLiteral("dotted")
                       : style == QTextFrameFormat::BorderStyle_Double ? QStringLiteral("double") : QString();
                drawEdge(p, a, b, e, l);
            };
            edge(f.topBorder(), f.topBorderBrush(), f.topBorderStyle(), seen.topLeft(), seen.topRight());
            edge(f.bottomBorder(), f.bottomBorderBrush(), f.bottomBorderStyle(), seen.bottomLeft(), seen.bottomRight());
            edge(f.leftBorder(), f.leftBorderBrush(), f.leftBorderStyle(), seen.topLeft(), seen.bottomLeft());
            edge(f.rightBorder(), f.rightBorderBrush(), f.rightBorderStyle(), seen.topRight(), seen.bottomRight());
            if (l.marks && !l.forPrint && f.topBorder() <= 0 && f.bottomBorder() <= 0 && f.leftBorder() <= 0 && f.rightBorder() <= 0) {
                // Without lines of its own it still has to be found.
                QColor faint = l.ink();
                faint.setAlphaF(0.12);
                p->setPen(QPen(faint, 8, Qt::DotLine));
                p->setBrush(Qt::NoBrush);
                p->drawRect(seen);
            }
        }
    };
    // The headings again, on a page the table goes on on.
    PaperLook under = look;
    for (const auto &rep : tb->repeats) {
        const qreal y = rep.second;
        if (y + tb->headHeight < look.clip.top() || y > look.clip.bottom())
            continue;
        p->save();
        p->translate(0, y - tb->top);
        PaperLook l = look;
        l.clip = QRectF(look.clip.left(), tb->top, look.clip.width(), tb->headHeight);
        l.from = l.to = -1;
        l.table = nullptr;
        for (int r = 0; r < tb->heads; ++r)
            oneRow(r, l);
        p->restore();
        if (y <= look.clip.top() + 1 || (m_sheets && pageAt(y + 1) == pageAt(look.clip.center().y())))
            under.clip.setTop(qMax(under.clip.top(), y + tb->headHeight));
    }
    int r = 0;
    while (r < tb->rows.size() && tb->rows[r].bottom <= under.clip.top())
        ++r;
    for (; r < tb->rows.size() && tb->rows[r].top < under.clip.bottom(); ++r)
        oneRow(r, under);
}

// ── where is what ──────────────────────────────────────────────

int PaperLayout::hitBlock(const QTextBlock &b, const QPointF &at) const
{
    const BlockBox *bx = box(b);
    QTextLayout *tl = b.layout();
    const int n = qMin(tl->lineCount(), int(bx->lines.size()));
    if (!n)
        return b.position();
    int i = 0;
    const qreal y = at.y() - bx->at.y();
    while (i + 1 < n && y >= bx->lines[i + 1].top
           && !(m_sheets && pageAt(bx->at.y() + bx->lines[i + 1].top + 1) > pageAt(at.y())))
        ++i;
    // A paragraph that began on the page before is hit where it goes on.
    while (m_sheets && i + 1 < n && pageAt(bx->at.y() + bx->lines[i].top + 1) < pageAt(at.y()))
        ++i;
    const QTextLine l = tl->lineAt(i);
    const FirstLine tabs(tl, bx, i);
    int pos = l.xToCursor(at.x() - bx->at.x());
    if (pos == l.textStart() + l.textLength() && i + 1 < n && pos > l.textStart())
        pos = tl->previousCursorPosition(pos);
    return b.position() + qBound(0, pos, b.length() - 1);
}

int PaperLayout::hitTable(QTextTable *t, const QPointF &at, int depth) const
{
    const TableBox *tb = tableBox(t);
    if (!tb || tb->rows.isEmpty() || depth >= DEEPEST)
        return t->firstPosition();
    int r = 0, c = 0;
    while (r + 1 < tb->rows.size() && at.y() >= tb->rows[r].bottom)
        ++r;
    while (c + 1 < tb->cols.size() - 1 && at.x() >= tb->cols[c + 1])
        ++c;
    const QTextTableCell cell = t->cellAt(r, c);
    return cell.isValid() ? hitInside(cell.begin(), at, depth + 1) : t->firstPosition();
}

int PaperLayout::hitInside(QTextFrame::iterator it, const QPointF &at, int depth) const
{
    int last = -1;
    for (; !it.atEnd(); ++it) {
        if (auto *t = qobject_cast<QTextTable *>(it.currentFrame())) {
            const TableBox *tb = tableBox(t);
            if (tb && at.y() < tb->bottom)
                return hitTable(t, at, depth);
        } else if (const QTextBlock b = it.currentBlock(); b.isValid() && !b.blockFormat().boolProperty(Prop::Hidden)) {
            if (at.y() < box(b)->bottom)
                return hitBlock(b, at);
            last = b.position();
        }
    }
    return last < 0 ? 0 : hitBlock(document()->findBlock(last), at);
}

int PaperLayout::hitTest(const QPointF &point, Qt::HitTestAccuracy) const
{
    QPointF at = point;
    qreal end = m_height;
    if (m_sheets) {
        const PageBox &p = m_pages[pageAt(at.y())];
        end = p.bottom();
        at.setY(qBound(p.bodyTop, at.y(), p.bodyEnd - p.under - 1));
    }
    int last = -1;
    for (QTextBlock b = document()->findBlock(elementAt(at.y())); b.isValid();) {
        if (QTextTable *t = outerTable(b.position())) {
            const TableBox *tb = tableBox(t);
            if (tb && tb->top < end && at.y() < tb->bottom)
                return hitTable(t, at, 0);
            b = document()->findBlock(t->lastPosition() + 1);
            if (!tb || tb->top >= end)
                break;
            last = t->lastPosition();
        } else {
            const BlockBox *bx = box(b);
            if (bx->top >= end && last >= 0)
                break;
            if (at.y() < bx->bottom)
                return hitBlock(b, at);
            if (!(b.blockFormat().boolProperty(Prop::Hidden) && b.length() == 1))
                last = b.position();
            b = b.next();
        }
    }
    if (last < 0)
        return 0;
    QTextTable *t = outerTable(last);
    return t ? hitTable(t, at, 0) : hitBlock(document()->findBlock(last), at);
}

int PaperLayout::lineAt(const QTextBlock &b, int pos) const
{
    const QTextLine l = b.layout()->lineForTextPosition(pos - b.position());
    return l.isValid() ? l.lineNumber() : 0;
}

QRectF PaperLayout::caret(int pos) const
{
    const QTextBlock b = document()->findBlock(pos);
    if (!b.isValid())
        return {};
    const BlockBox *bx = box(b);
    QTextLayout *tl = b.layout();
    int rel = pos - b.position();
    // Behind what is being composed.
    if (!tl->preeditAreaText().isEmpty() && rel >= tl->preeditAreaPosition())
        rel += int(tl->preeditAreaText().size());
    const QTextLine l = tl->lineForTextPosition(rel);
    if (!l.isValid() || bx->lines.isEmpty())
        return {bx->at.x(), bx->at.y(), 0, 240};
    const FirstLine tabs(tl, bx, l.lineNumber());
    return {bx->at.x() + l.cursorToX(rel), bx->at.y() + l.y(), 0, l.ascent() + l.descent()};
}

int PaperLayout::lineEdge(int pos, bool end) const
{
    const QTextBlock b = document()->findBlock(pos);
    const QTextLine l = b.layout()->lineForTextPosition(pos - b.position());
    if (!l.isValid())
        return pos;
    if (!end)
        return b.position() + l.textStart();
    int e = l.textStart() + l.textLength();
    if (l.lineNumber() + 1 < b.layout()->lineCount())
        e = b.layout()->previousCursorPosition(e);
    return b.position() + e;
}

int PaperLayout::beside(int pos, int lines, qreal x) const
{
    const auto on = [&](const QTextBlock &b, int line) {
        const QTextLine l = b.layout()->lineAt(line);
        const BlockBox *bx = box(b);
        return l.isValid() ? hitBlock(b, QPointF(x, bx->at.y() + bx->lines.value(line).top + 1)) : b.position();
    };
    const int way = lines < 0 ? -1 : 1;
    for (int left = qAbs(lines); left > 0; --left) {
        const QTextBlock b = document()->findBlock(pos);
        const int i = lineAt(b, pos) + way;
        if (i >= 0 && i < b.layout()->lineCount()) {
            pos = on(b, i);
            continue;
        }
        QTextBlock n = way < 0 ? b.previous() : b.next();
        if (!n.isValid())
            return way < 0 ? 0 : b.position() + b.length() - 1;
        if (!together(b, n)) {
            // Out of a cell: the one under it, or past the table.
            QTextTable *t = qobject_cast<QTextTable *>(document()->frameAt(b.position()));
            const QTextTableCell cell = t ? t->cellAt(b.position()) : QTextTableCell();
            const int row = !t ? -1 : way < 0 ? cell.row() - 1 : cell.row() + cell.rowSpan();
            const bool leaves = t && (row < 0 || row >= t->rows());
            if (t && !leaves) {
                const QTextTableCell to = t->cellAt(row, cell.column());
                n = way < 0 ? to.lastCursorPosition().block() : to.firstCursorPosition().block();
            } else {
                if (t)
                    n = document()->findBlock(way < 0 ? t->firstPosition() - 1 : t->lastPosition() + 1);
                if (QTextTable *into = n.isValid() ? qobject_cast<QTextTable *>(document()->frameAt(n.position())) : nullptr; into && into != t && !(t && into == t->parentFrame())) {
                    const TableBox *tb = tableBox(into);
                    int c = 0;
                    while (tb && c + 1 < tb->cols.size() - 1 && x >= tb->cols[c + 1])
                        ++c;
                    const QTextTableCell to = into->cellAt(way < 0 ? into->rows() - 1 : 0, qMin(c, into->columns() - 1));
                    n = way < 0 ? to.lastCursorPosition().block() : to.firstCursorPosition().block();
                }
            }
            if (!n.isValid())
                return pos;
        }
        if (n.blockFormat().boolProperty(Prop::Hidden) && n.length() == 1) {
            pos = n.position();
            if (n.position() > 0 && n.next().isValid())
                ++left;                         // nothing to stop at
            else
                return pos;
            continue;
        }
        pos = on(n, way < 0 ? n.layout()->lineCount() - 1 : 0);
    }
    return pos;
}

QRectF PaperLayout::objectRect(int pos) const
{
    const QTextBlock b = document()->findBlock(pos);
    const QTextLine l = b.layout()->lineForTextPosition(pos - b.position());
    if (!l.isValid())
        return {};
    const BlockBox *bx = box(b);
    const FirstLine tabs(b.layout(), bx, l.lineNumber());
    const qreal x0 = l.cursorToX(pos - b.position()), x1 = l.cursorToX(pos - b.position() + 1);
    QTextCursor c(const_cast<QTextDocument *>(document()));
    c.setPosition(pos + 1);
    const QTextImageFormat f = c.charFormat().toImageFormat();
    const qreal w = qAbs(x1 - x0), h = f.width() > 0 ? w * f.height() / f.width() : l.ascent();
    return {bx->at.x() + qMin(x0, x1), bx->at.y() + l.y() + l.ascent() - h, w, h};
}

QTextTable *PaperLayout::tableAt(const QPointF &at) const
{
    QTextTable *t = qobject_cast<QTextTable *>(document()->frameAt(hitTest(at, Qt::FuzzyHit)));
    const TableBox *tb = t ? tableBox(t) : nullptr;
    return tb && at.y() >= tb->top && at.y() <= tb->bottom && at.x() >= tb->cols.first() - 200 && at.x() <= tb->cols.last() + 200 ? t : nullptr;
}

QTextTable *PaperLayout::edgeAt(const QPointF &at, qreal reach, int *edge) const
{
    QTextTable *t = tableAt(at);
    const TableBox *tb = t ? tableBox(t) : nullptr;
    *edge = -1;
    for (int i = 1; tb && i < tb->cols.size(); ++i)
        if (qAbs(tb->cols[i] - at.x()) < reach)
            *edge = i;
    return *edge < 0 ? nullptr : t;
}

QRectF PaperLayout::frameBoundingRect(QTextFrame *f) const
{
    if (auto *t = qobject_cast<QTextTable *>(f))
        if (const TableBox *tb = tableBox(t))
            return {tb->x, tb->top, tb->cols.last() - tb->x, tb->bottom - tb->top};
    return {0, 0, m_width, m_height};
}

QRectF PaperLayout::blockBoundingRect(const QTextBlock &b) const
{
    if (!b.isValid())
        return {};
    const BlockBox *bx = box(b);
    return {bx->at.x(), bx->top, bx->width, bx->bottom - bx->top};
}
