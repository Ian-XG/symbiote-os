#include "Notes.h"

#include "../apps/Drafts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

static constexpr QChar OPEN(0x25A1), DONE(0x25A0), DOT(0x2022);
static constexpr qint64 MOST = 2 << 20;
static QString s(const char *t) { return QString::fromUtf8(t); }

/* The first line is the title; done things step back. */
class NoteInk : public QSyntaxHighlighter
{
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    QColor full = Qt::black, quiet = Qt::gray;
    void highlightBlock(const QString &text) override
    {
        QTextCharFormat f;
        f.setForeground(full);
        const auto big = [&f](int px) { f.setProperty(QTextFormat::FontPixelSize, px); f.setFontWeight(QFont::Medium); };
        const QString t = text.trimmed();
        if (currentBlock().blockNumber() == 0) {
            big(24);
        } else if (t.startsWith(QLatin1String("# ")) || t.startsWith(QLatin1String("## "))) {
            big(17);
            setFormat(0, int(text.size()), f);
            QTextCharFormat hash = f;
            hash.setForeground(quiet);
            setFormat(0, int(text.indexOf(u' ')), hash);
            return;
        } else if (t.startsWith(DONE)) {
            const int at = int(text.indexOf(DONE));
            setFormat(at, 1, f);
            f.setForeground(quiet);
            f.setFontStrikeOut(true);
            setFormat(at + 2, int(text.size()) - at - 2, f);
            return;
        }
        setFormat(0, int(text.size()), f);
    }
};

static QSettings keeps() { return QSettings(QDir::homePath() + s("/.config/symbiote/notes.conf"), QSettings::IniFormat); }

Notes::Notes(QObject *parent) : QObject(parent)
{
    m_folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + s("/Notes");
    m_pins = keeps().value(s("pinned")).toStringList();
    m_later.setSingleShot(true);
    m_later.setInterval(600);
    connect(&m_later, &QTimer::timeout, this, &Notes::save);
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &Notes::look);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    Drafts::endings().insert(this, [this] { save(); });
    look();
}

Notes::~Notes()
{
    Drafts::endings().remove(this);
    // The page is gone by now if the window was closed: QML saved it first.
}

QString Notes::path(const QString &name) const { return m_folder + u'/' + name; }

void Notes::setTarget(QQuickTextDocument *t)
{
    if (t == m_target)
        return;
    m_target = t;
    if (QTextDocument *d = page()) {
        m_ink = new NoteInk(d);
        /* Colouring it says so as well, and a square that is filled is as long
           as one that is not: what was written is told by the words, in save(). */
        connect(d, &QTextDocument::contentsChange, this, [this] {
            if (m_filling)
                return;
            m_dirty = true;
            m_later.start();
        });
    }
    emit targetChanged();
}

void Notes::ink(const QColor &full, const QColor &quiet)
{
    if (!m_ink)
        return;
    m_ink->full = full;
    m_ink->quiet = quiet;
    m_ink->rehighlight();
}

QString Notes::fromDisk(const QString &text)
{
    static const QRegularExpression todo(s("^([ \\t]*)[-*] \\[([ xX])\\] ?"), QRegularExpression::MultilineOption);
    static const QRegularExpression item(s("^([ \\t]*)[-*] "), QRegularExpression::MultilineOption);
    QString out = text;
    out.replace(s("\r\n"), s("\n"));
    QString done;
    qsizetype last = 0;
    for (auto i = todo.globalMatch(out); i.hasNext();) {
        const auto m = i.next();
        done += out.mid(last, m.capturedStart() - last) + m.captured(1) + (m.captured(2) == QLatin1String(" ") ? OPEN : DONE) + u' ';
        last = m.capturedEnd();
    }
    done += out.mid(last);
    return done.replace(item, s("\\1") + DOT + u' ');
}

QString Notes::toDisk(const QString &text)
{
    static const QRegularExpression sign(s("^([ \\t]*)([\u25A1\u25A0\u2022]) ?"), QRegularExpression::MultilineOption);
    QString out;
    qsizetype last = 0;
    for (auto i = sign.globalMatch(text); i.hasNext();) {
        const auto m = i.next();
        const QChar c = m.captured(2).front();
        out += text.mid(last, m.capturedStart() - last) + m.captured(1) + (c == OPEN ? s("- [ ] ") : c == DONE ? s("- [x] ") : s("- "));
        last = m.capturedEnd();
    }
    out += text.mid(last);
    return out.isEmpty() || out.endsWith(u'\n') ? out : out + u'\n';
}

/** The first line with something in it, without its signs. */
static QString firstLine(const QString &text, qsizetype *end = nullptr)
{
    static const QRegularExpression signs(s("^[#\u25A1\u25A0\u2022\\s]+"));
    for (qsizetype at = 0; at < text.size();) {
        qsizetype nl = text.indexOf(u'\n', at);
        if (nl < 0) nl = text.size();
        const QString line = text.mid(at, nl - at).remove(signs).trimmed();
        if (!line.isEmpty()) {
            if (end) *end = nl;
            return line;
        }
        at = nl + 1;
    }
    if (end) *end = text.size();
    return {};
}

QString Notes::nameFor(const QString &text)
{
    static const QRegularExpression no(s("[\\x00-\\x1f/\\\\:*?\"<>|]+"));
    QString n = firstLine(text).replace(no, s(" ")).simplified().left(60).trimmed();
    static const QRegularExpression dots(s("^[. ]+"));
    n.remove(dots);
    while (n.endsWith(u'.'))
        n.chop(1);
    n = n.trimmed();
    return n.isEmpty() ? s("Note") : n;
}

QString Notes::unused(const QString &name, const QString &but) const
{
    for (int i = 1;; ++i) {
        const QString n = name + (i > 1 ? u' ' + QString::number(i) : QString()) + s(".md");
        if (n == but || !QFileInfo::exists(path(n)))
            return n;
    }
}

/** What is in the folder. Only what is new is read again. */
void Notes::look()
{
    if (!m_watch.directories().contains(m_folder) && QFileInfo(m_folder).isDir())
        m_watch.addPath(m_folder);
    QHash<QString, Note> now;
    for (const QFileInfo &f : QDir(m_folder).entryInfoList({s("*.md"), s("*.txt")}, QDir::Files)) {
        if (f.size() > MOST)
            continue;
        const qint64 when = f.lastModified().toMSecsSinceEpoch();
        const auto was = m_all.constFind(f.fileName());
        if (was != m_all.cend() && was->when == when && was->size == f.size()) {
            now.insert(f.fileName(), *was);
            continue;
        }
        QFile in(f.filePath());
        if (!in.open(QIODevice::ReadOnly))
            continue;
        QStringDecoder utf8(QStringDecoder::Utf8);
        const QString text = fromDisk(utf8(in.readAll()));
        if (utf8.hasError())
            continue;
        now.insert(f.fileName(), {f.fileName(), firstLine(text), text, when, f.size()});
    }
    m_all = now;
    // Somebody else wrote the one that is open, and there is nothing of ours to lose.
    if (!m_current.isEmpty() && !m_dirty) {
        const auto it = m_all.constFind(m_current);
        if (it == m_all.cend()) {
            m_current.clear();
            put({});
            emit currentChanged();
        } else if (it->when != m_when) {
            m_when = it->when;
            put(it->text);
        }
    }
    emit changed();
}

void Notes::put(const QString &text)
{
    QTextDocument *d = page();
    if (!d)
        return;
    m_filling = true;
    d->setPlainText(text);
    // Room between the lines; the ones written later take it from these.
    QTextCursor all(d);
    all.select(QTextCursor::Document);
    QTextBlockFormat airy;
    airy.setLineHeight(138, QTextBlockFormat::ProportionalHeight);
    all.mergeBlockFormat(airy);
    m_saved = d->toPlainText();
    d->clearUndoRedoStacks();
    m_filling = false;
}

QVariantList Notes::notes() const
{
    const QStringList words = m_search.simplified().split(u' ', Qt::SkipEmptyParts);
    QList<const Note *> some;
    for (const Note &n : m_all) {
        bool has = true;
        for (const QString &w : words)
            has = has && (n.text.contains(w, Qt::CaseInsensitive) || n.name.contains(w, Qt::CaseInsensitive));
        if (has)
            some.append(&n);
    }
    std::sort(some.begin(), some.end(), [this](const Note *a, const Note *b) {
        const bool pa = m_pins.contains(a->name), pb = m_pins.contains(b->name);
        return pa != pb ? pa : a->when != b->when ? a->when > b->when : a->name < b->name;
    });
    QVariantList out;
    for (const Note *n : some) {
        qsizetype end = 0;
        firstLine(n->text, &end);
        QString line = firstLine(n->text.mid(end));
        // Of what was looked for, the line that has it.
        if (!words.isEmpty())
            for (const QString &l : n->text.mid(end).split(u'\n'))
                if (l.contains(words.first(), Qt::CaseInsensitive)) { line = l.trimmed(); break; }
        const int done = int(n->text.count(DONE)), todo = done + int(n->text.count(OPEN));
        out.append(QVariantMap{{"name", n->name}, {"title", n->title.isEmpty() ? s("Empty") : n->title.left(120)}, {"line", line.left(160)},
                               {"when", n->when}, {"pinned", m_pins.contains(n->name)}, {"todo", todo}, {"done", done}});
    }
    return out;
}

void Notes::setSearch(const QString &text)
{
    if (text == m_search)
        return;
    m_search = text;
    emit changed();
}

void Notes::save()
{
    m_later.stop();
    if (!m_dirty || !page())
        return;
    const QString text = page()->toPlainText();
    if (text == m_saved || (m_current.isEmpty() && text.trimmed().isEmpty())) {
        m_dirty = false;
        return;
    }
    QDir().mkpath(m_folder);
    const QFileInfo was(path(m_current));
    const bool others = !m_current.isEmpty() && was.exists() && was.lastModified().toMSecsSinceEpoch() != m_when;
    const QString to = m_current.isEmpty() || others ? unused(nameFor(text)) : m_current;
    QSaveFile f(path(to));
    const QByteArray bytes = toDisk(text).toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        emit said(s("This note is not saved: %1").arg(f.errorString()));
        m_later.start(5000);
        return;
    }
    m_dirty = false;
    m_saved = text;
    if (others)
        emit said(s("The file was changed by another program, so yours is a note of its own"));
    m_when = QFileInfo(path(to)).lastModified().toMSecsSinceEpoch();
    if (to != m_current) {
        m_current = to;
        emit currentChanged();
    }
    look();
}

/** A note has the name of its first line, and gets it when one is done with it. */
void Notes::rename()
{
    if (m_current.isEmpty() || !page())
        return;
    const QString text = page()->toPlainText();
    if (text.trimmed().isEmpty()) {
        QFile::remove(path(m_current));
        m_pins.removeAll(m_current);
        return;
    }
    const QString want = nameFor(text), ending = m_current.mid(m_current.lastIndexOf(u'.')), is = m_current.chopped(ending.size());
    static const QRegularExpression number(s(" \\d+$"));
    if (is == want || QString(is).remove(number) == want || ending != QLatin1String(".md"))
        return;
    const QString to = unused(want, m_current);
    if (!QFile::rename(path(m_current), path(to)))
        return;
    if (m_pins.contains(m_current)) {
        m_pins.replaceInStrings(m_current, to);
        keeps().setValue(s("pinned"), m_pins);
    }
}

bool Notes::open(const QString &name)
{
    save();
    if (m_dirty)
        return false;           // it could not be saved, and stays in sight
    rename();
    m_current.clear();
    look();
    const auto it = m_all.constFind(name);
    if (!name.isEmpty() && it == m_all.cend()) {
        emit currentChanged();
        put({});
        return false;
    }
    if (!name.isEmpty()) {
        m_when = it->when;
        m_current = name;
    }
    put(name.isEmpty() ? QString() : it->text);
    emit currentChanged();
    return true;
}

void Notes::bring(const QString &from)
{
    const QFileInfo f(from);
    if (f.absolutePath() == m_folder) {
        open(f.fileName());
        return;
    }
    QDir().mkpath(m_folder);
    const QString to = unused(f.completeBaseName());
    if (f.size() > MOST || !QFile::copy(from, path(to))) {
        emit said(s("That could not be made a note"));
        return;
    }
    open(to);
}

void Notes::pin(const QString &name)
{
    if (!m_pins.removeAll(name))
        m_pins.append(name);
    keeps().setValue(s("pinned"), m_pins);
    emit changed();
}

void Notes::drop(const QString &name)
{
    if (name == m_current)
        save();
    QFile f(path(name));
    if (!f.moveToTrash()) {
        emit said(s("It could not be put in the trash"));
        return;
    }
    m_trashed = f.fileName();
    m_trashedAs = name;
    if (name == m_current) {
        m_dirty = false;
        m_current.clear();
        put({});
        emit currentChanged();
    }
    look();
}

void Notes::back()
{
    if (m_trashed.isEmpty())
        return;
    const QString to = QFileInfo::exists(path(m_trashedAs)) ? unused(m_trashedAs.section(u'.', 0, -2)) : m_trashedAs;
    if (QFile::rename(m_trashed, path(to))) {
        const QFileInfo t(m_trashed);
        QFile::remove(t.dir().filePath(s("../info/") + t.fileName() + s(".trashinfo")));
        open(to);
    }
    m_trashed.clear();
}

// ── on the page ─────────────────────────────────────────────────

/** Where the sign of a line is, counted from its start, or -1. */
static int signAt(const QString &line)
{
    int i = 0;
    while (i < line.size() && (line[i] == u' ' || line[i] == u'\t'))
        ++i;
    return i < line.size() && (line[i] == OPEN || line[i] == DONE || line[i] == DOT) ? i : -1;
}

int Notes::tick(int at)
{
    QTextDocument *d = page();
    if (!d)
        return -1;
    const QTextBlock b = d->findBlock(at);
    const int i = signAt(b.text());
    if (i < 0 || b.text()[i] == DOT || b.position() + i != at)
        return -1;
    QTextCursor c(d);
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    c.insertText(b.text()[i] == OPEN ? QString(DONE) : QString(OPEN));
    return at;
}

void Notes::mark(int from, int to, const QString &sign)
{
    QTextDocument *d = page();
    if (!d || sign.isEmpty())
        return;
    const int last = d->findBlock(qMax(from, to)).blockNumber();
    QTextBlock b = d->findBlock(qMin(from, to));
    // All of them have it already: then it is to be taken off.
    bool all = true;
    for (QTextBlock x = b; x.isValid() && x.blockNumber() <= last; x = x.next()) {
        const int i = signAt(x.text());
        const QChar has = i < 0 ? QChar() : x.text()[i];
        all = all && (has == sign[0] || (has == DONE && sign[0] == OPEN));
    }
    QTextCursor c(d);
    c.beginEditBlock();
    for (; b.isValid() && b.blockNumber() <= last; b = b.next()) {
        const QString t = b.text();
        const int i = signAt(t);
        int start = 0;
        while (start < t.size() && (t[start] == u' ' || t[start] == u'\t'))
            ++start;
        c.setPosition(b.position() + (i < 0 ? start : i));
        if (i >= 0)
            c.setPosition(c.position() + (i + 1 < t.size() && t[i + 1] == u' ' ? 2 : 1), QTextCursor::KeepAnchor);
        c.insertText(all ? QString() : sign.left(1) + u' ');
    }
    c.endEditBlock();
}

int Notes::enter(int at)
{
    QTextDocument *d = page();
    if (!d)
        return -1;
    const QTextBlock b = d->findBlock(at);
    const QString t = b.text();
    const int i = signAt(t);
    if (i < 0 || at - b.position() <= i)
        return -1;
    QTextCursor c(d);
    if (t.mid(i + 1).trimmed().isEmpty()) {
        c.setPosition(b.position());
        c.setPosition(b.position() + int(t.size()), QTextCursor::KeepAnchor);
        c.removeSelectedText();
        return c.position();
    }
    c.setPosition(at);
    c.insertText(u'\n' + t.left(i) + (t[i] == DOT ? DOT : OPEN) + u' ');
    return c.position();
}

int Notes::space(int at)
{
    QTextDocument *d = page();
    if (!d)
        return -1;
    const QTextBlock b = d->findBlock(at);
    const QString before = b.text().left(at - b.position()), t = before.trimmed();
    const QChar sign = t == QLatin1String("-") || t == QLatin1String("*") ? DOT
                     : t == QLatin1String("[]") || t == QLatin1String("[ ]") || t == s("\u2022 []") || t == s("\u2022 [") + u']' ? OPEN : QChar();
    if (sign.isNull())
        return -1;
    QTextCursor c(d);
    c.setPosition(at);
    c.setPosition(at - int(t.size()), QTextCursor::KeepAnchor);
    c.insertText(QString(sign) + u' ');
    return c.position();
}
