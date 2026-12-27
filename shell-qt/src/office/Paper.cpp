#include "Paper.h"

#include "PaperLayout.h"

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextTable>
#include <QUrl>

static constexpr char OWN_MIME[] = "application/x-symbiote-writer";
static constexpr qreal MM = 72 / 25.4;          // points

Paper::Paper(QObject *parent) : OfficeFile(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(220);
    connect(&m_soon, &QTimer::timeout, this, &Paper::count);
    fill(QStringLiteral("blank"));
}

Paper::~Paper()
{
    m_cursor = m_back = QTextCursor();
    delete m_model;
}

/** Take a finished document in the place of the one there is. */
void Paper::adopt(PaperModel *m)
{
    m_cursor = m_back = QTextCursor();
    PaperModel *old = m_model;
    m_model = m;
    m_area = 0;
    m->layout()->setSheets(m_sheets);
    m->doc()->setUndoRedoEnabled(true);
    for (int id : m->subs())
        m->sub(id)->setUndoRedoEnabled(true);
    m_cursor = QTextCursor(m->doc());
    connect(m->doc(), &QTextDocument::contentsChanged, this, [this] { touch(); m_soon.start(); });
    connect(m, &PaperModel::subChanged, this, [this] {
        touch();
        m_model->layout()->again(false);
        m_soon.start();
    });
    connect(m, &PaperModel::stateChanged, this, [this] {
        m_model->layout()->again(false);
        touch();
        lookHere();
        m_soon.start();
        emit stylesChanged();
        emit repaint();
    });
    connect(m->layout(), &PaperLayout::placed, this, &Paper::repaint);
    delete old;
    m_found.clear();
    m_hit = -1;
    emit adopted();
    emit stylesChanged();
    count();
    lookHere();
    emit caretMoved(true);
}

QTextDocument *Paper::areaDoc() const { return m_area ? m_model->sub(m_area) : m_model->doc(); }

// ── files ──────────────────────────────────────────────────────

QString Paper::read(const QString &path, QStringList *losses)
{
    auto *m = new PaperModel;
    const QString end = QFileInfo(path).suffix().toLower();
    m->doc()->setUndoRedoEnabled(false);
    const QString why = end == QLatin1String("docx") || end == QLatin1String("docm") || end == QLatin1String("dotx")
        ? readDocx(m, path, losses) : readText(m, path, end, losses);
    if (!why.isEmpty()) {
        delete m;
        return why;
    }
    adopt(m);
    return {};
}

QByteArray Paper::bytes(const QString &path, QString *why)
{
    const QString end = QFileInfo(path).suffix().toLower();
    if (end == QLatin1String("docx"))
        return writeDocx(m_model, why);
    if (end == QLatin1String("pdf"))
        return writePdf(m_model);
    if (end == QLatin1String("md") || end == QLatin1String("markdown"))
        return toMarkdown(m_model).toUtf8();
    if (end == QLatin1String("html") || end == QLatin1String("htm"))
        return toHtml(m_model, true).toUtf8();
    if (end == QLatin1String("txt") || end.isEmpty())
        return toPlain(m_model).toUtf8();
    *why = QStringLiteral("It cannot be saved as .%1. Use .docx, .pdf, .md, .html or .txt").arg(end);
    return {};
}

void Paper::fill(const QString &which)
{
    auto *m = new PaperModel;
    m->doc()->setUndoRedoEnabled(false);
    fillTemplate(m, which);
    adopt(m);
    // The page numbers are only known now, and are not a step to go back.
    m->doc()->setUndoRedoEnabled(false);
    insertToc(true);
    m->doc()->setUndoRedoEnabled(true);
    m_cursor.setPosition(0);
    settle(false);
    begin();
}

bool Paper::blank() const
{
    return path().isEmpty() && !modified() && m_model->doc()->characterCount() <= 1;
}

bool Paper::canPrint() const { return !QStandardPaths::findExecutable(QStringLiteral("lp")).isEmpty(); }

QString Paper::print()
{
    const QString lp = QStandardPaths::findExecutable(QStringLiteral("lp"));
    if (lp.isEmpty())
        return QStringLiteral("There is no printer set up here. Export it as PDF instead");
    // Handed over through a file only we can read, and gone when lp has it.
    QTemporaryFile f;
    if (!f.open() || f.write(writePdf(m_model)) <= 0 || !f.flush())
        return QStringLiteral("There is no room to prepare it");
    QProcess p;
    p.start(lp, {QStringLiteral("-t"), name(), QStringLiteral("--"), f.fileName()});
    if (!p.waitForFinished(20000) || p.exitCode())
        return QStringLiteral("The printer did not take it: ") + QString::fromLocal8Bit(p.readAllStandardError()).trimmed().left(200);
    return {};
}

// ── the caret ──────────────────────────────────────────────────

void Paper::setCursor(const QTextCursor &c)
{
    m_cursor = c;
    lookHere();
    emit caretMoved(true);
}

void Paper::go(int pos)
{
    enter(0, 0);
    m_cursor.setPosition(qBound(0, pos, m_model->doc()->characterCount() - 1));
    settle(false);
}

void Paper::goMark(const QString &name)
{
    for (QTextBlock b = m_model->doc()->begin(); b.isValid(); b = b.next())
        if (b.blockFormat().property(Prop::Marks).toStringList().contains(name))
            return go(b.position());
}

QString Paper::selectedText() const
{
    return m_cursor.hasComplexSelection() ? QString() : m_cursor.selectedText().replace(QChar::ParagraphSeparator, u'\n');
}

void Paper::enter(int area, int page)
{
    m_areaPage = page;
    if (area == m_area)
        return;
    if (!m_area)
        m_back = m_cursor;
    if (area && !m_model->sub(area))
        return;
    m_area = area;
    if (area) {
        m_cursor = QTextCursor(m_model->sub(area));
        m_cursor.movePosition(QTextCursor::End);
    } else {
        m_cursor = m_back;
    }
    lookHere();
    emit repaint();
    emit caretMoved(true);
}

void Paper::settle(bool changed)
{
    if (changed)
        m_soon.start();
    lookHere();
    emit caretMoved(true);
}

QTextTable *Paper::table() const { return m_cursor.currentTable(); }

int Paper::sectionHere() const
{
    if (m_area && m_sheets)
        return m_model->layout()->page(m_areaPage).section;
    int s = 0;
    for (QTextBlock b = m_area ? m_model->doc()->end() : m_cursor.block(); b.isValid() && !s; b = b.previous())
        s = b.blockFormat().intProperty(Prop::SectionStart);
    return qBound(0, s, int(m_model->s.sections.size()) - 1);
}

int Paper::remarkHere() const
{
    return m_area ? -1 : PaperModel::lettersAt(m_cursor).hasProperty(Prop::Comment) ? PaperModel::lettersAt(m_cursor).intProperty(Prop::Comment) : -1;
}

void Paper::lookHere()
{
    QTextCursor c = m_cursor;
    if (c.hasSelection()) {
        c.setPosition(m_cursor.selectionStart());
        c.movePosition(QTextCursor::NextCharacter);
    }
    const QTextCharFormat f = PaperModel::lettersAt(c);
    const QTextBlock b = c.block();
    const QTextBlockFormat p = b.blockFormat();
    const QString style = PaperModel::styleOf(b);
    const ParaStyle *ps = m_model->style(style);
    QVariantMap h;
    h[QStringLiteral("bold")] = f.fontWeight() >= QFont::DemiBold;
    h[QStringLiteral("italic")] = f.fontItalic();
    h[QStringLiteral("underline")] = f.fontUnderline() && !f.isAnchor();
    h[QStringLiteral("strike")] = f.fontStrikeOut();
    h[QStringLiteral("sup")] = f.verticalAlignment() == QTextCharFormat::AlignSuperScript;
    h[QStringLiteral("sub")] = f.verticalAlignment() == QTextCharFormat::AlignSubScript;
    h[QStringLiteral("font")] = f.fontFamilies().toStringList().value(0);
    h[QStringLiteral("size")] = f.fontPointSize();
    h[QStringLiteral("color")] = f.hasProperty(QTextFormat::ForegroundBrush) ? f.foreground().color().name() : QString();
    h[QStringLiteral("highlight")] = f.hasProperty(QTextFormat::BackgroundBrush) ? f.background().color().name() : QString();
    const Qt::Alignment a = p.alignment();
    h[QStringLiteral("align")] = a & Qt::AlignHCenter ? QStringLiteral("center") : a & Qt::AlignRight ? QStringLiteral("right")
                               : a & Qt::AlignJustify ? QStringLiteral("justify") : QStringLiteral("left");
    h[QStringLiteral("style")] = style;
    h[QStringLiteral("styleName")] = ps ? ps->name : style;
    const auto list = m_model->s.lists.constFind(p.intProperty(Prop::List));
    h[QStringLiteral("list")] = p.intProperty(Prop::List) <= 0 || list == m_model->s.lists.constEnd() ? QString()
                              : list->bullets() ? QStringLiteral("bullets") : QStringLiteral("numbers");
    h[QStringLiteral("level")] = p.intProperty(Prop::Level);
    h[QStringLiteral("line")] = p.lineHeightType() == QTextBlockFormat::ProportionalHeight ? p.lineHeight() / 100 : 0;
    h[QStringLiteral("before")] = p.topMargin();
    h[QStringLiteral("after")] = p.bottomMargin();
    h[QStringLiteral("left")] = p.leftMargin();
    h[QStringLiteral("right")] = p.rightMargin();
    h[QStringLiteral("first")] = p.textIndent();
    h[QStringLiteral("keepNext")] = p.boolProperty(Prop::KeepNext);
    h[QStringLiteral("breakBefore")] = bool(p.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore);
    h[QStringLiteral("link")] = f.isAnchor() ? f.anchorHref() : QString();
    h[QStringLiteral("toc")] = p.boolProperty(Prop::Toc);
    h[QStringLiteral("selection")] = m_cursor.hasSelection();
    h[QStringLiteral("canUndo")] = m_model->doc()->isUndoAvailable();
    h[QStringLiteral("canRedo")] = m_model->doc()->isRedoAvailable();
    h[QStringLiteral("where")] = m_area == 0 ? QStringLiteral("text") : QStringLiteral("beside");
    if (const QTextTable *t = table()) {
        const QTextTableCell cell = t->cellAt(m_cursor);
        h[QStringLiteral("table")] = true;
        h[QStringLiteral("rows")] = t->rows();
        h[QStringLiteral("cols")] = t->columns();
        h[QStringLiteral("headers")] = t->format().headerRowCount();
        h[QStringLiteral("spans")] = cell.isValid() && (cell.rowSpan() > 1 || cell.columnSpan() > 1);
        const QBrush bg = cell.isValid() ? cell.format().background() : QBrush();
        h[QStringLiteral("cellColor")] = bg.style() == Qt::NoBrush ? QString() : bg.color().name();
        h[QStringLiteral("cells")] = m_cursor.hasComplexSelection();
    }
    if (m_cursor.selectionEnd() - m_cursor.selectionStart() == 1 && f.isImageFormat()) {
        const QTextImageFormat i = f.toImageFormat();
        h[QStringLiteral("picture")] = true;
        h[QStringLiteral("width")] = i.width();
        h[QStringLiteral("height")] = i.height();
        h[QStringLiteral("alt")] = f.stringProperty(QTextFormat::ImageAltText);
    }
    if (h != m_here) {
        m_here = h;
        emit hereChanged();
    }
}

// ── writing ────────────────────────────────────────────────────

/** What belongs to a place and not to what is written after it. */
static QTextCharFormat plainOf(QTextCharFormat f)
{
    for (int p : {int(Prop::Comment), int(Prop::Added), int(Prop::Removed), int(Prop::Field), int(Prop::FieldId), int(Prop::Note),
                  int(QTextFormat::IsAnchor), int(QTextFormat::AnchorHref), int(QTextFormat::ObjectType)})
        f.clearProperty(p);
    return f;
}

void Paper::type(const QString &text)
{
    if (text.isEmpty())
        return;
    QTextCharFormat f = PaperModel::lettersAt(m_cursor);
    if (f.isImageFormat() || f.objectType() != QTextFormat::NoObject)
        f = plainOf(f.isImageFormat() || f.fontPointSize() <= 0 ? PaperModel::markOf(m_cursor.block()) : f);
    if (f.isAnchor() || f.hasProperty(Prop::Comment) || f.hasProperty(Prop::Added) || f.hasProperty(Prop::Removed)) {
        // At the end of a link one goes on writing beside it.
        QTextCursor n = m_cursor;
        n.setPosition(m_cursor.selectionEnd());
        const bool end = n.atBlockEnd() || (n.movePosition(QTextCursor::NextCharacter), n.charFormat() != f);
        if (end) {
            const bool link = f.isAnchor();
            f = plainOf(f);
            if (link)
                f.clearForeground(), f.setFontUnderline(false);
        }
    }
    QString t = text;
    const QString style = PaperModel::styleOf(m_cursor.block());
    const bool code = style == QLatin1String("Code") || f.fontFamilies().toStringList().value(0).contains(QLatin1String("Mono"));
    const int in = m_cursor.selectionStart() - m_cursor.document()->findBlock(m_cursor.selectionStart()).position();
    const QString line = m_cursor.document()->findBlock(m_cursor.selectionStart()).text().left(in);
    const QChar before = line.isEmpty() ? QChar(u' ') : line.back();
    if (m_smart && !code && t.size() == 1) {
        const bool open = before.isSpace() || QStringLiteral("([{\u2014\u2013\u201c\u2018/").contains(before);
        if (t == QLatin1String("\""))
            t = open ? QStringLiteral("\u201c") : QStringLiteral("\u201d");
        else if (t == QLatin1String("'"))
            t = open ? QStringLiteral("\u2018") : QStringLiteral("\u2019");
    }
    // A word is one step back, not the whole paragraph.
    const bool begins = m_cursor.hasSelection() || (before.isSpace() && !t.at(0).isSpace());
    if (begins)
        m_cursor.beginEditBlock();
    if (m_cursor.block().blockFormat().boolProperty(Prop::Hidden)) {
        QTextBlockFormat b = m_cursor.blockFormat();
        b.clearProperty(Prop::Hidden);
        m_cursor.setBlockFormat(b);
    }
    if (m_cursor.hasSelection())
        m_cursor.removeSelectedText();
    m_cursor.insertText(t, f);
    if (begins)
        m_cursor.endEditBlock();
    if (m_smart && !code) {
        if (t == QLatin1String(" "))
            marks();
        const QString now = m_cursor.block().text().left(m_cursor.positionInBlock());
        const auto swap = [&](int n, const QString &by) {
            QTextCursor c = m_cursor;
            c.beginEditBlock();
            c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor, n);
            c.insertText(by, f);
            c.endEditBlock();
        };
        if (now.endsWith(QLatin1String("...")) && !now.endsWith(QLatin1String("....")))
            swap(3, QStringLiteral("\u2026"));
        else if (t.size() == 1 && t[0].isSpace() && now.endsWith(QStringLiteral(" -- ")))
            swap(3, QStringLiteral("\u2013 "));
    }
    settle(true);
}

/** What was typed at the start of a line, taken for what it stands for. One
    step back brings the characters back. */
void Paper::marks()
{
    const QTextBlock b = m_cursor.block();
    const QString t = b.text().left(m_cursor.positionInBlock());
    if (t.size() > 4 || PaperModel::styleOf(b) != QLatin1String("Normal") || b.blockFormat().intProperty(Prop::List) > 0)
        return;
    QString style, list;
    static const QHash<QString, QString> to{{"# ", "Heading1"}, {"## ", "Heading2"}, {"### ", "Heading3"}, {"> ", "Quote"}, {"``` ", "Code"}};
    if (to.contains(t))
        style = to.value(t);
    else if (t == QLatin1String("- ") || t == QLatin1String("* "))
        list = QStringLiteral("bullets");
    else if (t == QLatin1String("1. ") || t == QLatin1String("1) "))
        list = QStringLiteral("numbers");
    else
        return;
    m_cursor.beginEditBlock();
    m_cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
    m_cursor.removeSelectedText();
    if (!style.isEmpty())
        applyStyle(style);
    else
        setList(list);
    m_cursor.endEditBlock();
}

static QTextBlockFormat follows(QTextBlockFormat f)
{
    f.clearProperty(Prop::SectionStart);
    f.clearProperty(Prop::Marks);
    f.clearProperty(Prop::Hidden);
    f.clearProperty(QTextFormat::PageBreakPolicy);
    return f;
}

void Paper::newLine(bool soft)
{
    if (soft)
        return type(QString(QChar::LineSeparator));
    const QTextBlock b = m_cursor.block();
    const QTextBlockFormat f = b.blockFormat();
    const QString style = PaperModel::styleOf(b);
    const bool empty = b.length() == 1 && !m_cursor.hasSelection();
    if (empty && f.intProperty(Prop::List) > 0) {
        if (f.intProperty(Prop::Level) > 0)
            shiftLevel(-1);
        else
            setList({});
        return settle(true);
    }
    if (empty && (style == QLatin1String("Quote") || (style == QLatin1String("Code") && PaperModel::styleOf(b.previous()) == style))) {
        applyStyle(QStringLiteral("Normal"));
        return settle(true);
    }
    if (m_smart && !m_cursor.hasSelection() && b.text() == QLatin1String("---")) {
        m_cursor.beginEditBlock();
        QTextBlockFormat r = f;
        r.setProperty(Prop::BoxBottom, QStringLiteral("0.75 0 b0b0b0 single"));
        m_cursor.setPosition(b.position());
        m_cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        m_cursor.removeSelectedText();
        m_cursor.setBlockFormat(r);
        m_cursor.insertBlock(follows(f));
        m_cursor.endEditBlock();
        return settle(true);
    }
    m_cursor.beginEditBlock();
    if (m_cursor.hasSelection())
        m_cursor.removeSelectedText();
    const bool end = m_cursor.atBlockEnd() && m_cursor.positionInBlock() > 0;
    const QTextCharFormat letters = plainOf(PaperModel::lettersAt(m_cursor));
    m_cursor.insertBlock(follows(f), plainOf(PaperModel::markOf(m_cursor.block())));
    const ParaStyle *ps = m_model->style(style);
    if (end && ps && !ps->next.isEmpty() && ps->next != style && m_model->style(ps->next)) {
        m_cursor.setBlockFormat(m_model->blockOf(ps->next));
        PaperModel::setMark(m_cursor, m_model->lettersOf(ps->next));
        m_cursor.setCharFormat(m_model->lettersOf(ps->next));
    } else if (end && letters.fontPointSize() > 0) {
        PaperModel::setMark(m_cursor, letters);
        m_cursor.setCharFormat(letters);
    }
    m_cursor.endEditBlock();
    settle(true);
}

void Paper::erase(bool back, bool word)
{
    if (!m_cursor.hasSelection() && back && m_cursor.atBlockStart()) {
        const QTextBlockFormat f = m_cursor.blockFormat();
        if (f.intProperty(Prop::List) > 0) {
            setList({});
            return settle(true);
        }
        if (f.pageBreakPolicy() != QTextFormat::PageBreak_Auto || f.intProperty(Prop::SectionStart) > 0) {
            QTextBlockFormat n = f;
            n.clearProperty(QTextFormat::PageBreakPolicy);
            n.clearProperty(Prop::SectionStart);
            m_cursor.setBlockFormat(n);
            return settle(true);
        }
        // Behind a table: into its last cell, and never through its edge.
        const QTextBlock up = m_cursor.block().previous();
        if (!up.isValid() || m_cursor.document()->frameAt(up.position()) != m_cursor.currentFrame()
            || (table() && !(table()->cellAt(up.position()) == table()->cellAt(m_cursor)))) {
            if (up.isValid() && !table())
                m_cursor.setPosition(up.position() + up.length() - 1);
            return settle(false);
        }
    }
    if (!m_cursor.hasSelection() && !back && m_cursor.atBlockEnd()) {
        const QTextBlock n = m_cursor.block().next();
        if (!n.isValid() || m_cursor.document()->frameAt(n.position()) != m_cursor.currentFrame()
            || (table() && !(table()->cellAt(n.position()) == table()->cellAt(m_cursor))))
            return;
    }
    if (m_cursor.hasSelection()) {
        m_cursor.beginEditBlock();
        m_cursor.removeSelectedText();
        m_cursor.endEditBlock();
    } else if (word) {
        m_cursor.movePosition(back ? QTextCursor::PreviousWord : QTextCursor::NextWord, QTextCursor::KeepAnchor);
        m_cursor.removeSelectedText();
    } else if (back) {
        m_cursor.deletePreviousChar();
    } else {
        m_cursor.deleteChar();
    }
    settle(true);
}

/** False if a tab is only a tab. */
bool Paper::tab(bool back)
{
    if (QTextTable *t = table()) {
        const QTextTableCell c = t->cellAt(m_cursor);
        int row = c.row(), col = c.column() + (back ? -1 : c.columnSpan());
        if (col < 0)
            col = t->columns() - 1, --row;
        else if (col >= t->columns())
            col = 0, ++row;
        if (row < 0)
            return true;
        if (row >= t->rows())
            tableDo(QStringLiteral("rowBelow"), {});
        const QTextTableCell to = t->cellAt(qMin(row, t->rows() - 1), col);
        m_cursor.setPosition(to.firstPosition());
        m_cursor.setPosition(to.lastPosition(), QTextCursor::KeepAnchor);
        settle(false);
        return true;
    }
    if (m_cursor.blockFormat().intProperty(Prop::List) > 0 && (m_cursor.atBlockStart() || m_cursor.hasSelection() || back)) {
        shiftLevel(back ? -1 : 1);
        settle(true);
        return true;
    }
    if (back) {
        act(QStringLiteral("indent"), -1);
        return true;
    }
    return false;
}

void Paper::undo()
{
    if (m_area)
        m_model->doc()->undo();
    else
        m_model->doc()->undo(&m_cursor);
    settle(true);
}
void Paper::redo()
{
    if (m_area)
        m_model->doc()->redo();
    else
        m_model->doc()->redo(&m_cursor);
    settle(true);
}

// ── what is selected ───────────────────────────────────────────

static void blocksOf(QTextFrame::iterator it, QList<int> *out)
{
    for (; !it.atEnd(); ++it) {
        if (it.currentFrame())
            blocksOf(it.currentFrame()->begin(), out);
        else if (it.currentBlock().isValid())
            *out << it.currentBlock().position();
    }
}

QList<int> Paper::chosen() const
{
    QList<int> out;
    if (m_cursor.hasComplexSelection()) {
        const QTextTable *t = table();
        int r, rs, c, cs;
        m_cursor.selectedTableCells(&r, &rs, &c, &cs);
        for (int i = r; t && i < r + rs; ++i)
            for (int j = c; j < c + cs; ++j)
                if (const QTextTableCell cell = t->cellAt(i, j); cell.row() == i && cell.column() == j)
                    blocksOf(cell.begin(), &out);
        return out;
    }
    const QTextDocument *d = m_cursor.document();
    for (QTextBlock b = d->findBlock(m_cursor.selectionStart()); b.isValid() && b.position() <= m_cursor.selectionEnd(); b = b.next()) {
        // Up to the start of a line is not that line.
        if (b.position() == m_cursor.selectionEnd() && !out.isEmpty())
            break;
        out << b.position();
    }
    return out;
}

void Paper::eachBlock(const BlockEdit &f)
{
    QTextCursor c(m_cursor.document());
    m_cursor.beginEditBlock();
    for (int pos : chosen()) {
        c.setPosition(pos);
        QTextBlockFormat b = c.blockFormat();
        f(b, c.block());
        c.setBlockFormat(b);
    }
    m_cursor.endEditBlock();
    settle(true);
}

void Paper::eachLetter(const LetterEdit &f)
{
    if (!m_cursor.hasSelection()) {
        QTextCharFormat c = PaperModel::lettersAt(m_cursor);
        f(c);
        if (m_cursor.block().length() == 1)
            PaperModel::setMark(m_cursor, c);
        m_cursor.setCharFormat(c);
        lookHere();
        emit repaint();
        return;
    }
    const bool cells = m_cursor.hasComplexSelection();
    const int from = m_cursor.selectionStart(), to = m_cursor.selectionEnd();
    QTextCursor c(m_cursor.document());
    m_cursor.beginEditBlock();
    for (int pos : chosen()) {
        const QTextBlock b = m_cursor.document()->findBlock(pos);
        struct Run { int at, n; QTextCharFormat f; };
        QVector<Run> runs;
        eachRun(b, [&](int at, int n, const QTextCharFormat &was) {
            const int s = cells ? at : qMax(at, from), e = cells ? at + n : qMin(at + n, to);
            if (s < e)
                runs << Run{s, e - s, was};
        });
        for (Run &r : runs) {
            f(r.f);
            c.setPosition(r.at);
            c.setPosition(r.at + r.n, QTextCursor::KeepAnchor);
            c.setCharFormat(r.f);
        }
        if (cells || (from <= b.position() && to >= b.position() + b.length() - 1)) {
            c.setPosition(pos);
            QTextCharFormat w = PaperModel::markOf(b);
            f(w);
            PaperModel::setMark(c, w);
        }
    }
    m_cursor.endEditBlock();
    settle(true);
}

// ── styles ─────────────────────────────────────────────────────

/** Dress one paragraph anew: `keep` says which of its letters' own ways stay. */
static void redress(QTextCursor &c, const QTextBlock &b, const std::function<QTextCharFormat(const QTextCharFormat &)> &to)
{
    struct Run { int at, n; QTextCharFormat f; };
    QVector<Run> runs;
    eachRun(b, [&](int at, int n, const QTextCharFormat &f) { runs << Run{at, n, f}; });
    const int pos = b.position();
    for (const Run &r : std::as_const(runs)) {
        const QTextCharFormat n = to(r.f);
        if (n == r.f)
            continue;
        c.setPosition(r.at);
        c.setPosition(r.at + r.n, QTextCursor::KeepAnchor);
        c.setCharFormat(n);
    }
    c.setPosition(pos);
    PaperModel::setMark(c, to(PaperModel::markOf(b)));
}

void Paper::applyStyle(const QString &id)
{
    if (!m_model->style(id))
        return;
    QTextCursor c(m_cursor.document());
    m_cursor.beginEditBlock();
    const bool empty = m_cursor.block().length() == 1;
    for (int pos : chosen()) {
        const QTextBlock b = m_cursor.document()->findBlock(pos);
        const QTextBlockFormat was = b.blockFormat();
        const QTextCharFormat from = m_model->lettersOf(PaperModel::styleOf(b)), to = m_model->lettersOf(id);
        QTextBlockFormat f = m_model->blockOf(id);
        for (int p : {int(Prop::SectionStart), int(Prop::Marks), int(QTextFormat::PageBreakPolicy)})
            if (was.hasProperty(p))
                f.setProperty(p, was.property(p));
        if (id == QLatin1String("Normal"))
            for (int p : {int(Prop::List), int(Prop::Level), int(QTextFormat::BlockLeftMargin), int(QTextFormat::TextIndent)})
                if (was.intProperty(Prop::List) > 0 && was.hasProperty(p))
                    f.setProperty(p, was.property(p));
        redress(c, b, [&](const QTextCharFormat &o) {
            // What was made heavy or slanted stays so; what was only large does not.
            QTextCharFormat own = PaperModel::difference(o, from).toCharFormat();
            for (int p : {int(QTextFormat::FontFamilies), int(QTextFormat::FontPointSize), int(QTextFormat::FontLetterSpacing),
                          int(QTextFormat::FontLetterSpacingType)})
                own.clearProperty(p);
            if (!o.isAnchor())
                own.clearProperty(QTextFormat::ForegroundBrush);
            QTextCharFormat n = to;
            n.merge(own);
            return n;
        });
        c.setPosition(pos);
        c.setBlockFormat(f);
    }
    m_cursor.endEditBlock();
    if (empty)
        m_cursor.setCharFormat(m_model->lettersOf(id));
}

QVariantList Paper::styles() const
{
    QVariantList out;
    for (const ParaStyle &p : m_model->s.styles) {
        const QTextCharFormat f = m_model->lettersOf(p.id);
        out << QVariantMap{{QStringLiteral("v"), p.id}, {QStringLiteral("t"), p.name}, {QStringLiteral("size"), f.fontPointSize()},
                           {QStringLiteral("weight"), f.fontWeight()}, {QStringLiteral("italic"), f.fontItalic()},
                           {QStringLiteral("font"), f.fontFamilies().toStringList().value(0)}};
    }
    return out;
}

QVariantMap Paper::styleLook(const QString &id) const
{
    const QTextCharFormat f = m_model->lettersOf(id);
    const QTextBlockFormat b = m_model->blockOf(id);
    const Qt::Alignment a = b.alignment();
    return {{QStringLiteral("font"), f.fontFamilies().toStringList().value(0)}, {QStringLiteral("size"), f.fontPointSize()},
            {QStringLiteral("bold"), f.fontWeight() >= QFont::DemiBold}, {QStringLiteral("italic"), f.fontItalic()},
            {QStringLiteral("color"), f.hasProperty(QTextFormat::ForegroundBrush) ? f.foreground().color().name() : QString()},
            {QStringLiteral("before"), b.topMargin()}, {QStringLiteral("after"), b.bottomMargin()},
            {QStringLiteral("line"), b.lineHeight() / 100},
            {QStringLiteral("align"), a & Qt::AlignHCenter ? QStringLiteral("center") : a & Qt::AlignRight ? QStringLiteral("right")
                                    : a & Qt::AlignJustify ? QStringLiteral("justify") : QStringLiteral("left")}};
}

static Qt::Alignment alignOf(const QString &a)
{
    return a == QLatin1String("center") ? Qt::AlignHCenter : a == QLatin1String("right") ? Qt::AlignRight
         : a == QLatin1String("justify") ? Qt::AlignJustify : Qt::AlignLeft;
}

void Paper::changeStyle(const QString &id, const QVariantMap &look)
{
    if (!m_model->style(id))
        return;
    QHash<QString, QPair<QTextBlockFormat, QTextCharFormat>> was;
    for (const ParaStyle &p : std::as_const(m_model->s.styles))
        was.insert(p.id, {m_model->blockOf(p.id), m_model->lettersOf(p.id)});
    QTextCursor c(m_model->doc());
    c.beginEditBlock();
    m_model->change([&](PaperState &s) {
        for (ParaStyle &p : s.styles) {
            if (p.id != id)
                continue;
            for (auto it = look.cbegin(); it != look.cend(); ++it) {
                const QString k = it.key();
                const QVariant &v = it.value();
                if (k == QLatin1String("font"))
                    p.letters.setFontFamilies({v.toString()});
                else if (k == QLatin1String("size"))
                    p.letters.setFontPointSize(qBound(4.0, v.toDouble(), 400.0));
                else if (k == QLatin1String("bold"))
                    p.letters.setFontWeight(v.toBool() ? QFont::Bold : QFont::Normal);
                else if (k == QLatin1String("italic"))
                    p.letters.setFontItalic(v.toBool());
                else if (k == QLatin1String("color") && !v.toString().isEmpty())
                    p.letters.setForeground(QColor(v.toString()));
                else if (k == QLatin1String("color"))
                    p.letters.setForeground(QColor(Qt::black));
                else if (k == QLatin1String("before"))
                    p.block.setTopMargin(v.toDouble());
                else if (k == QLatin1String("after"))
                    p.block.setBottomMargin(v.toDouble());
                else if (k == QLatin1String("line"))
                    p.block.setLineHeight(v.toDouble() * 100, QTextBlockFormat::ProportionalHeight);
                else if (k == QLatin1String("align"))
                    p.block.setAlignment(alignOf(v.toString()));
            }
        }
    });
    QList<QTextDocument *> docs{m_model->doc()};
    for (int sub : m_model->subs())
        docs << m_model->sub(sub);
    for (QTextDocument *d : std::as_const(docs)) {
        QTextCursor k(d);
        k.beginEditBlock();
        for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
            const QString s = PaperModel::styleOf(b);
            const auto old = was.value(s);
            const QTextBlockFormat nb = m_model->blockOf(s);
            const QTextCharFormat nl = m_model->lettersOf(s);
            if (nb != old.first) {
                k.setPosition(b.position());
                k.setBlockFormat(PaperModel::rebase(b.blockFormat(), old.first, nb));
            }
            if (nl != old.second)
                redress(k, b, [&](const QTextCharFormat &o) { return PaperModel::rebase(o, old.second, nl); });
        }
        k.endEditBlock();
    }
    c.endEditBlock();
    settle(true);
}

// ── lists ──────────────────────────────────────────────────────

void Paper::setList(const QString &kind)
{
    const QList<int> at = chosen();
    if (at.isEmpty())
        return;
    QTextCursor c(m_cursor.document());
    m_cursor.beginEditBlock();
    int id = 0;
    if (!kind.isEmpty()) {
        // One that stands just above goes on.
        const QTextBlock up = m_cursor.document()->findBlock(at.first()).previous();
        const int last = up.isValid() ? up.blockFormat().intProperty(Prop::List) : 0;
        const auto it = m_model->s.lists.constFind(last);
        if (last > 0 && it != m_model->s.lists.constEnd() && it->bullets() == (kind == QLatin1String("bullets")))
            id = last;
        else
            m_model->change([&](PaperState &) { id = m_model->newList(kind == QLatin1String("bullets") ? PaperModel::bulletList() : PaperModel::numberList()); });
    }
    for (int pos : at) {
        c.setPosition(pos);
        QTextBlockFormat f = c.blockFormat();
        const QTextBlockFormat style = m_model->blockOf(PaperModel::styleOf(c.block()));
        if (!id) {
            f.clearProperty(Prop::List);
            f.clearProperty(Prop::Level);
            f.setLeftMargin(style.leftMargin());
            f.setTextIndent(style.textIndent());
            f.setBottomMargin(style.bottomMargin());
            f.clearProperty(Prop::Snug);
        } else {
            const int lvl = qBound(0, f.intProperty(Prop::Level), 8);
            const ListLevel &l = m_model->s.lists[id].levels[lvl];
            f.setProperty(Prop::List, id);
            f.setProperty(Prop::Level, lvl);
            f.setLeftMargin(l.left);
            f.setTextIndent(-l.hang);
            f.setBottomMargin(qMin(3.0, style.bottomMargin()));
        }
        c.setBlockFormat(f);
    }
    m_cursor.endEditBlock();
}

void Paper::shiftLevel(int by)
{
    eachBlock([&](QTextBlockFormat &f, const QTextBlock &) {
        const auto it = m_model->s.lists.constFind(f.intProperty(Prop::List));
        if (f.intProperty(Prop::List) <= 0 || it == m_model->s.lists.constEnd())
            return;
        const int lvl = qBound(0, f.intProperty(Prop::Level) + by, 8);
        f.setProperty(Prop::Level, lvl);
        f.setLeftMargin(it->levels[lvl].left);
        f.setTextIndent(-it->levels[lvl].hang);
    });
}

// ── by name ────────────────────────────────────────────────────

void Paper::act(const QString &what, const QVariant &v)
{
    const auto is = [&](const char *s) { return what == QLatin1String(s); };
    if (is("bold"))
        return eachLetter([on = !m_here.value(what).toBool()](QTextCharFormat &f) { f.setFontWeight(on ? QFont::Bold : QFont::Normal); });
    if (is("italic"))
        return eachLetter([on = !m_here.value(what).toBool()](QTextCharFormat &f) { f.setFontItalic(on); });
    if (is("underline"))
        return eachLetter([on = !m_here.value(what).toBool()](QTextCharFormat &f) { f.setFontUnderline(on); });
    if (is("strike"))
        return eachLetter([on = !m_here.value(what).toBool()](QTextCharFormat &f) { f.setFontStrikeOut(on); });
    if (is("sup") || is("sub"))
        return eachLetter([on = !m_here.value(what).toBool(), up = is("sup")](QTextCharFormat &f) {
            f.setVerticalAlignment(!on ? QTextCharFormat::AlignNormal : up ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
        });
    if (is("font"))
        return eachLetter([&](QTextCharFormat &f) { f.setFontFamilies({v.toString()}); });
    if (is("size"))
        return eachLetter([&](QTextCharFormat &f) { if (v.toDouble() > 0) f.setFontPointSize(qBound(2.0, v.toDouble(), 400.0)); });
    if (is("larger") || is("smaller"))
        return eachLetter([up = is("larger")](QTextCharFormat &f) {
            const qreal s = f.fontPointSize(), step = s < 14 ? 1 : s < 32 ? 2 : 4;
            f.setFontPointSize(qBound(4.0, up ? s + step : s - step, 400.0));
        });
    if (is("color"))
        return eachLetter([&](QTextCharFormat &f) { if (v.toString().isEmpty()) f.clearForeground(); else f.setForeground(QColor(v.toString())); });
    if (is("highlight"))
        return eachLetter([&](QTextCharFormat &f) { if (v.toString().isEmpty()) f.clearBackground(); else f.setBackground(QColor(v.toString())); });
    if (is("plain")) {
        const QTextCharFormat to = m_model->lettersOf(m_here.value(QStringLiteral("style")).toString());
        return eachLetter([&](QTextCharFormat &f) {
            if (f.objectType() != QTextFormat::NoObject)
                return;
            QTextCharFormat n = to;
            if (f.isAnchor())
                n.setAnchor(true), n.setAnchorHref(f.anchorHref()), n.setFontUnderline(true);
            f = n;
        });
    }
    if (is("style")) {
        applyStyle(v.toString());
        return settle(true);
    }
    if (is("bullets") || is("numbers")) {
        setList(m_here.value(QStringLiteral("list")) == what ? QString() : what);
        return settle(true);
    }
    if (is("restart"))      // begin counting again here
        return m_model->change([&](PaperState &s) {
            const int id = m_cursor.blockFormat().intProperty(Prop::List);
            if (id <= 0 || !s.lists.contains(id))
                return;
            ListDef d = s.lists.value(id);
            d.family = 0;
            const int n = m_model->newList(d);
            QTextCursor c = m_cursor;
            c.beginEditBlock();
            for (QTextBlock b = m_cursor.block(); b.isValid(); b = b.next()) {
                QTextBlockFormat f = b.blockFormat();
                if (f.intProperty(Prop::List) != id)
                    break;
                f.setProperty(Prop::List, n);
                c.setPosition(b.position());
                c.setBlockFormat(f);
            }
            c.endEditBlock();
        });
    if (is("level")) {
        shiftLevel(v.toInt());
        return;
    }
    if (is("align")) {
        if (m_here.value(QStringLiteral("table")).toBool() && v.toString().startsWith(QLatin1String("cell")))
            return tableDo(what, v);
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setAlignment(alignOf(v.toString())); });
    }
    if (is("line"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setLineHeight(qBound(0.5, v.toDouble(), 5.0) * 100, QTextBlockFormat::ProportionalHeight); });
    if (is("before"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setTopMargin(qBound(0.0, v.toDouble(), 500.0)); });
    if (is("after"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setBottomMargin(qBound(0.0, v.toDouble(), 500.0)); });
    if (is("left"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setLeftMargin(qBound(0.0, v.toDouble(), 400.0)); });
    if (is("right"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setRightMargin(qBound(0.0, v.toDouble(), 400.0)); });
    if (is("first"))
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setTextIndent(qBound(-200.0, v.toDouble(), 200.0)); });
    if (is("indent")) {
        if (m_here.value(QStringLiteral("list")).toString().size())
            return shiftLevel(v.toInt());
        return eachBlock([&](QTextBlockFormat &f, const QTextBlock &) { f.setLeftMargin(qBound(0.0, f.leftMargin() + 18 * v.toInt(), 400.0)); });
    }
    if (is("keepNext"))
        return eachBlock([on = !m_here.value(what).toBool()](QTextBlockFormat &f, const QTextBlock &) { f.setProperty(Prop::KeepNext, on); });
    if (is("rule"))
        return eachBlock([](QTextBlockFormat &f, const QTextBlock &) {
            if (f.stringProperty(Prop::BoxBottom).isEmpty())
                f.setProperty(Prop::BoxBottom, QStringLiteral("0.75 4 111111 single"));
            else
                f.clearProperty(Prop::BoxBottom);
        });
    if (is("pageBreak")) {
        if (m_area || table())
            return;
        m_cursor.beginEditBlock();
        if (m_cursor.hasSelection())
            m_cursor.removeSelectedText();
        QTextBlockFormat f = follows(m_cursor.blockFormat());
        f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (m_cursor.atBlockStart() && m_cursor.position() > 0)
            m_cursor.setBlockFormat(f);
        else
            m_cursor.insertBlock(f);
        m_cursor.endEditBlock();
        return settle(true);
    }
    if (is("link"))
        return link(v.toString());
    if (is("note"))
        return insertNote();
    if (is("toc"))
        return insertToc(false);
    if (is("updateToc"))
        return insertToc(true);
    if (is("header") || is("footer"))
        return strip(is("footer"));
    if (is("text"))
        return enter(0, 0);
    if (is("field")) {
        QTextCharFormat f = plainOf(PaperModel::lettersAt(m_cursor));
        f.setObjectType(Prop::FieldObject);
        f.setProperty(Prop::Field, v.toString());
        m_cursor.insertText(QString(QChar::ObjectReplacementCharacter), f);
        f.clearProperty(QTextFormat::ObjectType);
        f.clearProperty(Prop::Field);
        m_cursor.setCharFormat(f);
        return settle(true);
    }
    if (is("pageNumbers")) {
        strip(true);
        if (!m_area)
            return;
        QTextCursor c(areaDoc());
        c.beginEditBlock();
        c.select(QTextCursor::Document);
        c.removeSelectedText();
        QTextBlockFormat b = m_model->blockOf(QStringLiteral("Header"));
        b.setAlignment(alignOf(v.toString()));
        c.setBlockFormat(b);
        PaperModel::setMark(c, m_model->lettersOf(QStringLiteral("Header")));
        c.setCharFormat(m_model->lettersOf(QStringLiteral("Header")));
        m_cursor = c;
        act(QStringLiteral("field"), QStringLiteral("PAGE"));
        c.endEditBlock();
        return enter(0, 0);
    }
    if (is("remark"))
        return remark(v.toString());
    if (is("dropRemark") || is("goRemark")) {
        const int id = v.toInt();
        const bool drop = is("dropRemark");
        QTextCursor c(m_model->doc());
        if (drop)
            c.beginEditBlock();
        int at = -1;
        for (QTextBlock b = m_model->doc()->begin(); b.isValid(); b = b.next()) {
            QVector<QPair<int, int>> runs;
            eachRun(b, [&](int from, int n, const QTextCharFormat &f) { if (f.hasProperty(Prop::Comment) && f.intProperty(Prop::Comment) == id) runs << qMakePair(from, n); });
            for (const auto &r : std::as_const(runs)) {
                if (at < 0)
                    at = r.first;
                if (!drop)
                    break;
                c.setPosition(r.first);
                c.setPosition(r.first + r.second, QTextCursor::KeepAnchor);
                QTextCharFormat f = c.charFormat();
                f.clearProperty(Prop::Comment);
                c.setCharFormat(f);
            }
        }
        if (drop)
            c.endEditBlock();
        else
            return at >= 0 ? go(at + 1) : void();
        return settle(true);
    }
    if (is("accept") || is("reject"))
        return resolve(is("accept"), false);
    if (is("acceptAll") || is("rejectAll"))
        return resolve(is("acceptAll"), true);
    if (is("alt") && m_here.value(QStringLiteral("picture")).toBool())
        return eachLetter([&](QTextCharFormat &f) { f.setProperty(QTextFormat::ImageAltText, v.toString()); });
    if (is("selectAll")) {
        m_cursor.select(QTextCursor::Document);
        return settle(false);
    }
    if (is("title"))
        return m_model->change([&](PaperState &s) { s.title = v.toString(); });
    static const QStringList sheet{"paper", "wide", "margins", "section", "firstDiffers", "startAt"};
    if (sheet.contains(what))
        return sheetDo(what, v);
    if (table())
        tableDo(what, v);
}

void Paper::link(const QString &to)
{
    // Only to places; nothing that runs something.
    QString href = to.trimmed();
    static const QStringList good{"http", "https", "mailto", "ftp", "tel"};
    if (!href.isEmpty() && !href.startsWith(u'#') && !good.contains(QUrl(href).scheme().toLower()))
        href = href.contains(u'@') && !href.contains(u'/') ? QStringLiteral("mailto:") + href : QStringLiteral("https://") + href;
    const auto dress = [&](QTextCharFormat &f) {
        if (href.isEmpty()) {
            f.clearProperty(QTextFormat::IsAnchor);
            f.clearProperty(QTextFormat::AnchorHref);
            f.setFontUnderline(false);
        } else {
            f.setAnchor(true);
            f.setAnchorHref(href);
            f.setFontUnderline(true);
        }
    };
    if (!m_cursor.hasSelection()) {
        const QTextCharFormat f = PaperModel::lettersAt(m_cursor);
        if (f.isAnchor()) {
            // The whole of the link the caret is in.
            QTextCursor c = m_cursor;
            eachRun(m_cursor.block(), [&](int at, int n, const QTextCharFormat &r) {
                if (r.anchorHref() == f.anchorHref() && at <= m_cursor.position() && at + n >= m_cursor.position()) {
                    c.setPosition(at);
                    c.setPosition(at + n, QTextCursor::KeepAnchor);
                }
            });
            m_cursor = c;
        } else if (!href.isEmpty()) {
            QTextCharFormat n = f;
            dress(n);
            m_cursor.insertText(to.trimmed(), n);
            m_cursor.setCharFormat(f);
            return settle(true);
        }
    }
    eachLetter(dress);
}

void Paper::remark(const QString &text)
{
    if (m_area || !m_cursor.hasSelection() || text.trimmed().isEmpty())
        return;
    m_cursor.beginEditBlock();
    int id = 0;
    m_model->change([&](PaperState &s) {
        id = s.remarks.isEmpty() ? 0 : s.remarks.lastKey() + 1;
        s.remarks.insert(id, {s.author.isEmpty() ? QStringLiteral("Me") : s.author, text.trimmed(), QDateTime::currentDateTime()});
    });
    eachLetter([&](QTextCharFormat &f) { f.setProperty(Prop::Comment, id); });
    m_cursor.endEditBlock();
}

/** Take what somebody proposed, or put it back as it was. */
void Paper::resolve(bool accept, bool all)
{
    QTextDocument *d = m_model->doc();
    if (m_area)
        return;
    struct Run { int at, n; bool added; };
    QVector<Run> runs;
    const int from = m_cursor.selectionStart(), to = m_cursor.selectionEnd();
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next())
        eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
            const bool added = f.hasProperty(Prop::Added);
            if ((added || f.hasProperty(Prop::Removed)) && (all || (at <= to && at + n >= from)))
                runs << Run{at, n, added};
        });
    QTextCursor c(d);
    c.beginEditBlock();
    for (int i = int(runs.size()) - 1; i >= 0; --i) {
        c.setPosition(runs[i].at);
        c.setPosition(runs[i].at + runs[i].n, QTextCursor::KeepAnchor);
        if (runs[i].added != accept) {
            c.removeSelectedText();
            continue;
        }
        QTextCharFormat f = c.charFormat();
        f.clearProperty(Prop::Added);
        f.clearProperty(Prop::Removed);
        c.setCharFormat(f);
    }
    c.endEditBlock();
    settle(true);
}

// ── beside the text ────────────────────────────────────────────

void Paper::insertNote()
{
    if (m_area || !m_sheets)
        return;
    const int id = m_model->addSub();
    QTextDocument *d = m_model->sub(id);
    d->setUndoRedoEnabled(false);
    QTextCursor n(d);
    n.setBlockFormat(m_model->blockOf(QStringLiteral("FootnoteText")));
    PaperModel::setMark(n, m_model->lettersOf(QStringLiteral("FootnoteText")));
    d->setUndoRedoEnabled(true);
    if (m_cursor.hasSelection())
        m_cursor.setPosition(m_cursor.selectionEnd());
    QTextCharFormat f = plainOf(PaperModel::lettersAt(m_cursor));
    const QTextCharFormat after = f;
    f.setObjectType(Prop::NoteObject);
    f.setProperty(Prop::Note, id);
    m_cursor.insertText(QString(QChar::ObjectReplacementCharacter), f);
    m_cursor.setCharFormat(after);
    enter(id, m_model->layout()->pageOf(m_cursor.position() - 1));
    m_cursor.setCharFormat(m_model->lettersOf(QStringLiteral("FootnoteText")));
    settle(true);
}

void Paper::strip(bool foot)
{
    if (!m_sheets)
        setSheets(true);
    const int page = m_area ? m_areaPage : m_model->layout()->pageOf(m_cursor.position());
    int id = m_model->layout()->strip(page, foot);
    if (!id) {
        id = m_model->addSub();
        QTextDocument *d = m_model->sub(id);
        d->setUndoRedoEnabled(false);
        QTextCursor n(d);
        n.setBlockFormat(m_model->blockOf(QStringLiteral("Header")));
        PaperModel::setMark(n, m_model->lettersOf(QStringLiteral("Header")));
        d->setUndoRedoEnabled(true);
        const PageBox &p = m_model->layout()->page(page);
        m_model->change([&](PaperState &s) {
            const Section &at = s.sections[p.section];
            const int which = at.firstDiffers && p.inSection == 0 ? 1 : s.evenDiffers && p.number % 2 == 0 ? 2 : 0;
            for (Section &o : s.sections)
                if (int &slot = foot ? o.footer[which] : o.header[which]; !slot)
                    slot = id;
        });
    }
    enter(id, page);
    if (m_cursor.document()->isEmpty())
        m_cursor.setCharFormat(m_model->lettersOf(QStringLiteral("Header")));
    settle(false);
}

/** The headings, with the pages they are on. */
void Paper::insertToc(bool update)
{
    if (m_area)
        return;
    QTextDocument *d = m_model->doc();
    QTextCursor c = m_cursor;
    int at = -1, end = -1;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next())
        if (b.blockFormat().boolProperty(Prop::Toc)) {
            if (at < 0)
                at = b.position();
            end = b.position() + b.length() - 1;
        } else if (at >= 0) {
            break;
        }
    if (update && at < 0)
        return;
    c.beginEditBlock();
    // What it points at, each with a name.
    struct Head { int level; QString text, name; };
    const auto gather = [&] {
        QVector<Head> heads;
        QTextCursor k(d);
        int n = 0;
        for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
            const int lvl = m_model->outlineOf(b);
            QString text = b.text().simplified();
            text.remove(QChar::ObjectReplacementCharacter);
            if (lvl < 0 || lvl > 2 || text.isEmpty())
                continue;
            QTextBlockFormat f = b.blockFormat();
            const QString name = QStringLiteral("_Toc%1").arg(++n, 6, 10, QChar(u'0'));
            QStringList marks = f.property(Prop::Marks).toStringList();
            QStringList now;
            for (const QString &m : std::as_const(marks))
                if (!m.startsWith(QLatin1String("_Toc")))
                    now << m;
            now << name;
            if (now != marks) {
                f.setProperty(Prop::Marks, now);
                k.setPosition(b.position());
                k.setBlockFormat(f);
            }
            const QString label = m_model->layout()->box(b)->label;
            heads << Head{lvl, (label.isEmpty() ? QString() : label + u' ') + text.left(300), name};
        }
        return heads;
    };
    const QVector<Head> heads = gather();
    const Section &sec = m_model->s.sections[sectionHere()];
    const auto line = [&](QTextCursor &w, const Head &h, const QString &page) {
        const QString id = QStringLiteral("TOC%1").arg(h.level + 1);
        QTextBlockFormat f = m_model->blockOf(id);
        QTextOption::Tab t(sec.body().width(), QTextOption::RightTab, u'.');
        f.setTabPositions({t});
        f.setProperty(Prop::Toc, true);
        QTextCharFormat l = m_model->lettersOf(id);
        w.setBlockFormat(f);
        PaperModel::setMark(w, l);
        l.setAnchor(true);
        l.setAnchorHref(u'#' + h.name);
        w.insertText(h.text + u'\t' + page, l);
    };
    if (at >= 0) {
        c.setPosition(at);
        c.setPosition(end, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    } else {
        if (c.hasSelection())
            c.setPosition(c.selectionEnd());
        if (c.block().length() > 1) {
            c.movePosition(QTextCursor::EndOfBlock);
            c.insertBlock(m_model->blockOf(QStringLiteral("Normal")), m_model->lettersOf(QStringLiteral("Normal")));
        }
        // Something has to follow it.
        c.insertBlock(follows(c.blockFormat()), PaperModel::markOf(c.block()));
        c.movePosition(QTextCursor::PreviousBlock);
        at = c.position();
    }
    if (heads.isEmpty()) {
        QTextBlockFormat f = m_model->blockOf(QStringLiteral("Normal"));
        f.setProperty(Prop::Toc, true);
        c.setBlockFormat(f);
        c.insertText(QStringLiteral("Headings appear here. Update this when there are some."), m_model->lettersOf(QStringLiteral("Caption")));
    }
    for (int i = 0; i < heads.size(); ++i) {
        if (i)
            c.insertBlock();
        line(c, heads[i], QStringLiteral("00"));
    }
    c.endEditBlock();
    // Now it is as long as it will be, and the pages can be told.
    QHash<QString, int> pages;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next())
        for (const QString &m : b.blockFormat().property(Prop::Marks).toStringList())
            pages[m] = m_model->layout()->page(m_model->layout()->pageOf(b.position())).number;
    c.joinPreviousEditBlock();
    for (QTextBlock b = d->findBlock(at); b.isValid() && b.blockFormat().boolProperty(Prop::Toc) && !heads.isEmpty(); b = b.next()) {
        const QString text = b.text();
        const int tab = int(text.lastIndexOf(u'\t'));
        if (tab < 0)
            continue;
        QTextCursor k(d);
        k.setPosition(b.position() + tab + 1);
        const QTextCharFormat f = (k.setPosition(b.position() + 1), k.charFormat());
        k.setPosition(b.position() + tab + 1);
        k.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        k.insertText(QString::number(pages.value(f.anchorHref().mid(1))), f);
    }
    c.endEditBlock();
    settle(true);
}

// ── sheets ─────────────────────────────────────────────────────

void Paper::setSheets(bool on)
{
    if (m_sheets == on)
        return;
    if (!on)
        enter(0, 0);
    m_sheets = on;
    m_model->layout()->setSheets(on);
    emit sheetsChanged();
    emit repaint();
    emit caretMoved(true);
}

static const struct { const char *name; qreal w, h; } PAPERS[] = {
    {"A4", 210, 297}, {"Letter", 215.9, 279.4}, {"Legal", 215.9, 355.6}, {"A5", 148, 210}, {"A3", 297, 420}};

QVariantMap Paper::sheet() const
{
    const int at = sectionHere();
    const Section &s = m_model->s.sections[at];
    const qreal w = qMin(s.paper.width(), s.paper.height()) / MM, h = qMax(s.paper.width(), s.paper.height()) / MM;
    QString name;
    for (const auto &p : PAPERS)
        if (qAbs(p.w - w) < 1.5 && qAbs(p.h - h) < 1.5)
            name = QLatin1String(p.name);
    const auto mm = [](qreal v) { return qRound(v / MM * 10) / 10.0; };
    return {{QStringLiteral("paper"), name}, {QStringLiteral("wide"), s.paper.width() > s.paper.height()},
            {QStringLiteral("width"), mm(s.paper.width())}, {QStringLiteral("height"), mm(s.paper.height())},
            {QStringLiteral("l"), mm(s.margins.left())}, {QStringLiteral("t"), mm(s.margins.top())},
            {QStringLiteral("r"), mm(s.margins.right())}, {QStringLiteral("b"), mm(s.margins.bottom())},
            {QStringLiteral("firstDiffers"), s.firstDiffers}, {QStringLiteral("startAt"), s.startAt},
            {QStringLiteral("section"), at + 1}, {QStringLiteral("sections"), m_model->s.sections.size()},
            {QStringLiteral("bodyWidth"), s.body().width()}};
}

void Paper::sheetDo(const QString &what, const QVariant &v)
{
    const int at = sectionHere();
    if (what == QLatin1String("section")) {
        if (m_area || table())
            return;
        m_cursor.beginEditBlock();
        int id = 0;
        m_model->change([&](PaperState &s) {
            Section n = s.sections[at];
            n.startAt = -1;
            n.flows = false;
            n.firstDiffers = false;
            s.sections << n;
            id = int(s.sections.size()) - 1;
        });
        QTextBlockFormat f = follows(m_cursor.blockFormat());
        f.setProperty(Prop::SectionStart, id);
        if (m_cursor.atBlockStart() && m_cursor.position() > 0)
            m_cursor.setBlockFormat(f);
        else
            m_cursor.insertBlock(f);
        m_cursor.endEditBlock();
        return settle(true);
    }
    m_model->change([&](PaperState &st) {
        Section &s = st.sections[at];
        if (what == QLatin1String("paper")) {
            const bool wide = s.paper.width() > s.paper.height();
            for (const auto &p : PAPERS)
                if (v.toString() == QLatin1String(p.name))
                    s.paper = wide ? QSizeF(p.h * MM, p.w * MM) : QSizeF(p.w * MM, p.h * MM);
        } else if (what == QLatin1String("wide")) {
            if (v.toBool() != (s.paper.width() > s.paper.height()))
                s.paper.transpose();
        } else if (what == QLatin1String("margins")) {
            const QVariantMap m = v.toMap();
            const auto one = [&](const char *k, qreal was, qreal most) {
                const QVariant x = m.value(QLatin1String(k));
                return x.isValid() ? qBound(0.0, x.toDouble() * MM, most) : was;
            };
            const qreal w = s.paper.width() * 0.42, h = s.paper.height() * 0.42;
            s.margins = QMarginsF(one("l", s.margins.left(), w), one("t", s.margins.top(), h), one("r", s.margins.right(), w), one("b", s.margins.bottom(), h));
        } else if (what == QLatin1String("firstDiffers")) {
            s.firstDiffers = v.toBool();
        } else if (what == QLatin1String("startAt")) {
            s.startAt = v.toInt();
        }
    });
    settle(true);
}

// ── tables ─────────────────────────────────────────────────────

void Paper::insertTable(int rows, int cols)
{
    rows = qBound(1, rows, 500), cols = qBound(1, cols, 40);
    if (m_cursor.hasSelection())
        m_cursor.setPosition(m_cursor.selectionEnd());
    m_cursor.beginEditBlock();
    // Behind a line with something in it, in the place of an empty one.
    const bool empty = m_cursor.block().length() == 1;
    if (!empty)
        m_cursor.movePosition(QTextCursor::EndOfBlock);
    QTextTable *t = putTable(m_model, m_cursor, rows, cols, {}, empty);
    m_cursor.setPosition(t->cellAt(0, 0).firstPosition());
    m_cursor.setCharFormat(PaperModel::markOf(m_cursor.block()));
    m_cursor.endEditBlock();
    settle(true);
}

/** Take away one row or column. A cell that spans both ways would lose as many
    as it has of the other, so it is cut the other way first and put together
    again after. */
static void dropOne(QTextTable *t, int at, bool column)
{
    struct Span { int r, c, rows, cols; };
    QVector<Span> spans;
    for (int i = 0; i < (column ? t->rows() : t->columns()); ++i) {
        const QTextTableCell k = column ? t->cellAt(i, at) : t->cellAt(at, i);
        if (k.rowSpan() > 1 && k.columnSpan() > 1 && (column ? k.row() : k.column()) == i)
            spans << Span{k.row(), k.column(), k.rowSpan(), k.columnSpan()};
    }
    for (const Span &s : std::as_const(spans))
        t->splitCell(s.r, s.c, column ? 1 : s.rows, column ? s.cols : 1);
    column ? t->removeColumns(at, 1) : t->removeRows(at, 1);
    for (const Span &s : std::as_const(spans))
        t->mergeCells(s.r, s.c, s.rows - (column ? 0 : 1), s.cols - (column ? 1 : 0));
}

void Paper::tableDo(const QString &what, const QVariant &v)
{
    QTextTable *t = table();
    if (!t)
        return;
    const auto is = [&](const char *s) { return what == QLatin1String(s); };
    const QTextTableCell at = t->cellAt(m_cursor);
    int r = at.row(), rs = 1, c = at.column(), cs = 1;
    if (m_cursor.hasComplexSelection())
        m_cursor.selectedTableCells(&r, &rs, &c, &cs);
    const auto cells = [&](const std::function<void(QTextTableCellFormat &)> &f) {
        for (int i = r; i < r + rs; ++i)
            for (int j = c; j < c + cs; ++j) {
                QTextTableCell cell = t->cellAt(i, j);
                QTextTableCellFormat cf = cell.format().toTableCellFormat();
                f(cf);
                cell.setFormat(cf);
            }
    };
    const auto dressLike = [&](QTextTableCell to, const QTextTableCell &from) {
        QTextTableCellFormat f = from.format().toTableCellFormat();
        f.clearProperty(QTextFormat::TableCellRowSpan);
        f.clearProperty(QTextFormat::TableCellColumnSpan);
        to.setFormat(f);
        QTextCursor k = to.firstCursorPosition(), o = from.firstCursorPosition();
        k.setBlockFormat(follows(o.blockFormat()));
        PaperModel::setMark(k, plainOf(PaperModel::markOf(o.block())));
    };
    m_cursor.beginEditBlock();
    if (is("rowAbove") || is("rowBelow")) {
        const int to = is("rowAbove") ? r : r + rs, like = is("rowAbove") ? r + 1 : r + rs - 1;
        if (t->rows() < 5000) {
            t->insertRows(to, 1);
            // Not like the headings, if there is another one to go by.
            const int from = like < t->format().headerRowCount() && to + 1 < t->rows() ? to + 1 : like;
            for (int j = 0; j < t->columns(); ++j)
                if (t->cellAt(to, j).row() == to)
                    dressLike(t->cellAt(to, j), t->cellAt(from, j));
            m_cursor.setPosition(t->cellAt(to, c).firstPosition());
        }
    } else if (is("colLeft") || is("colRight")) {
        const int to = is("colLeft") ? c : c + cs, like = is("colLeft") ? c + 1 : c + cs - 1;
        if (t->columns() < 60) {
            QTextTableFormat f = t->format();
            QVector<QTextLength> w = f.columnWidthConstraints();
            const TableBox *tb = PaperModel::layoutOf(m_cursor.document())->tableBox(t);
            t->insertColumns(to, 1);
            for (int i = 0; i < t->rows(); ++i)
                if (t->cellAt(i, to).column() == to)
                    dressLike(t->cellAt(i, to), t->cellAt(i, like));
            // The others make room for it.
            const int n = t->columns();
            QVector<QTextLength> now;
            const qreal whole = tb ? tb->cols.last() - tb->cols.first() : 1;
            for (int j = 0, k = 0; j < n; ++j) {
                const qreal share = j == to || !tb ? 1.0 / n : (tb->cols.value(k + 1) - tb->cols.value(k)) / whole * (n - 1) / n;
                if (j != to)
                    ++k;
                now << (f.width().type() == QTextLength::PercentageLength ? QTextLength(QTextLength::PercentageLength, share * 100)
                                                                         : QTextLength(QTextLength::FixedLength, share * whole / TWIP));
            }
            f = t->format();
            f.setColumnWidthConstraints(now);
            t->setFormat(f);
            m_cursor.setPosition(t->cellAt(r, to).firstPosition());
        }
    } else if (is("deleteTable") || (is("deleteRow") && rs >= t->rows()) || (is("deleteColumn") && cs >= t->columns())) {
        QTextCursor k = t->firstCursorPosition();
        k.setPosition(t->firstPosition() - 1);
        const bool hidden = k.blockFormat().boolProperty(Prop::Hidden);
        t->removeRows(0, t->rows());
        if (hidden && k.block().length() == 1 && k.block().next().isValid()) {
            k.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
            const QTextBlockFormat b = k.blockFormat();
            const QTextCharFormat l = PaperModel::markOf(k.block());
            k.removeSelectedText();
            QTextBlockFormat n = b;
            n.clearProperty(Prop::Hidden);
            k.setBlockFormat(n);
            PaperModel::setMark(k, l);
        }
        m_cursor = k;
        m_cursor.endEditBlock();
        return settle(true);
    } else if (is("deleteRow")) {
        for (int i = 0; i < rs; ++i)
            dropOne(t, r, false);
        m_cursor.setPosition(t->cellAt(qMin(r, t->rows() - 1), c).firstPosition());
    } else if (is("deleteColumn")) {
        for (int i = 0; i < cs; ++i)
            dropOne(t, c, true);
        QTextTableFormat f = t->format();
        QVector<QTextLength> w = f.columnWidthConstraints();
        qreal sum = 0;
        for (const QTextLength &l : std::as_const(w))
            sum += l.rawValue();
        if (f.width().type() == QTextLength::PercentageLength && sum > 0) {
            for (QTextLength &l : w)
                l = QTextLength(l.type(), l.rawValue() * 100 / sum);
            f.setColumnWidthConstraints(w);
            t->setFormat(f);
        }
        m_cursor.setPosition(t->cellAt(r, qMin(c, t->columns() - 1)).firstPosition());
    } else if (is("merge")) {
        if (m_cursor.hasComplexSelection()) {
            t->mergeCells(r, c, rs, cs);
            m_cursor.setPosition(t->cellAt(r, c).firstPosition());
        }
    } else if (is("split")) {
        const QTextTableCell cell = t->cellAt(r, c);
        const int nr = cell.rowSpan(), nc = cell.columnSpan();
        if (nr > 1 || nc > 1) {
            t->splitCell(r, c, 1, 1);
            for (int i = r; i < r + nr; ++i)
                for (int j = c; j < c + nc; ++j)
                    if (i != r || j != c)
                        dressLike(t->cellAt(i, j), t->cellAt(r, c));
        }
    } else if (is("tableLook")) {
        dressTable(t, v.toString());
    } else if (is("headers")) {
        QTextTableFormat f = t->format();
        f.setHeaderRowCount(f.headerRowCount() ? 0 : 1);
        t->setFormat(f);
    } else if (is("cellColor")) {
        cells([&](QTextTableCellFormat &f) { if (v.toString().isEmpty()) f.clearBackground(); else f.setBackground(QColor(v.toString())); });
    } else if (is("cellBorder")) {
        cells([&](QTextTableCellFormat &f) { f.setBorder(qBound(0.0, v.toDouble(), 12.0)); f.setBorderStyle(QTextFrameFormat::BorderStyle_Solid); });
    } else if (is("cellAlign")) {
        cells([&](QTextTableCellFormat &f) {
            f.setVerticalAlignment(v == QLatin1String("middle") ? QTextCharFormat::AlignMiddle : v == QLatin1String("bottom") ? QTextCharFormat::AlignBottom : QTextCharFormat::AlignTop);
        });
    } else if (is("equal")) {
        QTextTableFormat f = t->format();
        f.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        f.setColumnWidthConstraints(QVector<QTextLength>(t->columns(), QTextLength(QTextLength::PercentageLength, 100.0 / t->columns())));
        t->setFormat(f);
    } else if (is("selectRow") || is("selectColumn") || is("selectTable")) {
        const bool col = is("selectColumn"), all = is("selectTable");
        m_cursor.setPosition(t->cellAt(col || all ? 0 : r, col ? c : 0).firstPosition());
        m_cursor.setPosition(t->cellAt(col || all ? t->rows() - 1 : r, col ? c : t->columns() - 1).lastPosition(), QTextCursor::KeepAnchor);
    }
    m_cursor.endEditBlock();
    settle(true);
}

/** Move the edge between two columns; `points` is how far to the right. */
void Paper::setColumn(QTextTable *t, int edge, qreal points)
{
    const TableBox *tb = PaperModel::layoutOf(t->document())->tableBox(t);
    if (!tb || edge < 1 || edge >= tb->cols.size())
        return;
    QVector<qreal> w;
    for (int i = 0; i + 1 < tb->cols.size(); ++i)
        w << (tb->cols[i + 1] - tb->cols[i]) / TWIP;
    const bool last = edge == w.size();
    points = qBound(20 - w[edge - 1], points, last ? 2000.0 : w[edge] - 20);
    w[edge - 1] += points;
    if (!last)
        w[edge] -= points;
    QTextTableFormat f = t->format();
    qreal sum = 0;
    for (qreal x : std::as_const(w))
        sum += x;
    const bool share = f.width().type() == QTextLength::PercentageLength && !last;
    QVector<QTextLength> to;
    for (qreal x : std::as_const(w))
        to << (share ? QTextLength(QTextLength::PercentageLength, x / sum * 100) : QTextLength(QTextLength::FixedLength, x));
    f.setColumnWidthConstraints(to);
    if (!share)
        f.setWidth(QTextLength(QTextLength::FixedLength, sum));
    t->setFormat(f);
    settle(true);
}

// ── pictures ───────────────────────────────────────────────────

static QString putPicture(Paper *p, const QByteArray &bytes)
{
    PaperModel *m = p->model();
    const QString name = m->addMedia(bytes);
    const Media *pic = m->media(name);
    if (!pic || pic->size.isEmpty())
        return QStringLiteral("That is not a picture that can be shown here");
    qreal w = pic->size.width() * 0.75, h = pic->size.height() * 0.75;
    const qreal most = p->sheet().value(QStringLiteral("bodyWidth")).toDouble();
    if (w > most)
        h *= most / w, w = most;
    if (h > 560)
        w *= 560 / h, h = 560;
    QTextCursor c = p->cursor();
    QTextImageFormat f;
    f.merge(plainOf(c.charFormat()));
    f.setObjectType(QTextFormat::ImageObject);
    f.setName(name);
    f.setWidth(w);
    f.setHeight(h);
    c.insertImage(f);
    p->setCursor(c);
    return {};
}

QString Paper::insertPicture(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return f.errorString();
    if (f.size() > 100 << 20)
        return QStringLiteral("The picture is too large");
    const QString why = putPicture(this, f.readAll());
    settle(true);
    return why;
}

void Paper::sizePicture(int pos, qreal width, qreal height)
{
    QTextCursor c(m_cursor.document());
    c.setPosition(pos);
    c.setPosition(pos + 1, QTextCursor::KeepAnchor);
    QTextImageFormat f = c.charFormat().toImageFormat();
    if (!f.isValid())
        return;
    f.setWidth(qBound(6.0, width, 2000.0));
    f.setHeight(qBound(6.0, height, 2000.0));
    c.setCharFormat(f);
    m_cursor = c;
    settle(true);
}

// ── the clipboard ──────────────────────────────────────────────

QMimeData *Paper::selectionMime() const
{
    if (!m_cursor.hasSelection())
        return nullptr;
    PaperModel part;
    part.doc()->setUndoRedoEnabled(false);
    part.s = m_model->s;
    part.s.sections = {m_model->s.sections.first()};
    for (int i = 0; i < 3; ++i)
        part.s.sections[0].header[i] = part.s.sections[0].footer[i] = 0;
    QTextCursor c(part.doc());
    c.setBlockFormat(m_model->blockOf(QStringLiteral("Normal")));
    c.insertFragment(QTextDocumentFragment(m_cursor));
    for (QTextBlock b = part.doc()->begin(); b.isValid(); b = b.next()) {
        QVector<QTextCharFormat> all;
        eachRun(b, [&](int, int, const QTextCharFormat &f) { all << f; });
        for (const QTextCharFormat &f : std::as_const(all)) {
            if (f.isImageFormat())
                if (const Media *m = m_model->media(f.toImageFormat().name()))
                    part.addMedia(m->bytes, f.toImageFormat().name());
            if (f.objectType() == Prop::NoteObject)
                if (QTextDocument *n = m_model->sub(f.intProperty(Prop::Note))) {
                    part.addSub(f.intProperty(Prop::Note));
                    QTextCursor k(part.sub(f.intProperty(Prop::Note)));
                    k.insertFragment(QTextDocumentFragment(n));
                }
        }
        if (b.blockFormat().hasProperty(Prop::SectionStart)) {
            QTextBlockFormat f = b.blockFormat();
            f.clearProperty(Prop::SectionStart);
            QTextCursor k(b);
            k.setBlockFormat(f);
        }
    }
    // Part of one paragraph is only letters; whole ones bring their style.
    const QTextBlock first = m_cursor.document()->findBlock(m_cursor.selectionStart());
    if (m_cursor.selectionEnd() >= first.position() + first.length() || !m_cursor.hasSelection()) {
        QTextCursor k(part.doc()->begin());
        if (!part.doc()->begin().blockFormat().boolProperty(Prop::Hidden))
            k.setBlockFormat(follows(first.blockFormat()));
    }
    auto *m = new QMimeData;
    QString why;
    m->setData(QLatin1String(OWN_MIME), writeDocx(&part, &why));
    m->setHtml(toHtml(&part, false));
    QString plain = toPlain(&part);
    if (plain.endsWith(u'\n'))
        plain.chop(1);
    m->setText(plain);
    return m;
}

void Paper::copy(bool cut)
{
    if (QMimeData *m = selectionMime()) {
        QGuiApplication::clipboard()->setMimeData(m);
        if (cut)
            erase(true, false);
    }
}

bool Paper::canPaste() const
{
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    return m && (m->hasText() || m->hasHtml() || m->hasImage() || m->hasUrls() || m->hasFormat(QLatin1String(OWN_MIME)));
}

void Paper::paste(bool plain)
{
    if (const QMimeData *m = QGuiApplication::clipboard()->mimeData())
        insertMime(m, plain);
}

bool Paper::insertMime(const QMimeData *m, bool plain)
{
    if (!plain && m->hasFormat(QLatin1String(OWN_MIME))) {
        QTemporaryFile f;
        PaperModel in;
        in.doc()->setUndoRedoEnabled(false);
        QStringList losses;
        if (f.open() && f.write(m->data(QLatin1String(OWN_MIME))) > 0 && f.flush() && readDocx(&in, f.fileName(), &losses).isEmpty()) {
            take(in);
            return true;
        }
    }
    if (m->hasUrls()) {
        bool any = false;
        for (const QUrl &u : m->urls())
            if (u.isLocalFile() && !QImageReader::imageFormat(u.toLocalFile()).isEmpty())
                any = insertPicture(u.toLocalFile()).isEmpty() || any;
        if (any)
            return true;
    }
    if (!plain && m->hasImage() && !m->hasHtml()) {
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(m->imageData()).save(&b, "PNG");
        const bool good = !png.isEmpty() && putPicture(this, png).isEmpty();
        settle(good);
        return good;
    }
    if (!plain && m->hasHtml()) {
        PaperModel in;
        in.doc()->setUndoRedoEnabled(false);
        takeHtml(&in, m->html());
        take(in);
        return true;
    }
    if (!m->hasText())
        return false;
    QString t = m->text();
    t.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n').remove(QChar(0));
    m_cursor.beginEditBlock();
    if (m_cursor.hasSelection())
        m_cursor.removeSelectedText();
    const QTextCharFormat f = plainOf(PaperModel::lettersAt(m_cursor).isImageFormat() ? PaperModel::markOf(m_cursor.block()) : PaperModel::lettersAt(m_cursor));
    const QTextBlockFormat b = follows(m_cursor.blockFormat());
    bool first = true;
    for (const QString &line : t.split(u'\n')) {
        if (!first)
            m_cursor.insertBlock(b, f);
        m_cursor.insertText(line, f);
        first = false;
    }
    m_cursor.endEditBlock();
    settle(true);
    return true;
}

void Paper::take(PaperModel &in)
{
    m_cursor.beginEditBlock();
    if (m_cursor.hasSelection())
        m_cursor.removeSelectedText();
    QHash<int, int> lists, families, notes;
    QHash<QString, QString> pictures;
    QTextDocument *d = in.doc();
    m_model->change([&](PaperState &s) {
        for (const ParaStyle &p : std::as_const(in.s.styles))
            if (!m_model->style(p.id))
                s.styles << p;
    });
    QTextCursor k(d);
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat f = b.blockFormat();
        f.clearProperty(Prop::SectionStart);
        if (const int l = f.intProperty(Prop::List); l > 0 && in.s.lists.contains(l)) {
            if (!lists.contains(l)) {
                ListDef def = in.s.lists.value(l);
                const int family = def.family;
                def.family = families.value(family);
                m_model->change([&](PaperState &) { lists[l] = m_model->newList(def); });
                families[family] = m_model->s.lists.value(lists[l]).family;
            }
            f.setProperty(Prop::List, lists[l]);
        }
        k.setPosition(b.position());
        k.setBlockFormat(f);
        // Dressed by the styles here, not by those there.
        const QString style = PaperModel::styleOf(b);
        const QTextCharFormat from = in.lettersOf(style), to = m_model->lettersOf(style);
        redress(k, b, [&](const QTextCharFormat &o) {
            QTextCharFormat n = PaperModel::rebase(o, from, to);
            for (int p : {int(Prop::Comment), int(Prop::Added), int(Prop::Removed)})
                n.clearProperty(p);
            if (o.isImageFormat()) {
                const QString name = o.toImageFormat().name();
                if (!pictures.contains(name))
                    if (const Media *m = in.media(name))
                        pictures[name] = m_model->addMedia(m->bytes);
                n.setProperty(QTextFormat::ImageName, pictures.value(name));
            }
            if (o.objectType() == Prop::NoteObject) {
                const int id = o.intProperty(Prop::Note);
                if (!notes.contains(id)) {
                    notes[id] = m_model->addSub();
                    if (QTextDocument *n0 = in.sub(id)) {
                        QTextCursor w(m_model->sub(notes[id]));
                        w.setBlockFormat(n0->begin().blockFormat());
                        w.insertFragment(QTextDocumentFragment(n0));
                    }
                }
                n.setProperty(Prop::Note, notes[id]);
            }
            return n;
        });
    }
    const bool empty = m_cursor.block().length() == 1 && d->blockCount() > 1;
    const QTextBlockFormat first = d->begin().blockFormat();
    const int at = m_cursor.position();
    m_cursor.insertFragment(QTextDocumentFragment(d));
    if (empty) {
        QTextCursor c(m_cursor.document());
        c.setPosition(at);
        c.setBlockFormat(first);
    }
    m_cursor.endEditBlock();
    settle(true);
}

// ── looking for something ──────────────────────────────────────

void Paper::find(const QString &what, bool matchCase, bool words)
{
    m_what = what;
    m_case = matchCase;
    m_wholeWords = words;
    m_found.clear();
    m_hit = -1;
    if (!what.isEmpty())
        for (QTextBlock b = m_model->doc()->begin(); b.isValid() && m_found.size() < 20000; b = b.next()) {
            const QString t = b.text();
            for (qsizetype i = 0; (i = t.indexOf(what, i, matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive)) >= 0; i += what.size()) {
                const bool whole = (i == 0 || !t[i - 1].isLetterOrNumber()) && (i + what.size() >= t.size() || !t[i + what.size()].isLetterOrNumber());
                if (words && !whole)
                    continue;
                m_found << qMakePair(b.position() + int(i), int(what.size()));
            }
        }
    for (int i = 0; i < m_found.size(); ++i)
        if (m_found[i].first == m_cursor.selectionStart() && m_found[i].first + m_found[i].second == m_cursor.selectionEnd() && !m_area)
            m_hit = i;
    emit foundChanged();
    emit repaint();
}

void Paper::seek(bool back)
{
    if (m_found.isEmpty())
        return;
    enter(0, 0);
    const int at = back ? m_cursor.selectionStart() : m_cursor.selectionEnd();
    int to = back ? int(m_found.size()) - 1 : 0;
    if (back) {
        for (int i = int(m_found.size()) - 1; i >= 0; --i)
            if (m_found[i].first < at) {
                to = i;
                break;
            }
    } else {
        for (int i = 0; i < m_found.size(); ++i)
            if (m_found[i].first >= at) {
                to = i;
                break;
            }
    }
    m_hit = to;
    m_cursor.setPosition(m_found[to].first);
    m_cursor.setPosition(m_found[to].first + m_found[to].second, QTextCursor::KeepAnchor);
    emit foundChanged();
    settle(false);
}

void Paper::replaceOne(const QString &with)
{
    if (m_hit >= 0 && m_hit < m_found.size() && m_cursor.selectionStart() == m_found[m_hit].first && !m_area) {
        QTextCursor c = m_cursor;
        c.setPosition(m_cursor.selectionStart() + 1);
        m_cursor.insertText(with, c.charFormat());
        find(m_what, m_case, m_wholeWords);
    }
    seek(false);
}

int Paper::replaceAll(const QString &with)
{
    const int n = int(m_found.size());
    if (!n)
        return 0;
    QTextCursor c(m_model->doc());
    c.beginEditBlock();
    for (int i = n - 1; i >= 0; --i) {
        c.setPosition(m_found[i].first + 1);
        const QTextCharFormat f = c.charFormat();
        c.setPosition(m_found[i].first);
        c.setPosition(m_found[i].first + m_found[i].second, QTextCursor::KeepAnchor);
        c.insertText(with, f);
    }
    c.endEditBlock();
    find(m_what, m_case, m_wholeWords);
    settle(true);
    return n;
}

// ── counting ───────────────────────────────────────────────────

static int wordsIn(QStringView t)
{
    int n = 0;
    bool in = false;
    for (QChar c : t) {
        const bool letter = c.isLetterOrNumber() || c == u'\'' || c == u'\u2019' || c == u'-';
        n += letter && !in;
        in = letter;
    }
    return n;
}

void Paper::count()
{
    int words = 0, letters = 0, changes = 0;
    QVariantList outline;
    QMap<int, QString> about;
    for (QTextBlock b = m_model->doc()->begin(); b.isValid(); b = b.next()) {
        const QString t = b.text();
        words += wordsIn(t);
        letters += int(t.size());
        if (const int lvl = m_model->outlineOf(b); lvl >= 0 && !t.trimmed().isEmpty()) {
            const QString label = m_model->layout()->box(b)->label;
            outline << QVariantMap{{QStringLiteral("t"), (label.isEmpty() ? QString() : label + u' ') + t.simplified()},
                                   {QStringLiteral("level"), lvl}, {QStringLiteral("pos"), b.position()}};
        }
        if (!m_model->s.remarks.isEmpty() || !m_model->s.changes.isEmpty())
            eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
                changes += f.hasProperty(Prop::Added) || f.hasProperty(Prop::Removed);
                if (f.hasProperty(Prop::Comment))
                    about[f.intProperty(Prop::Comment)] += t.mid(at - b.position(), n);
            });
    }
    QVariantList remarks;
    for (auto it = about.cbegin(); it != about.cend(); ++it) {
        const Remark r = m_model->s.remarks.value(it.key());
        remarks << QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("author"), r.author}, {QStringLiteral("text"), r.text},
                               {QStringLiteral("about"), it.value().left(80)}};
    }
    m_outline = outline;
    m_remarks = remarks;
    m_changes = changes;
    m_counts = {{QStringLiteral("words"), words}, {QStringLiteral("letters"), letters}, {QStringLiteral("pages"), m_model->layout()->pageCount()}};
    emit countsChanged();
    if (!m_what.isEmpty()) {
        const int was = int(m_found.size());
        find(m_what, m_case, m_wholeWords);
        if (was != m_found.size())
            emit foundChanged();
    }
}

QStringList Paper::fonts() const
{
    static const QStringList all = [] {
        QStringList out;
        for (const QString &f : QFontDatabase::families())
            if (!QFontDatabase::isPrivateFamily(f))
                out << f;
        return out;
    }();
    return all;
}
