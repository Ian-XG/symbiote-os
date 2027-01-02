#include "Iwa.h"
#include "Paper.h"

#include "PaperLayout.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextBlock>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

/* The plainer kinds of file, and what comes from and goes to the clipboard. */

static constexpr qint64 LARGEST = 64 << 20;

/** One paragraph after the other, dressed by name. */
PaperPen::PaperPen(PaperModel *model) : m(model), c(model->doc())
{
    c.setBlockFormat(m->blockOf(QStringLiteral("Normal")));
    PaperModel::setMark(c, m->lettersOf(QStringLiteral("Normal")));
}

void PaperPen::para(const QString &style, const std::function<void(QTextBlockFormat &)> &how)
{
    QTextBlockFormat b = m->blockOf(style);
    letters = m->lettersOf(style);
    if (how)
        how(b);
    if (fresh) {
        c.setBlockFormat(b);
        PaperModel::setMark(c, letters);
    } else {
        c.insertBlock(b, letters);
    }
    fresh = false;
}

void PaperPen::item(int list, int level)
{
    para(QStringLiteral("Normal"), [&](QTextBlockFormat &b) {
        const ListLevel &l = m->s.lists[list].levels[qBound(0, level, 8)];
        b.setProperty(Prop::List, list);
        b.setProperty(Prop::Level, qBound(0, level, 8));
        b.setLeftMargin(l.left);
        b.setTextIndent(-l.hang);
        b.setBottomMargin(3);
    });
}

void PaperPen::text(const QString &t, const std::function<void(QTextCharFormat &)> &how)
{
    QTextCharFormat f = letters;
    if (how)
        how(f);
    c.insertText(t, f);
}

QTextTable *PaperPen::table(int rows, int cols, const QVector<qreal> &shares)
{
    QTextTable *t = putTable(m, c, rows, cols, shares, fresh);
    fresh = true;
    return t;
}

void PaperPen::cell(QTextTable *t, int row, int col)
{
    c = t->cellAt(row, col).firstCursorPosition();
    letters = PaperModel::markOf(c.block());
    fresh = true;
}

void PaperPen::after(QTextTable *t)
{
    c = t->lastCursorPosition();
    c.movePosition(QTextCursor::NextBlock);
    fresh = true;
}

/** A table where the cursor is. `whole` says that the paragraph it is in is
    empty and only there because something has to be. */
QTextTable *putTable(PaperModel *m, QTextCursor &c, int rows, int cols, const QVector<qreal> &shares, bool whole)
{
    const QTextBlockFormat para = m->blockOf(QStringLiteral("Normal"));
    const QTextCharFormat letters = m->lettersOf(QStringLiteral("Normal"));
    if (whole) {
        QTextBlockFormat hidden = c.blockFormat();
        hidden.setProperty(Prop::Hidden, true);
        c.setBlockFormat(hidden);
    }
    QTextTableFormat f;
    f.setBorder(0);
    f.setCellSpacing(0);
    f.setCellPadding(0);
    f.setHeaderRowCount(rows > 1 ? 1 : 0);
    f.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    QVector<QTextLength> w;
    for (int i = 0; i < cols; ++i)
        w << QTextLength(QTextLength::PercentageLength, shares.value(i, 100.0 / cols));
    f.setColumnWidthConstraints(w);
    QTextTable *t = c.insertTable(rows, cols, f);
    QTextBlockFormat in = para;
    in.setBottomMargin(0);
    in.setTopMargin(0);
    for (int r = 0; r < rows; ++r)
        for (int k = 0; k < cols; ++k) {
            QTextTableCell cell = t->cellAt(r, k);
            QTextTableCellFormat cf;
            cf.setTopPadding(4);
            cf.setBottomPadding(4);
            cf.setLeftPadding(6);
            cf.setRightPadding(6);
            cf.setVerticalAlignment(QTextCharFormat::AlignMiddle);
            cell.setFormat(cf);
            QTextCharFormat l = letters;
            if (r == 0 && rows > 1)
                l.setFontWeight(QFont::Bold);
            QTextCursor n = cell.firstCursorPosition();
            n.setBlockFormat(in);
            PaperModel::setMark(n, l);
        }
    dressTable(t, QStringLiteral("grid"));
    QTextCursor after = t->lastCursorPosition();
    after.movePosition(QTextCursor::NextBlock);
    after.setBlockFormat(para);
    PaperModel::setMark(after, letters);
    return t;
}

// ── markdown ───────────────────────────────────────────────────

static void mono(QTextCharFormat &f, PaperModel *m) { f.setFontFamilies(m->lettersOf(QStringLiteral("Code")).fontFamilies().toStringList()); }
static void linked(QTextCharFormat &f, const QString &href)
{
    f.setAnchor(true);
    f.setAnchorHref(href.left(4000));
    f.setFontUnderline(true);
}

struct Span { bool bold = false, italic = false, strike = false; QString link; };

static void inlines(PaperPen &p, const QString &t, Span s, int depth, QStringList *losses)
{
    QString now;
    const auto flush = [&] {
        if (!now.isEmpty())
            p.text(now, [&](QTextCharFormat &f) {
                if (s.bold)
                    f.setFontWeight(QFont::Bold);
                if (s.italic)
                    f.setFontItalic(true);
                if (s.strike)
                    f.setFontStrikeOut(true);
                if (!s.link.isEmpty())
                    linked(f, s.link);
            });
        now.clear();
    };
    for (int i = 0; i < t.size(); ++i) {
        const QChar c = t[i];
        if (c == u'\\' && i + 1 < t.size() && t[i + 1].isPunct()) {
            now += t[++i];
            continue;
        }
        if (c == u'`') {
            int n = 1;
            while (i + n < t.size() && t[i + n] == u'`')
                ++n;
            const int e = int(t.indexOf(QString(n, u'`'), i + n));
            if (e > 0) {
                flush();
                p.text(t.mid(i + n, e - i - n), [&](QTextCharFormat &f) { mono(f, p.m); if (s.bold) f.setFontWeight(QFont::Bold); });
                i = e + n - 1;
                continue;
            }
        }
        if ((c == u'*' || c == u'_' || c == u'~') && depth < 12) {
            const bool two = i + 1 < t.size() && t[i + 1] == c;
            const QString mark = two ? QString(2, c) : QString(c);
            const int from = i + int(mark.size());
            const bool inside = c == u'_' && i > 0 && t[i - 1].isLetterOrNumber();
            if ((c != u'~' || two) && !inside && from < t.size() && !t[from].isSpace()) {
                int e = from;
                do
                    e = int(t.indexOf(mark, e + 1));
                while (e > 0 && (t[e - 1].isSpace() || t[e - 1] == u'\\' || (!two && e + 1 < t.size() && t[e + 1] == c && t[e - 1] != c)));
                if (e > from) {
                    flush();
                    Span n = s;
                    (c == u'~' ? n.strike : two ? n.bold : n.italic) = true;
                    inlines(p, t.mid(from, e - from), n, depth + 1, losses);
                    i = e + int(mark.size()) - 1;
                    continue;
                }
            }
        }
        const bool pic = c == u'!' && i + 1 < t.size() && t[i + 1] == u'[';
        if ((c == u'[' || pic) && depth < 12) {
            const int from = i + (pic ? 2 : 1);
            int e = from, open = 1;
            for (; e < t.size() && open; ++e)
                open += t[e] == u'[' ? 1 : t[e] == u']' ? -1 : 0;
            const int close = e < t.size() && t[e] == u'(' ? int(t.indexOf(u')', e)) : -1;
            if (!open && close > 0) {
                flush();
                const QString to = t.mid(e + 1, close - e - 1).section(u' ', 0, 0);
                if (pic) {
                    if (losses && !losses->contains(QStringLiteral("pictures")))
                        *losses << QStringLiteral("pictures");
                    p.text(t.mid(from, e - 1 - from));
                } else {
                    Span n = s;
                    n.link = to;
                    inlines(p, t.mid(from, e - 1 - from), n, depth + 1, losses);
                }
                i = close;
                continue;
            }
        }
        if (c == u'<' && i + 1 < t.size() && t[i + 1].isLetter()) {
            const int e = int(t.indexOf(u'>', i));
            const QString in = t.mid(i + 1, e - i - 1);
            if (e > 0 && (in.contains(QLatin1String("://")) || (in.contains(u'@') && !in.contains(u' ')))) {
                flush();
                const QString to = in.contains(QLatin1String("://")) ? in : QStringLiteral("mailto:") + in;
                p.text(in, [&](QTextCharFormat &f) { linked(f, to); });
                i = e;
                continue;
            }
            if (e > 0 && in.startsWith(QLatin1String("br"), Qt::CaseInsensitive)) {
                now += QChar::LineSeparator;
                i = e;
                continue;
            }
        }
        now += c;
    }
    flush();
}

static QStringList cellsOf(QString l)
{
    l = l.trimmed();
    if (l.startsWith(u'|'))
        l.remove(0, 1);
    if (l.endsWith(u'|') && !l.endsWith(QLatin1String("\\|")))
        l.chop(1);
    QStringList out{QString()};
    for (int i = 0; i < l.size(); ++i)
        if (l[i] == u'\\' && i + 1 < l.size() && l[i + 1] == u'|')
            out.last() += l[++i];
        else if (l[i] == u'|')
            out << QString();
        else
            out.last() += l[i];
    for (QString &c : out)
        c = c.trimmed();
    return out;
}

static void readMarkdown(PaperModel *m, const QString &all, QStringList *losses)
{
    PaperPen p(m);
    p.c.beginEditBlock();
    const QStringList lines = all.split(u'\n');
    static const QRegularExpression head(QStringLiteral("^ {0,3}(#{1,6})\\s+(.*?)\\s*#*$")), bullet(QStringLiteral("^(\\s*)[-*+]\\s+(\\[[ xX]\\]\\s+)?(.*)$")),
        number(QStringLiteral("^(\\s*)(\\d{1,9})[.)]\\s+(.*)$")), rule(QStringLiteral("^ {0,3}([-*_])(\\s*\\1){2,}\\s*$")), fence(QStringLiteral("^\\s*(```+|~~~+)(.*)$")),
        split(QStringLiteral("^\\s*\\|?\\s*:?-+:?\\s*(\\|\\s*:?-+:?\\s*)*\\|?\\s*$"));
    int bullets = 0, numbers = 0;
    QString text;
    const auto flush = [&](const QString &style = QStringLiteral("Normal")) {
        if (!text.isEmpty()) {
            p.para(style);
            inlines(p, text, {}, 0, losses);
        }
        text.clear();
    };
    const auto join = [&](const QString &l) {
        const bool hard = l.endsWith(QLatin1String("  ")) || l.endsWith(u'\\');
        QString t = l.trimmed();
        if (hard && t.endsWith(u'\\'))
            t.chop(1);
        text += t + (hard ? QString(QChar::LineSeparator) : QStringLiteral(" "));
    };
    int i = 0;
    // A header of settings some programs put there.
    if (lines.value(0).trimmed() == QLatin1String("---"))
        for (int e = 1; e < qMin<int>(lines.size(), 60); ++e)
            if (lines[e].trimmed() == QLatin1String("---")) {
                i = e + 1;
                *losses << QStringLiteral("the settings at the top");
                break;
            }
    for (; i < lines.size(); ++i) {
        const QString &l = lines[i];
        QRegularExpressionMatch k;
        if (l.trimmed().isEmpty()) {
            text = text.trimmed();
            flush();
            continue;
        }
        const bool begins = text.isEmpty();
        if ((k = fence.match(l)).hasMatch()) {
            text = text.trimmed();
            flush();
            bool any = false;
            for (++i; i < lines.size() && !lines[i].trimmed().startsWith(k.captured(1)); ++i) {
                p.para(QStringLiteral("Code"));
                p.text(lines[i]);
                any = true;
            }
            if (!any)
                p.para(QStringLiteral("Code"));
        } else if ((k = head.match(l)).hasMatch()) {
            text = text.trimmed();
            flush();
            p.para(QStringLiteral("Heading%1").arg(qMin<int>(3, k.captured(1).size())));
            inlines(p, k.captured(2), {}, 0, losses);
            bullets = numbers = 0;
        } else if (rule.match(l).hasMatch() && begins) {
            p.para(QStringLiteral("Normal"), [](QTextBlockFormat &b) { b.setProperty(Prop::BoxBottom, QStringLiteral("0.75 0 b0b0b0 single")); });
        } else if (begins && l.contains(u'|') && i + 1 < lines.size() && lines[i + 1].contains(u'-') && split.match(lines[i + 1]).hasMatch()) {
            const QStringList heads = cellsOf(l), marks = cellsOf(lines[i + 1]);
            QList<QStringList> rows{heads};
            for (i += 2; i < lines.size() && lines[i].contains(u'|') && rows.size() < 5000; ++i)
                rows << cellsOf(lines[i]);
            --i;
            const int cols = qBound(1, int(heads.size()), 40);
            QTextTable *t = p.table(int(rows.size()), cols, {});
            for (int r = 0; r < rows.size(); ++r)
                for (int c = 0; c < cols; ++c) {
                    p.cell(t, r, c);
                    const QString a = marks.value(c);
                    if (a.endsWith(u':')) {
                        QTextBlockFormat b = p.c.blockFormat();
                        b.setAlignment(a.startsWith(u':') ? Qt::AlignHCenter : Qt::AlignRight);
                        p.c.setBlockFormat(b);
                    }
                    inlines(p, rows[r].value(c), {}, 0, losses);
                }
            p.after(t);
        } else if ((k = bullet.match(l)).hasMatch() || (k = number.match(l)).hasMatch()) {
            text = text.trimmed();
            flush();
            const bool dots = bullet.match(l).hasMatch();
            const int level = int(QString(k.captured(1)).replace(u'\t', QLatin1String("    ")).size()) / 2;
            int &list = dots ? bullets : numbers;
            if (!list || (!dots && level == 0 && k.captured(2) == QLatin1String("1")))
                list = m->newList(dots ? PaperModel::bulletList() : PaperModel::numberList());
            p.item(list, qMin(level, 8));
            QString t = k.captured(3);
            if (dots && !k.captured(2).isEmpty())
                t.prepend(k.captured(2).contains(u'x', Qt::CaseInsensitive) ? QStringLiteral("☑ ") : QStringLiteral("☐ "));
            // Lines that go on without a mark of their own.
            while (i + 1 < lines.size() && !lines[i + 1].trimmed().isEmpty() && !bullet.match(lines[i + 1]).hasMatch() && !number.match(lines[i + 1]).hasMatch()
                   && !head.match(lines[i + 1]).hasMatch() && !fence.match(lines[i + 1]).hasMatch())
                t += u' ' + lines[++i].trimmed();
            inlines(p, t, {}, 0, losses);
        } else if (l.trimmed().startsWith(u'>')) {
            text = text.trimmed();
            flush();
            for (; i < lines.size() && lines[i].trimmed().startsWith(u'>'); ++i) {
                const QString in = lines[i].trimmed().mid(1).trimmed();
                if (in.isEmpty())
                    text = text.trimmed(), flush(QStringLiteral("Quote"));
                else
                    join(in);
            }
            --i;
            text = text.trimmed();
            flush(QStringLiteral("Quote"));
        } else {
            if (begins)
                bullets = numbers = 0;
            join(l);
        }
    }
    text = text.trimmed();
    flush();
    p.c.endEditBlock();
}

// ── reading ────────────────────────────────────────────────────

static QString decoded(const QByteArray &b)
{
    if (const auto enc = QStringConverter::encodingForData(b); enc && *enc != QStringConverter::Utf8)
        return QStringDecoder(*enc)(b);
    QStringDecoder d(QStringConverter::Utf8);
    const QString t = d(b);
    return d.hasError() ? QString::fromLatin1(b) : t;
}

void takePlain(PaperModel *m, const QString &text)
{
    PaperPen p(m);
    p.c.beginEditBlock();
    for (const QString &l : text.split(u'\n')) {
        p.para(QStringLiteral("Normal"));
        p.text(l);
    }
    p.c.endEditBlock();
}

QString readText(PaperModel *m, const QString &path, const QString &ending, QStringList *losses)
{
    if (ending == QLatin1String("odt") || ending == QLatin1String("ott"))
        return readOdt(m, path, losses);
    if (Iwa::is(path))
        return readPages(m, path, losses);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return f.errorString();
    if (f.size() > LARGEST)
        return QStringLiteral("The file is too large to open here");
    const QByteArray raw = f.readAll();
    if (ending == QLatin1String("rtf") || raw.startsWith("{\\rtf"))
        return readRtf(m, raw, losses);
    if (raw.startsWith("\xD0\xCF\x11\xE0"))
        return readDoc(m, raw, losses);
    if (raw.startsWith("PK\x03\x04") || raw.startsWith("%PDF"))
        return QStringLiteral("This is not text, whatever its name says");
    if (ending == QLatin1String("html") || ending == QLatin1String("htm") || ending == QLatin1String("xhtml")) {
        takeHtml(m, decoded(raw));
        *losses << QStringLiteral("most of how the page was laid out");
        return {};
    }
    QString t = decoded(raw);
    t.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n').remove(QChar(0)).remove(QChar(0xfeff));
    if (t.endsWith(u'\n'))
        t.chop(1);
    if (ending == QLatin1String("md") || ending == QLatin1String("markdown"))
        readMarkdown(m, t, losses);
    else
        takePlain(m, t);
    return {};
}

/** One that never goes and gets what a page asks for. */
class QuietDocument : public QTextDocument
{
protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

static void fromHtml(PaperPen &p, QTextFrame::iterator it, int depth, bool cell)
{
    QHash<const QTextList *, int> lists;
    bool first = cell;
    for (; !it.atEnd(); ++it) {
        if (QTextFrame *f = it.currentFrame()) {
            auto *t = qobject_cast<QTextTable *>(f);
            if (!t || depth > 5 || t->rows() * t->columns() > 60000) {
                if (depth < 40)
                    fromHtml(p, f->begin(), depth + 1, false);
                continue;
            }
            const int heads = t->format().headerRowCount();
            QTextTable *n = p.table(t->rows(), qMin(t->columns(), 60), {});
            if (!heads) {
                QTextTableFormat tf = n->format();
                tf.setHeaderRowCount(0);
                n->setFormat(tf);
                dressTable(n, QStringLiteral("grid"));
            }
            for (int r = 0; r < t->rows(); ++r)
                for (int c = 0; c < n->columns(); ++c) {
                    const QTextTableCell from = t->cellAt(r, c);
                    if (from.row() != r || from.column() != c)
                        continue;
                    if (from.rowSpan() > 1 || from.columnSpan() > 1)
                        n->mergeCells(r, c, from.rowSpan(), qMin(from.columnSpan(), n->columns() - c));
                    p.cell(n, r, c);
                    if (!heads)
                        p.letters.setFontWeight(QFont::Normal);
                    fromHtml(p, from.begin(), depth + 1, true);
                }
            p.after(n);
            continue;
        }
        const QTextBlock b = it.currentBlock();
        if (!b.isValid())
            continue;
        const QTextBlockFormat bf = b.blockFormat();
        const bool pre = bf.boolProperty(QTextFormat::BlockNonBreakableLines);
        if (b.text().trimmed().isEmpty() && b.length() < 3 && !first && !b.textList() && !pre)
            continue;
        const QTextBlockFormat was = p.c.blockFormat();
        if (const QTextList *l = b.textList()) {
            const int style = l->format().style();
            const bool dots = style == QTextListFormat::ListDisc || style == QTextListFormat::ListCircle || style == QTextListFormat::ListSquare;
            if (!lists.contains(l))
                lists[l] = p.m->newList(dots ? PaperModel::bulletList() : PaperModel::numberList());
            if (first)
                p.fresh = true;
            p.item(lists[l], qBound(0, l->format().indent() - 1, 8));
        } else if (first) {
            p.fresh = false;                    // the paragraph a cell has already, dressed as cells are
        } else {
            const int h = bf.headingLevel();
            const QTextCharFormat had = p.letters;
            p.para(h > 0 ? QStringLiteral("Heading%1").arg(qMin(h, 3)) : pre ? QStringLiteral("Code") : bf.leftMargin() > 20 && bf.rightMargin() > 20 ? QStringLiteral("Quote") : QStringLiteral("Normal"));
            if (cell)
                p.c.setBlockFormat(was), p.letters = had;
        }
        if (bf.alignment() & (Qt::AlignHCenter | Qt::AlignRight)) {
            QTextBlockFormat n = p.c.blockFormat();
            n.setAlignment(bf.alignment() & Qt::AlignHCenter ? Qt::AlignHCenter : Qt::AlignRight);
            p.c.setBlockFormat(n);
        }
        first = false;
        const bool heading = bf.headingLevel() > 0;
        const QString all = b.text();
        eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
            if (f.isImageFormat()) {
                static const QRegularExpression data(QStringLiteral("^data:image/(png|jpeg|jpg|gif|webp|bmp);base64,"));
                const QString src = f.toImageFormat().name();
                const auto k = data.match(src.left(60));
                if (!k.hasMatch())
                    return;
                const QString name = p.m->addMedia(QByteArray::fromBase64(QStringView(src).mid(k.capturedLength()).toLatin1()));
                const Media *pic = p.m->media(name);
                if (pic->size.isEmpty())
                    return;
                QTextImageFormat i;
                i.merge(p.letters);
                i.setObjectType(QTextFormat::ImageObject);
                i.setName(name);
                qreal w = f.toImageFormat().width() > 0 ? f.toImageFormat().width() * 0.75 : pic->size.width() * 0.75;
                w = qBound(4.0, w, 450.0);
                i.setWidth(w);
                i.setHeight(w * pic->size.height() / pic->size.width());
                p.c.insertImage(i);
                return;
            }
            QString t = all.mid(at - b.position(), n);
            t.remove(QChar::ObjectReplacementCharacter);
            p.text(t, [&](QTextCharFormat &o) {
                if (f.fontWeight() >= QFont::DemiBold && !heading)
                    o.setFontWeight(QFont::Bold);
                if (f.fontItalic())
                    o.setFontItalic(true);
                if (f.fontStrikeOut())
                    o.setFontStrikeOut(true);
                if (f.verticalAlignment() == QTextCharFormat::AlignSuperScript || f.verticalAlignment() == QTextCharFormat::AlignSubScript)
                    o.setVerticalAlignment(f.verticalAlignment());
                if (f.fontFixedPitch() && !pre)
                    mono(o, p.m);
                if (f.isAnchor() && !f.anchorHref().isEmpty())
                    linked(o, f.anchorHref());
                else if (f.fontUnderline())
                    o.setFontUnderline(true);
                // Black and white are what everything is; other colours mean something.
                if (f.hasProperty(QTextFormat::ForegroundBrush) && !f.isAnchor() && f.foreground().color().hsvSaturation() > 60)
                    o.setForeground(f.foreground().color());
                if (f.hasProperty(QTextFormat::BackgroundBrush) && f.background().color().alpha() == 255 && f.background().color().hsvSaturation() > 25)
                    o.setBackground(f.background().color());
            });
        });
    }
}

void takeHtml(PaperModel *m, const QString &html)
{
    QuietDocument d;
    d.setUndoRedoEnabled(false);
    d.setHtml(html);
    PaperPen p(m);
    p.c.beginEditBlock();
    fromHtml(p, d.rootFrame()->begin(), 0, false);
    p.c.endEditBlock();
}

// ── writing ────────────────────────────────────────────────────

static void eachPart(QTextFrame::iterator it, const std::function<void(const QTextBlock &)> &block, const std::function<void(QTextTable *)> &table)
{
    for (; !it.atEnd(); ++it) {
        if (auto *t = qobject_cast<QTextTable *>(it.currentFrame()))
            table(t);
        else if (it.currentBlock().isValid() && !(it.currentBlock().blockFormat().boolProperty(Prop::Hidden) && it.currentBlock().length() == 1))
            block(it.currentBlock());
    }
}

static bool dots(PaperModel *m, const QTextBlock &b)
{
    const auto it = m->s.lists.constFind(b.blockFormat().intProperty(Prop::List));
    return it != m->s.lists.constEnd() && it->levels[qBound(0, b.blockFormat().intProperty(Prop::Level), 8)].kind == QLatin1String("bullet");
}
static bool listed(PaperModel *m, const QTextBlock &b) { return m->s.lists.contains(b.blockFormat().intProperty(Prop::List)) && m->outlineOf(b) < 0; }

QString toPlain(PaperModel *m)
{
    QString out;
    const std::function<void(QTextFrame::iterator, const QString &)> walk = [&](QTextFrame::iterator it, const QString &end) {
        eachPart(it, [&](const QTextBlock &b) {
            const QString label = PaperModel::layoutOf(b.document())->box(b)->label;
            if (!label.isEmpty())
                out += QString(qBound(0, b.blockFormat().intProperty(Prop::Level), 8) * 2, u' ') + (dots(m, b) ? QStringLiteral("-") : label) + u' ';
            QString t = b.text();
            t.replace(QChar::LineSeparator, u'\n').remove(QChar::ObjectReplacementCharacter);
            out += t + end;
        }, [&](QTextTable *t) {
            for (int r = 0; r < t->rows(); ++r) {
                for (int c = 0; c < t->columns(); ++c) {
                    const QTextTableCell cell = t->cellAt(r, c);
                    if (cell.row() == r && cell.column() == c) {
                        walk(cell.begin(), QStringLiteral(" "));
                        if (out.endsWith(u' '))
                            out.chop(1);
                    }
                    out += c + 1 < t->columns() ? QStringLiteral("\t") : QStringLiteral("\n");
                }
            }
        });
    };
    walk(m->doc()->rootFrame()->begin(), QStringLiteral("\n"));
    return out;
}

static QString safe(const QString &t)
{
    static const QRegularExpression marks(QStringLiteral("([\\\\`*_\\[\\]<])"));
    return QString(t).replace(marks, QStringLiteral("\\\\\\1"));
}

QString toMarkdown(PaperModel *m)
{
    QString out;
    QStringList notes;
    const auto runs = [&](const QTextBlock &b, bool plain) {
        QString o;
        const QString all = b.text();
        const QTextCharFormat base = m->lettersOf(PaperModel::styleOf(b));
        eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
            if (f.objectType() == Prop::NoteObject) {
                if (QTextDocument *d = m->sub(f.intProperty(Prop::Note))) {
                    notes << safe(d->toPlainText().simplified());
                    o += QStringLiteral("[^%1]").arg(notes.size());
                }
                return;
            }
            if (f.isImageFormat()) {
                o += QStringLiteral("![%1]()").arg(safe(f.stringProperty(QTextFormat::ImageAltText)));
                return;
            }
            if (f.hasProperty(Prop::Removed))
                return;
            QString t = all.mid(at - b.position(), n);
            t.remove(QChar::ObjectReplacementCharacter);
            if (t.isEmpty())
                return;
            const bool code = f.fontFamilies().toStringList().value(0).contains(QLatin1String("Mono")) && !base.fontFamilies().toStringList().value(0).contains(QLatin1String("Mono"));
            // The marks stand at the letters, not at the spaces round them.
            int l = 0, r = int(t.size());
            while (l < r && t[l].isSpace())
                ++l;
            while (r > l && t[r - 1].isSpace())
                --r;
            QString in = t.mid(l, r - l), mark;
            if (!in.isEmpty()) {
                in = code ? u'`' + in + u'`' : plain ? in : safe(in);
                if (f.fontWeight() >= QFont::DemiBold && base.fontWeight() < QFont::DemiBold && b.document()->findBlock(at).blockFormat().headingLevel() == 0)
                    mark += QStringLiteral("**");
                if (f.fontItalic() && !base.fontItalic())
                    mark += u'*';
                QString back = mark;
                std::reverse(back.begin(), back.end());
                in = mark + in + back;
                if (f.fontStrikeOut())
                    in = QStringLiteral("~~") + in + QStringLiteral("~~");
                if (f.isAnchor() && !f.anchorHref().startsWith(u'#'))
                    in = u'[' + in + QStringLiteral("](") + f.anchorHref().replace(u' ', QLatin1String("%20")).replace(u')', QLatin1String("%29")) + u')';
            }
            o += t.left(l) + in + t.mid(r);
        });
        return o;
    };
    QString last;
    eachPart(m->doc()->rootFrame()->begin(), [&](const QTextBlock &b) {
        const QString style = PaperModel::styleOf(b);
        const int head = m->outlineOf(b);
        const bool list = listed(m, b), code = style == QLatin1String("Code");
        const QString kind = code ? QStringLiteral("code") : list ? QStringLiteral("list") : QStringLiteral("p");
        if (last == QLatin1String("code") && kind != last)
            out += QStringLiteral("```\n");
        if (kind != last || kind == QLatin1String("p"))
            out += out.isEmpty() ? QString() : QStringLiteral("\n");
        if (code) {
            out += (last == kind ? QString() : QStringLiteral("```\n")) + b.text().replace(QChar::LineSeparator, u'\n') + u'\n';
        } else {
            QString t = runs(b, false).replace(QChar::LineSeparator, QLatin1String("  \n")).replace(u'\t', u' ');
            if (b.blockFormat().boolProperty(Prop::Toc))
                t = QString();
            if (list)
                out += QString(b.blockFormat().intProperty(Prop::Level) * 4, u' ') + (dots(m, b) ? QStringLiteral("- ") : QStringLiteral("1. "));
            else if (head >= 0 || style == QLatin1String("Title"))
                out += QString(style == QLatin1String("Title") ? 1 : qMin(head + 1, 6), u'#') + u' ';
            else if (style == QLatin1String("Quote"))
                out += QStringLiteral("> ");
            else if (t.trimmed().isEmpty() && !b.blockFormat().stringProperty(Prop::BoxBottom).isEmpty())
                t = QStringLiteral("---");
            out += t.trimmed().isEmpty() ? QString() : t + u'\n';
        }
        last = kind;
    }, [&](QTextTable *t) {
        if (last == QLatin1String("code"))
            out += QStringLiteral("```\n");
        out += u'\n';
        for (int r = 0; r < t->rows(); ++r) {
            out += u'|';
            for (int c = 0; c < t->columns(); ++c) {
                const QTextTableCell cell = t->cellAt(r, c);
                QStringList in;
                if (cell.row() == r && cell.column() == c)
                    eachPart(cell.begin(), [&](const QTextBlock &b) { in << runs(b, false); }, [](QTextTable *) {});
                out += u' ' + in.join(QStringLiteral("<br>")).replace(u'|', QLatin1String("\\|")).replace(QChar::LineSeparator, QLatin1String("<br>")) + QStringLiteral(" |");
            }
            out += u'\n';
            if (r == 0)
                out += u'|' + QString(QStringLiteral(" --- |")).repeated(t->columns()) + u'\n';
        }
        last = QStringLiteral("table");
    });
    if (last == QLatin1String("code"))
        out += QStringLiteral("```\n");
    for (int i = 0; i < notes.size(); ++i)
        out += QStringLiteral("\n[^%1]: %2\n").arg(i + 1).arg(notes[i]);
    return out;
}

QString toHtml(PaperModel *m, bool whole)
{
    QString out, notes;
    int noted = 0;
    const auto runs = [&](const QTextBlock &b) {
        QString o;
        const QString all = b.text();
        const QTextCharFormat base = m->lettersOf(PaperModel::styleOf(b));
        eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
            if (f.objectType() == Prop::NoteObject) {
                if (QTextDocument *d = m->sub(f.intProperty(Prop::Note))) {
                    ++noted;
                    o += QStringLiteral("<sup><a href=\"#n%1\">%1</a></sup>").arg(noted);
                    notes += QStringLiteral("<li id=\"n%1\">%2</li>").arg(noted).arg(d->toPlainText().toHtmlEscaped());
                }
                return;
            }
            if (f.isImageFormat()) {
                const QTextImageFormat i = f.toImageFormat();
                if (const Media *p = m->media(i.name()); p && !p->size.isEmpty()) {
                    const QString end = QFileInfo(i.name()).suffix().toLower();
                    o += QStringLiteral("<img src=\"data:image/%1;base64,%2\" width=\"%3\" height=\"%4\" alt=\"%5\">").arg(end == QLatin1String("jpg") ? QStringLiteral("jpeg") : end, QString::fromLatin1(p->bytes.toBase64()))
                             .arg(qRound(i.width() / 0.75)).arg(qRound(i.height() / 0.75)).arg(f.stringProperty(QTextFormat::ImageAltText).toHtmlEscaped());
                }
                return;
            }
            if (f.hasProperty(Prop::Removed))
                return;
            QString t = all.mid(at - b.position(), n);
            t.remove(QChar::ObjectReplacementCharacter);
            t = t.toHtmlEscaped().replace(QChar::LineSeparator, QLatin1String("<br>"));
            QString css;
            if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground() != base.foreground())
                css += QStringLiteral("color:%1;").arg(f.foreground().color().name());
            if (f.hasProperty(QTextFormat::BackgroundBrush))
                css += QStringLiteral("background-color:%1;").arg(f.background().color().name());
            if (f.fontPointSize() != base.fontPointSize())
                css += QStringLiteral("font-size:%1pt;").arg(f.fontPointSize());
            if (f.fontFamilies() != base.fontFamilies())
                css += QStringLiteral("font-family:'%1';").arg(f.fontFamilies().toStringList().value(0).remove(u'\'').toHtmlEscaped());
            if (!css.isEmpty())
                t = QStringLiteral("<span style=\"%1\">%2</span>").arg(css, t);
            const auto in = [&](const char *tag) { t = QStringLiteral("<%1>%2</%1>").arg(QLatin1String(tag), t); };
            if (f.verticalAlignment() == QTextCharFormat::AlignSuperScript)
                in("sup");
            if (f.verticalAlignment() == QTextCharFormat::AlignSubScript)
                in("sub");
            if (f.fontStrikeOut())
                in("s");
            if (f.fontUnderline() && !f.isAnchor())
                in("u");
            if (f.fontItalic() && !base.fontItalic())
                in("em");
            if (f.fontWeight() >= QFont::DemiBold && base.fontWeight() < QFont::DemiBold)
                in("strong");
            if (f.isAnchor())
                t = QStringLiteral("<a href=\"%1\">%2</a>").arg(f.anchorHref().toHtmlEscaped(), t);
            o += t;
        });
        return o;
    };
    const std::function<void(QTextFrame::iterator)> walk = [&](QTextFrame::iterator start) {
        QStringList open;                       // of lists in lists
        QString box;
        const auto shut = [&](int to) {
            while (open.size() > to)
                out += QStringLiteral("</li></%1>").arg(open.takeLast());
        };
        const auto wrap = [&](const QString &now) {
            if (box == now)
                return;
            if (!box.isEmpty())
                out += QStringLiteral("</%1>\n").arg(box);
            if (!now.isEmpty())
                out += QStringLiteral("<%1>").arg(now);
            box = now;
        };
        eachPart(start, [&](const QTextBlock &b) {
            const QTextBlockFormat f = b.blockFormat();
            const QString style = PaperModel::styleOf(b);
            const int head = m->outlineOf(b);
            if (listed(m, b)) {
                wrap({});
                const QString tag = dots(m, b) ? QStringLiteral("ul") : QStringLiteral("ol");
                const int level = qBound(0, f.intProperty(Prop::Level), 8) + 1;
                if (open.size() > level || (open.size() == level && open.last() != tag))
                    shut(open.size() > level ? level : level - 1);
                if (open.size() == level)
                    out += QStringLiteral("</li>");
                while (open.size() < level) {
                    out += QStringLiteral("<%1>").arg(tag) + (open.size() + 1 < level ? QStringLiteral("<li>") : QString());
                    open << tag;
                }
                out += QStringLiteral("<li>") + runs(b);
                return;
            }
            shut(0);
            wrap(style == QLatin1String("Code") ? QStringLiteral("pre") : style == QLatin1String("Quote") ? QStringLiteral("blockquote") : QString());
            if (box == QLatin1String("pre")) {
                out += runs(b) + u'\n';
                return;
            }
            const QString tag = head >= 0 ? QStringLiteral("h%1").arg(qMin(head + 1, 6)) : style == QLatin1String("Title") ? QStringLiteral("h1") : QStringLiteral("p");
            const Qt::Alignment a = f.alignment();
            const QString css = a & Qt::AlignHCenter ? QStringLiteral(" style=\"text-align:center\"") : a & Qt::AlignRight ? QStringLiteral(" style=\"text-align:right\"")
                              : a & Qt::AlignJustify ? QStringLiteral(" style=\"text-align:justify\"") : QString();
            QString ids;
            const QStringList marks = f.property(Prop::Marks).toStringList();
            if (!marks.isEmpty())
                ids = QStringLiteral(" id=\"%1\"").arg(marks.first().toHtmlEscaped());
            const QString t = runs(b);
            if (t.isEmpty() && !f.stringProperty(Prop::BoxBottom).isEmpty())
                out += QStringLiteral("<hr>\n");
            else
                out += QStringLiteral("<%1%2%3>%4</%1>\n").arg(tag, ids, css, t);
        }, [&](QTextTable *t) {
            shut(0);
            wrap({});
            out += QStringLiteral("<table>\n");
            for (int r = 0; r < t->rows(); ++r) {
                out += QStringLiteral("<tr>");
                for (int c = 0; c < t->columns(); ++c) {
                    const QTextTableCell cell = t->cellAt(r, c);
                    if (cell.row() != r || cell.column() != c)
                        continue;
                    const QString tag = r < t->format().headerRowCount() ? QStringLiteral("th") : QStringLiteral("td");
                    out += u'<' + tag;
                    if (cell.columnSpan() > 1)
                        out += QStringLiteral(" colspan=\"%1\"").arg(cell.columnSpan());
                    if (cell.rowSpan() > 1)
                        out += QStringLiteral(" rowspan=\"%1\"").arg(cell.rowSpan());
                    if (cell.format().background().style() != Qt::NoBrush)
                        out += QStringLiteral(" style=\"background-color:%1\"").arg(cell.format().background().color().name());
                    out += u'>';
                    walk(cell.begin());
                    out += QStringLiteral("</") + tag + u'>';
                }
                out += QStringLiteral("</tr>\n");
            }
            out += QStringLiteral("</table>\n");
        });
        shut(0);
        wrap({});
    };
    walk(m->doc()->rootFrame()->begin());
    if (!notes.isEmpty())
        out += QStringLiteral("<hr>\n<ol>") + notes + QStringLiteral("</ol>\n");
    if (!whole)
        return QStringLiteral("<meta charset=\"utf-8\">") + out;
    return QStringLiteral("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width\">\n<title>%1</title>\n<style>\n"
        "body { font: 16px/1.55 Inter, system-ui, sans-serif; max-width: 44em; margin: 3em auto; padding: 0 1.2em; color: #111; }\n"
        "h1, h2, h3 { line-height: 1.25; margin: 1.6em 0 .5em; }\np { margin: 0 0 .8em; }\nimg { max-width: 100%; height: auto; }\n"
        "pre { background: #f5f5f5; padding: 1em; border-radius: 8px; overflow: auto; font: 14px/1.5 'JetBrains Mono', monospace; }\n"
        "blockquote { margin: 1em 0; padding-left: 1em; border-left: 2px solid #111; }\n"
        "table { border-collapse: collapse; width: 100%; margin: 1em 0; }\ntd, th { border: 1px solid #ddd; padding: .4em .6em; text-align: left; }\ntd p, th p { margin: 0; }\n"
        "</style>\n</head>\n<body>\n%2</body>\n</html>\n").arg(m->s.title.toHtmlEscaped(), out);
}
