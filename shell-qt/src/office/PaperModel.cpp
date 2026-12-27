#include "PaperModel.h"

#include "PaperLayout.h"

#include <QBuffer>
#include <QImageReader>
#include <QTextBlock>
#include <QTextFragment>

BoxLine boxLine(const QTextFormat &f, int prop)
{
    const QStringList p = f.stringProperty(prop).split(u' ');
    BoxLine b;
    if (p.size() < 3)
        return b;
    b.width = qBound(0.0, p[0].toDouble(), 30.0);
    b.space = qBound(0.0, p[1].toDouble(), 60.0);
    b.color = p[2] == QLatin1String("auto") ? QColor() : QColor(u'#' + p[2]);
    b.kind = p.value(3, QStringLiteral("single"));
    return b;
}

QString boxText(const BoxLine &b)
{
    return QStringLiteral("%1 %2 %3 %4").arg(b.width).arg(b.space)
        .arg(b.color.isValid() ? b.color.name().mid(1) : QStringLiteral("auto"), b.kind.isEmpty() ? QStringLiteral("single") : b.kind);
}

void eachRun(const QTextBlock &b, const std::function<void(int, int, const QTextCharFormat &)> &f)
{
    for (auto it = b.begin(); !it.atEnd(); ++it) {
        const QTextFragment t = it.fragment();
        if (t.isValid())
            f(t.position(), t.length(), t.charFormat());
    }
}

// ── undo ───────────────────────────────────────────────────────

/** What is not letters goes on the same stack as what is. */
class StateUndo : public QAbstractUndoItem
{
public:
    StateUndo(PaperModel *m, const PaperState &was, const PaperState &is) : model(m), before(was), after(is) {}
    void undo() override { put(before); }
    void redo() override { put(after); }

private:
    void put(const PaperState &to)
    {
        model->s = to;
        // Not from in here: the document is in the middle of undoing.
        QMetaObject::invokeMethod(model, &PaperModel::stateChanged, Qt::QueuedConnection);
    }
    PaperModel *model;
    PaperState before, after;
};

/** One step in a text beside the text is one step of the whole. */
class SubUndo : public QAbstractUndoItem
{
public:
    SubUndo(QTextDocument *d, bool *busy) : doc(d), undoing(busy) {}
    void undo() override { go(&QTextDocument::undo); }
    void redo() override { go(&QTextDocument::redo); }

private:
    void go(void (QTextDocument::*step)())
    {
        *undoing = true;
        (doc->*step)();
        *undoing = false;
    }
    QTextDocument *doc;
    bool *undoing;
};

PaperModel::PaperModel(QObject *parent) : QObject(parent)
{
    m_doc = new QTextDocument(this);
    prepare(m_doc);
    plainStyles();
}

PaperModel::~PaperModel() = default;

void PaperModel::prepare(QTextDocument *d)
{
    d->setUseDesignMetrics(true);
    d->setDocumentLayout(new PaperLayout(d, this));
}

PaperLayout *PaperModel::layout() const { return layoutOf(m_doc); }
PaperLayout *PaperModel::layoutOf(const QTextDocument *d) { return static_cast<PaperLayout *>(d->documentLayout()); }

int PaperModel::addSub(int id)
{
    if (id <= 0)
        id = m_nextSub;
    m_nextSub = qMax(m_nextSub, id + 1);
    if (m_subs.contains(id))
        return id;
    auto *d = new QTextDocument(this);
    m_subs.insert(id, d);
    prepare(d);
    connect(d, &QTextDocument::undoCommandAdded, this, [this, d] {
        if (!m_undoing && m_doc->isUndoRedoEnabled())
            m_doc->appendUndoItem(new SubUndo(d, &m_undoing));
    });
    connect(d, &QTextDocument::contentsChanged, this, &PaperModel::subChanged);
    return id;
}

void PaperModel::change(const std::function<void(PaperState &)> &how)
{
    const PaperState was = s;
    how(s);
    if (m_doc->isUndoRedoEnabled())
        m_doc->appendUndoItem(new StateUndo(this, was, s));
    emit stateChanged();
}

void PaperModel::clear()
{
    // First the steps, which point at the texts beside the text.
    m_doc->setUndoRedoEnabled(false);
    m_doc->clear();
    qDeleteAll(m_subs);
    m_subs.clear();
    m_media.clear();
    m_nextSub = m_nextMedia = 1;
    s = PaperState();
    plainStyles();
}

// ── styles ─────────────────────────────────────────────────────

QTextBlockFormat PaperModel::baseBlock()
{
    QTextBlockFormat b;
    b.setAlignment(Qt::AlignLeft);
    b.setTopMargin(0);
    b.setBottomMargin(0);
    b.setLeftMargin(0);
    b.setRightMargin(0);
    b.setTextIndent(0);
    b.setLineHeight(100, QTextBlockFormat::ProportionalHeight);
    return b;
}

QTextCharFormat PaperModel::baseLetters()
{
    QTextCharFormat c;
    c.setFontFamilies({QStringLiteral("Inter")});
    c.setFontPointSize(10.5);
    c.setFontWeight(QFont::Normal);
    c.setFontItalic(false);
    return c;
}

/** The styles a new document has. */
void PaperModel::plainStyles()
{
    s.styles.clear();
    const auto add = [this](const char *id, const char *name, const char *based, const char *next, int outline = -1) -> ParaStyle & {
        ParaStyle p;
        p.id = QLatin1String(id);
        p.name = QLatin1String(name);
        p.based = QLatin1String(based);
        p.next = QLatin1String(next);
        p.outline = outline;
        p.block.setProperty(Prop::Style, p.id);
        s.styles << p;
        return s.styles.last();
    };
    const auto space = [](ParaStyle &p, qreal before, qreal after, qreal line) {
        p.block.setTopMargin(before);
        p.block.setBottomMargin(after);
        p.block.setLineHeight(line, QTextBlockFormat::ProportionalHeight);
    };
    const auto type = [](ParaStyle &p, qreal size, int weight, qreal spacing = 0) {
        p.letters.setFontPointSize(size);
        p.letters.setFontWeight(weight);
        if (spacing != 0) {
            p.letters.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            p.letters.setFontLetterSpacing(spacing);
        }
    };
    {
        ParaStyle &p = add("Normal", "Body", "", "Normal");
        p.block.merge(baseBlock());
        p.letters.merge(baseLetters());
        space(p, 0, 7, 118);
    }
    {
        ParaStyle &p = add("Title", "Title", "Normal", "Normal");
        space(p, 0, 14, 100);
        type(p, 28, QFont::Bold, -0.4);
        p.block.setProperty(Prop::KeepNext, true);
    }
    const struct { const char *id, *name; qreal size, before, after; } heads[] = {
        {"Heading1", "Heading 1", 18, 22, 8}, {"Heading2", "Heading 2", 13.5, 16, 6}, {"Heading3", "Heading 3", 11, 12, 4}};
    for (int i = 0; i < 3; ++i) {
        ParaStyle &p = add(heads[i].id, heads[i].name, "Normal", "Normal", i);
        space(p, heads[i].before, heads[i].after, 105);
        type(p, heads[i].size, QFont::Bold, i ? 0 : -0.2);
        p.block.setProperty(Prop::KeepNext, true);
        p.block.setProperty(Prop::KeepLines, true);
    }
    {
        ParaStyle &p = add("Quote", "Quote", "Normal", "Normal");
        space(p, 6, 12, 122);
        p.letters.setFontItalic(true);
        p.letters.setForeground(QColor(0x40, 0x40, 0x40));
        p.block.setLeftMargin(16);
        p.block.setRightMargin(16);
        p.block.setProperty(Prop::BoxLeft, QStringLiteral("2 12 111111 single"));
    }
    {
        ParaStyle &p = add("Code", "Code", "Normal", "Code");
        space(p, 0, 0, 120);
        p.letters.setFontFamilies({QStringLiteral("JetBrains Mono")});
        p.letters.setFontPointSize(8.5);
        p.block.setLeftMargin(8);
        p.block.setRightMargin(8);
        p.block.setBackground(QColor(0xf4, 0xf4, 0xf4));
        for (int side : {Prop::BoxTop, Prop::BoxRight, Prop::BoxBottom, Prop::BoxLeft})
            p.block.setProperty(side, QStringLiteral("0.5 7 e2e2e2 single"));
    }
    {
        ParaStyle &p = add("Caption", "Caption", "Normal", "Normal");
        space(p, 4, 12, 110);
        type(p, 8.5, QFont::Normal);
        p.letters.setForeground(QColor(0x59, 0x59, 0x59));
    }
    for (int i = 0; i < 3; ++i) {
        const QByteArray id = "TOC" + QByteArray::number(i + 1), name = "Contents " + QByteArray::number(i + 1);
        ParaStyle &p = add(id.constData(), name.constData(), "Normal", "Normal");
        space(p, i ? 0 : 6, 3, 110);
        type(p, i ? 10 : 10.5, i ? QFont::Normal : QFont::Medium);
        p.block.setLeftMargin(i * 14);
    }
    {
        ParaStyle &p = add("Header", "Header and footer", "Normal", "Header");
        space(p, 0, 0, 110);
        type(p, 8, QFont::Normal);
        p.letters.setForeground(QColor(0x6a, 0x6a, 0x6a));
    }
    {
        ParaStyle &p = add("FootnoteText", "Footnote", "Normal", "FootnoteText");
        space(p, 0, 2, 110);
        type(p, 8.5, QFont::Normal);
    }
}

const ParaStyle *PaperModel::style(const QString &id) const
{
    for (const ParaStyle &p : s.styles)
        if (p.id == id)
            return &p;
    return nullptr;
}
ParaStyle *PaperModel::style(const QString &id) { return const_cast<ParaStyle *>(std::as_const(*this).style(id)); }

QTextBlockFormat PaperModel::blockOf(const QString &id) const
{
    QList<const ParaStyle *> chain;
    for (const ParaStyle *p = style(id); p && chain.size() < 20 && !chain.contains(p); p = style(p->based))
        chain.prepend(p);
    QTextBlockFormat f = baseBlock();
    for (const ParaStyle *p : chain)
        f.merge(p->block);
    f.setProperty(Prop::Style, id);
    return f;
}

QTextCharFormat PaperModel::lettersOf(const QString &id) const
{
    QList<const ParaStyle *> chain;
    for (const ParaStyle *p = style(id); p && chain.size() < 20 && !chain.contains(p); p = style(p->based))
        chain.prepend(p);
    QTextCharFormat f = baseLetters();
    for (const ParaStyle *p : chain)
        f.merge(p->letters);
    return f;
}

QString PaperModel::styleOf(const QTextBlock &b)
{
    const QString id = b.blockFormat().stringProperty(Prop::Style);
    return id.isEmpty() ? QStringLiteral("Normal") : id;
}

int PaperModel::outlineOf(const QTextBlock &b) const
{
    const ParaStyle *p = style(styleOf(b));
    return p ? p->outline : -1;
}

QTextFormat PaperModel::difference(const QTextFormat &f, const QTextFormat &base)
{
    QTextFormat out(f.type());
    const auto all = f.properties();
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (base.property(it.key()) != it.value())
            out.setProperty(it.key(), it.value());
    return out;
}

QTextCharFormat PaperModel::rebase(const QTextCharFormat &f, const QTextCharFormat &from, const QTextCharFormat &to)
{
    QTextCharFormat out = to;
    out.merge(difference(f, from));
    return out;
}

QTextBlockFormat PaperModel::rebase(const QTextBlockFormat &f, const QTextBlockFormat &from, const QTextBlockFormat &to)
{
    QTextBlockFormat out = to;
    out.merge(difference(f, from));
    out.setProperty(Prop::Style, to.property(Prop::Style));
    return out;
}

static bool ofCell(int prop)
{
    return (prop >= QTextFormat::TableCellRowSpan && prop <= QTextFormat::TableCellRightBorderBrush) || prop == QTextFormat::BackgroundBrush
        || prop == QTextFormat::TextVerticalAlignment || prop == Prop::RowHeight || prop == Prop::RowWhole || prop == QTextFormat::ObjectIndex;
}

static QTextCharFormat without(QTextCharFormat f)
{
    if (f.objectIndex() == -1)
        return f;
    const auto all = f.properties();
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (ofCell(it.key()))
            f.clearProperty(it.key());
    return f;
}

QTextCharFormat PaperModel::markOf(const QTextBlock &b) { return without(b.charFormat()); }
QTextCharFormat PaperModel::lettersAt(const QTextCursor &c) { return without(c.charFormat()); }

void PaperModel::setMark(QTextCursor &c, const QTextCharFormat &f)
{
    const QTextCharFormat was = c.blockCharFormat();
    if (was.objectIndex() == -1)
        return c.setBlockCharFormat(f);
    QTextCharFormat n = f;
    n.clearBackground();
    n.clearProperty(QTextFormat::TextVerticalAlignment);
    const auto all = was.properties();
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (ofCell(it.key()))
            n.setProperty(it.key(), it.value());
    c.setBlockCharFormat(n);
}

// ── lists ──────────────────────────────────────────────────────

int PaperModel::newList(const ListDef &d)
{
    ListDef e = d;
    const int id = (s.lists.isEmpty() ? 0 : s.lists.lastKey()) + 1;
    if (e.family <= 0)
        for (const ListDef &o : std::as_const(s.lists))
            e.family = qMax(e.family, o.family + 1);
    e.family = qMax(1, e.family);
    s.lists.insert(id, e);
    return id;
}

ListDef PaperModel::bulletList()
{
    ListDef d;
    static const char16_t dots[] = {u'\u2022', u'\u25e6', u'\u25aa'};
    for (int i = 0; i < 9; ++i) {
        d.levels[i].kind = QStringLiteral("bullet");
        d.levels[i].text = QChar(dots[i % 3]);
        d.levels[i].left = 18 * (i + 1);
        d.levels[i].hang = 14;
    }
    return d;
}

ListDef PaperModel::numberList()
{
    ListDef d;
    static const char *kinds[] = {"decimal", "lowerLetter", "lowerRoman"};
    for (int i = 0; i < 9; ++i) {
        d.levels[i].kind = QLatin1String(kinds[i % 3]);
        d.levels[i].text = QStringLiteral("%%1.").arg(i + 1);
        d.levels[i].left = 22 * (i + 1);
        d.levels[i].hang = 20;
    }
    return d;
}

QString PaperModel::numeral(int n, const QString &kind)
{
    if (kind == QLatin1String("none") || kind == QLatin1String("bullet"))
        return {};
    if (kind.endsWith(QLatin1String("Letter")) && n > 0) {
        // a..z, then aa..zz
        const QString t(qMin(60, (n - 1) / 26 + 1), QChar(u'a' + (n - 1) % 26));
        return kind.startsWith(u'u') ? t.toUpper() : t;
    }
    if (kind.endsWith(QLatin1String("Roman")) && n > 0 && n < 4000) {
        static const struct { int v; const char *t; } R[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"},
            {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
        QString t;
        for (const auto &r : R)
            for (; n >= r.v; n -= r.v)
                t += QLatin1String(r.t);
        return kind.startsWith(u'u') ? t.toUpper() : t;
    }
    if (kind == QLatin1String("decimalZero") && n >= 0 && n < 10)
        return u'0' + QString::number(n);
    return QString::number(n);
}

// ── pictures ───────────────────────────────────────────────────

static constexpr qint64 MOST_DOTS = 80 * 1000 * 1000;

QString PaperModel::addMedia(const QByteArray &bytes, QString name)
{
    for (auto it = m_media.cbegin(); it != m_media.cend() && name.isEmpty(); ++it)
        if (it->bytes == bytes)
            return it.key();
    QBuffer b;
    b.setData(bytes);
    QImageReader r(&b);
    r.setAutoTransform(true);
    // Drawings that can point to other files are not opened, only kept.
    static const QList<QByteArray> kinds{"png", "jpeg", "gif", "bmp", "webp", "tiff"};
    const QByteArray kind = r.format();
    Media m;
    m.bytes = bytes;
    if (kinds.contains(kind)) {
        m.size = r.size();
        if (m.size.isValid() && r.transformation() & QImageIOHandler::TransformationRotate90)
            m.size.transpose();
        if (qint64(m.size.width()) * m.size.height() > MOST_DOTS)
            m.size = QSize();
    }
    if (name.isEmpty()) {
        const QString end = kind == "jpeg" ? QStringLiteral("jpg") : kind.isEmpty() ? QStringLiteral("bin") : QString::fromLatin1(kind);
        do
            name = QStringLiteral("image%1.%2").arg(m_nextMedia++).arg(end);
        while (m_media.contains(name));
    }
    m_media.insert(name, m);
    return name;
}

const Media *PaperModel::media(const QString &name) const
{
    const auto it = m_media.constFind(name);
    return it == m_media.constEnd() ? nullptr : &*it;
}

QImage PaperModel::picture(const QString &name) const
{
    const Media *m = media(name);
    if (!m || m->size.isEmpty())
        return {};
    if (m->image.isNull()) {
        QBuffer b;
        b.setData(m->bytes);
        QImageReader r(&b);
        r.setAutoTransform(true);
        QImage i = r.read();
        if (i.isNull())
            const_cast<Media *>(m)->size = QSize();
        const_cast<Media *>(m)->image = i;
    }
    return m->image;
}

QImage PaperModel::pictured(const QString &name, const QSize &dots)
{
    const QImage whole = picture(name);
    if (whole.isNull() || dots.isEmpty() || dots.width() >= whole.width() || dots.height() >= whole.height())
        return whole;
    Media &m = m_media[name];
    if (m.fitted.size() != dots)
        m.fitted = whole.scaled(dots, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return m.fitted;
}
