#include "Document.h"

#include <QAbstractTextDocumentLayout>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <sys/stat.h>
#include <unistd.h>

static constexpr qint64 MOST_TEXT = 3 << 20;
static constexpr qint64 MOST_HEX = 128 << 10;

// ── ink ────────────────────────────────────────────────────────

/* One colour, so words are told apart by weight: what the language says is
 * heavier, what is only said to people is quieter. Not a parser. It knows
 * quotes, comments and a list of words, which is right nearly always and
 * costs nothing. */
class Ink : public QSyntaxHighlighter
{
public:
    explicit Ink(QTextDocument *d) : QSyntaxHighlighter(d) {}
    QColor strong, quiet;
    QString line, open, close;          // how comments are written
    bool words = false, title = false, quotes = true;

    void setKind(const QString &suffix, const QString &mime, const QString &first)
    {
        line.clear(), open.clear(), close.clear();
        words = true, title = false, quotes = true;
        static const QSet<QString> slashes{"c", "h", "cpp", "hpp", "cc", "cxx", "js", "ts", "jsx", "tsx", "java",
            "go", "rs", "qml", "swift", "kt", "cs", "php", "scss", "dart", "frag", "vert", "glsl", "nft", "zig"};
        static const QSet<QString> hashes{"sh", "bash", "zsh", "py", "rb", "pl", "yml", "yaml", "toml", "conf",
            "cfg", "mk", "cmake", "r", "tcl", "nse_", "service", "list", "rules", "desktop", "env", "gitignore"};
        const QString s = suffix.toLower();
        if (slashes.contains(s) || mime.contains("csrc") || mime.contains("javascript"))
            line = "//", open = "/*", close = "*/";
        else if (s == "css")
            open = "/*", close = "*/";
        else if (s == "lua" || s == "nse" || s == "sql" || s == "hs")
            line = "--";
        else if (s == "ini")
            line = ";";
        else if (s == "html" || s == "xml" || s == "svg" || s == "htm" || mime.contains("xml"))
            open = "<!--", close = "-->";
        else if (s == "md" || s == "markdown")
            title = true, words = quotes = false;
        else if (s == "json")
            words = true;
        else if (hashes.contains(s) || first.startsWith("#!") || mime.contains("shellscript")
                 || mime.contains("python") || mime.contains("makefile") || first.startsWith("# "))
            line = "#";
        else
            words = quotes = false;
    }

protected:
    void highlightBlock(const QString &t) override
    {
        QTextCharFormat heavy, soft, said;
        heavy.setFontWeight(QFont::DemiBold);
        heavy.setForeground(strong);
        soft.setForeground(quiet);
        said.setFontItalic(true);
        if (title) {
            if (t.startsWith('#'))
                setFormat(0, int(t.size()), heavy);
            else if (t.startsWith('>'))
                setFormat(0, int(t.size()), soft);
            return;
        }
        if (!words || t.size() > 5000)          // one long line is data, not writing
            return;
        static const QSet<QString> known{"if", "else", "elif", "fi", "then", "for", "while", "do", "done", "case",
            "esac", "in", "function", "return", "break", "continue", "switch", "default", "def", "class", "import",
            "from", "as", "with", "try", "except", "finally", "raise", "throw", "catch", "lambda", "yield", "pass",
            "and", "or", "not", "is", "None", "True", "False", "true", "false", "null", "nil", "const", "let", "var",
            "static", "public", "private", "protected", "struct", "enum", "typedef", "void", "int", "char", "bool",
            "float", "double", "long", "unsigned", "auto", "new", "delete", "this", "self", "async", "await",
            "export", "extends", "interface", "package", "func", "fn", "mut", "impl", "use", "pub", "match", "local",
            "end", "elseif", "require", "echo", "exit", "set", "unset", "source", "property", "signal", "readonly",
            "namespace", "template", "typename", "using", "virtual", "override", "include", "define", "global",
            "SELECT", "FROM", "WHERE", "INSERT", "INTO", "UPDATE", "DELETE", "JOIN", "CREATE", "TABLE"};
        const auto letter = [](QChar c) { return c.isLetterOrNumber() || c == '_'; };
        int i = 0;
        const int n = int(t.size());
        setCurrentBlockState(0);
        if (previousBlockState() == 1) {
            const int e = int(t.indexOf(close));
            if (e < 0) {
                setFormat(0, n, soft);
                setCurrentBlockState(1);
                return;
            }
            i = e + int(close.size());
            setFormat(0, i, soft);
        }
        while (i < n) {
            const QStringView rest = QStringView(t).mid(i);
            if (!open.isEmpty() && rest.startsWith(open)) {
                const int e = int(t.indexOf(close, i + open.size()));
                const int to = e < 0 ? n : e + int(close.size());
                setFormat(i, to - i, soft);
                if (e < 0)
                    setCurrentBlockState(1);
                i = to;
            } else if (!line.isEmpty() && rest.startsWith(line)
                       && (line != "#" || i == 0 || t[i - 1].isSpace())) {
                setFormat(i, n - i, soft);
                return;
            } else if (quotes && (t[i] == '"' || t[i] == '\'' || t[i] == '`')) {
                int e = i + 1;
                while (e < n && t[e] != t[i])
                    e += t[e] == '\\' ? 2 : 1;
                // An apostrophe with no partner is an apostrophe.
                if (e < n)
                    setFormat(i, e + 1 - i, said);
                i = e < n ? e + 1 : i + 1;
            } else if (letter(t[i])) {
                int e = i;
                while (e < n && letter(t[e]))
                    ++e;
                if (known.contains(t.mid(i, e - i)))
                    setFormat(i, e - i, heavy);
                i = e;
            } else {
                ++i;
            }
        }
    }
};

// ── the file ───────────────────────────────────────────────────

Document::Document(QObject *parent) : QObject(parent)
{
    m_aside.setInterval(4000);
    connect(&m_aside, &QTimer::timeout, this, &Document::keepDraft);
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &Document::look);
    connect(&m_watch, &QFileSystemWatcher::fileChanged, &m_soon, qOverload<>(&QTimer::start));
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
}

Document::~Document() = default;

QTextDocument *Document::doc() const { return m_target ? m_target->textDocument() : nullptr; }

void Document::setTarget(QQuickTextDocument *t)
{
    if (t == m_target)
        return;
    m_target = t;
    if (QTextDocument *d = doc()) {
        m_ink = new Ink(d);
        m_ink->strong = m_strong, m_ink->quiet = m_quiet;
        connect(d, &QTextDocument::modificationChanged, this, [this](bool on) {
            on ? m_aside.start() : m_aside.stop();
            emit changed();
        });
        d->setModified(false);
    }
    // Somebody may have left something without a name behind.
    if (m_path.isEmpty() && m_draft.isEmpty()) {
        const QString p = draftPath();
        if (QFileInfo(p).size() > 0)
            m_draft = p;
    }
    emit targetChanged();
    emit changed();
}

QString Document::name() const { return m_path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_path).fileName(); }
bool Document::modified() const { return doc() && doc()->isModified(); }

QString Document::about() const
{
    if (m_binary)
        return QStringLiteral("Not text, shown in hexadecimal");
    return QStringLiteral("%1%2  %3%4").arg(m_kind.isEmpty() ? QString() : m_kind + QStringLiteral("  "),
        m_bom ? QStringLiteral("UTF-8 with BOM") : QStringLiteral("UTF-8"),
        m_crlf ? QStringLiteral("CRLF") : QStringLiteral("LF"),
        m_mixed ? QStringLiteral(" (was mixed)") : QString());
}

Document::Stamp Document::stampOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return {};
    return {qint64(st.st_size), qint64(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec, quint64(st.st_ino)};
}

/* Not toPlainText(): that turns a no-break space into a plain one. */
QString Document::text() const
{
    if (!doc())
        return {};
    QString t = doc()->toRawText();
    t.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    return t;
}

QByteArray Document::bytes() const
{
    QString t = text();
    if (m_crlf)
        t.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    return (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + t.toUtf8();
}

void Document::put(const QString &text)
{
    QTextDocument *d = doc();
    if (!d)
        return;
    m_loading = true;
    d->setUndoRedoEnabled(false);
    d->setPlainText(text);
    d->setUndoRedoEnabled(true);
    d->setModified(false);
    m_loading = false;
}

static QString hexOf(const QByteArray &b)
{
    QString out;
    out.reserve(b.size() * 5);
    for (qsizetype i = 0; i < b.size(); i += 16) {
        QString hex, chars;
        for (qsizetype j = i; j < i + 16; ++j) {
            if (j % 8 == 0 && j > i)
                hex += QLatin1Char(' ');
            if (j >= b.size()) {
                hex += QLatin1String("   ");
                continue;
            }
            const uchar c = uchar(b[j]);
            hex += QStringLiteral("%1 ").arg(c, 2, 16, QLatin1Char('0'));
            chars += c >= 32 && c < 127 ? QLatin1Char(char(c)) : QLatin1Char('.');
        }
        out += QStringLiteral("%1  %2 %3\n").arg(i, 8, 16, QLatin1Char('0')).arg(hex, chars);
    }
    return out;
}

QString Document::load(const QString &path)
{
    if (!doc())
        return QStringLiteral("Not ready");
    const QString p = QFileInfo(path).absoluteFilePath();
    const QFileInfo info(p);
    if (info.isDir())
        return QStringLiteral("That is a folder");
    if (info.exists() && !info.isFile())
        return QStringLiteral("That is a device, not a document");
    QByteArray all;
    bool cut = false;
    const Stamp stamp = stampOf(p);
    if (info.exists()) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly))
            return QStringLiteral("%1 cannot be read: %2").arg(info.fileName(), f.errorString());
        all = f.read(MOST_TEXT + 1);
        cut = all.size() > MOST_TEXT;
        if (cut)
            all.truncate(MOST_TEXT);
        if (f.error() != QFileDevice::NoError)
            return QStringLiteral("%1 could not be read to its end").arg(info.fileName());
    } else if (info.isSymLink()) {
        return QStringLiteral("That is a link to something that is not there");
    }

    m_path = p;
    m_stamp = stamp;
    m_outside.clear();
    m_draft.clear();
    m_readOnly.clear();
    m_bom = all.startsWith("\xEF\xBB\xBF");
    QByteArray body = m_bom ? all.mid(3) : all;
    if (cut)                                    // not in the middle of a letter
        body.truncate(body.lastIndexOf('\n') + 1);
    const QString text = QString::fromUtf8(body);
    m_binary = body.contains('\0') || text.toUtf8() != body;
    m_crlf = m_mixed = false;

    const QMimeType mime = QMimeDatabase().mimeTypeForFile(info, info.exists() ? QMimeDatabase::MatchDefault
                                                                               : QMimeDatabase::MatchExtension);
    m_kind = mime.isDefault() ? QString() : mime.comment();
    if (m_ink)
        m_ink->setKind(m_binary ? QStringLiteral("-") : info.suffix(), m_binary ? QString() : mime.name(),
                       m_binary ? QString() : text.left(40));

    if (m_binary) {
        put(hexOf(all.left(MOST_HEX)));
        m_readOnly = all.size() > MOST_HEX ? QStringLiteral("Not text. The first 128 kB, to look at")
                                           : QStringLiteral("Not text. Only to look at");
    } else {
        const qsizetype crlf = text.count(QLatin1String("\r\n")), lf = text.count(QLatin1Char('\n'));
        m_crlf = crlf > 0 && crlf * 2 >= lf;
        m_mixed = crlf > 0 && crlf != lf;
        QString plain = text;
        plain.replace(QLatin1String("\r\n"), QLatin1String("\n"));
        put(plain);
        if (this->text() != plain)
            m_readOnly = QStringLiteral("It has characters that would not survive being saved from here");
        else if (cut)
            m_readOnly = QStringLiteral("Too long to edit here. The first 3 MB, to look at");
        else if (info.exists() && !info.isWritable())
            m_readOnly = info.ownerId() == 0 ? QStringLiteral("It belongs to the system. To change it: sudoedit in a terminal")
                                             : QStringLiteral("You may read it but not change it");
    }

    if (!m_watch.files().isEmpty())
        m_watch.removePaths(m_watch.files());
    if (!m_watch.directories().isEmpty())
        m_watch.removePaths(m_watch.directories());
    if (info.exists())
        m_watch.addPath(p);
    m_watch.addPath(info.path());

    // Kept aside the last time, and never saved.
    const QString d = draftPath();
    if (m_readOnly.isEmpty() && QFileInfo::exists(d)) {
        QFile f(d);
        if (f.open(QIODevice::ReadOnly) && f.readAll() != bytes())
            m_draft = d;
        else
            QFile::remove(d);
    }
    emit changed();
    return {};
}

QString Document::save(const QString &path, bool evenIfChanged)
{
    const QString p = path.isEmpty() ? m_path : QFileInfo(path).absoluteFilePath();
    if (p.isEmpty())
        return QStringLiteral("It needs a name");
    if (!m_readOnly.isEmpty())
        return m_readOnly;
    const bool same = p == m_path;
    if (same && !evenIfChanged && m_stamp.size >= 0 && !(stampOf(p) == m_stamp)) {
        m_outside = QFileInfo::exists(p) ? QStringLiteral("changed") : QStringLiteral("gone");
        emit changed();
        return QStringLiteral("changed");
    }
    if (QFileInfo(p).isDir())
        return QStringLiteral("There is a folder of that name");

    const QByteArray b = bytes();
    QSaveFile f(p);
    // Where no file may be made beside it, but it may be written itself.
    f.setDirectWriteFallback(true);
    if (!f.open(QIODevice::WriteOnly) || f.write(b) != b.size() || !f.commit())
        return QStringLiteral("Not saved. %1").arg(f.errorString());

    const QString old = draftPath();
    const bool named = !same;
    m_path = p;
    m_stamp = stampOf(p);
    m_outside.clear();
    m_mixed = false;
    doc()->setModified(false);
    QFile::remove(old);
    m_draft.clear();
    if (named) {
        const QFileInfo info(p);
        const QMimeType mime = QMimeDatabase().mimeTypeForFile(info);
        m_kind = mime.isDefault() ? QString() : mime.comment();
        if (m_ink) {
            m_ink->setKind(info.suffix(), mime.name(), text().left(40));
            m_ink->rehighlight();
            doc()->setModified(false);
        }
        if (!m_watch.directories().isEmpty())
            m_watch.removePaths(m_watch.directories());
        m_watch.addPath(info.path());
    }
    if (!m_watch.files().contains(p))
        m_watch.addPath(p);
    emit changed();
    return {};
}

void Document::look()
{
    if (m_path.isEmpty())
        return;
    const Stamp now = stampOf(m_path);
    if (now.size >= 0 && !m_watch.files().contains(m_path))
        m_watch.addPath(m_path);                // replaced by one of the same name
    if (now == m_stamp) {
        if (!m_outside.isEmpty()) {
            m_outside.clear();
            emit changed();
        }
        return;
    }
    if (now.size < 0) {
        m_outside = m_stamp.size >= 0 ? QStringLiteral("gone") : QString();
    } else if (!modified() && m_draft.isEmpty()) {
        load(m_path);                           // nothing here to lose
        return;
    } else {
        m_outside = QStringLiteral("changed");
    }
    emit changed();
}

// ── kept aside ─────────────────────────────────────────────────

QString Document::draftPath() const
{
    const QString state = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state"));
    const QString dir = state + QStringLiteral("/symbiote/drafts/");
    const QString id = m_path.isEmpty() ? QStringLiteral("untitled")
        : QString::fromLatin1(QCryptographicHash::hash(m_path.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    return dir + id;
}

void Document::keepDraft()
{
    if (!modified() || !m_readOnly.isEmpty() || !m_draft.isEmpty())
        return;                                 // an older one is still waiting for an answer
    const QString p = draftPath();
    QDir().mkpath(QFileInfo(p).path());
    // It may hold what the file it came from was careful to hide.
    QFile::setPermissions(QFileInfo(p).path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile f(p);
    if (f.open(QIODevice::WriteOnly)) {
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        f.write(bytes());
        f.commit();
    }
}

void Document::takeDraft()
{
    QFile f(m_draft);
    if (!m_draft.isEmpty() && f.open(QIODevice::ReadOnly)) {
        QByteArray b = f.readAll();
        if (b.startsWith("\xEF\xBB\xBF"))
            b.remove(0, 3);
        QString t = QString::fromUtf8(b);
        t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
        QTextCursor c(doc());
        c.select(QTextCursor::Document);
        c.insertText(t);
    }
    m_draft.clear();
    emit changed();
}

void Document::dropDraft()
{
    if (!m_draft.isEmpty())
        QFile::remove(m_draft);
    m_draft.clear();
    emit changed();
}

void Document::forget()
{
    m_aside.stop();
    if (m_draft.isEmpty())
        QFile::remove(draftPath());
}

// ── finding ────────────────────────────────────────────────────

static QTextDocument::FindFlags flags(bool back, bool matchCase)
{
    QTextDocument::FindFlags f;
    if (back) f |= QTextDocument::FindBackward;
    if (matchCase) f |= QTextDocument::FindCaseSensitively;
    return f;
}

QVariantMap Document::find(const QString &what, int from, bool back, bool matchCase) const
{
    if (!doc() || what.isEmpty())
        return {{"at", -1}};
    QTextCursor c = doc()->find(what, from, flags(back, matchCase));
    if (c.isNull())                             // round again from the other end
        c = doc()->find(what, back ? doc()->characterCount() - 1 : 0, flags(back, matchCase));
    if (c.isNull())
        return {{"at", -1}};
    return {{"at", c.selectionStart()}, {"end", c.selectionEnd()}};
}

int Document::countOf(const QString &what, bool matchCase) const
{
    return what.isEmpty() ? 0 : int(text().count(what, matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive));
}

int Document::replaceAll(const QString &what, const QString &with, bool matchCase)
{
    if (!doc() || what.isEmpty() || !m_readOnly.isEmpty())
        return 0;
    int n = 0;
    QTextCursor all(doc());
    all.beginEditBlock();
    for (QTextCursor c = doc()->find(what, 0, flags(false, matchCase)); !c.isNull();
         c = doc()->find(what, c.position(), flags(false, matchCase))) {
        c.insertText(with);
        ++n;
    }
    all.endEditBlock();
    return n;
}

void Document::replaceAt(int at, int end, const QString &with)
{
    if (!doc() || !m_readOnly.isEmpty())
        return;
    QTextCursor c(doc());
    c.setPosition(at);
    c.setPosition(end, QTextCursor::KeepAnchor);
    c.insertText(with);
}

/** What this file is indented with: its own habit, or four spaces. */
static QString stepOf(QTextDocument *d)
{
    int seen = 0;
    for (QTextBlock b = d->begin(); b.isValid() && seen < 400; b = b.next(), ++seen) {
        const QString t = b.text();
        if (t.startsWith(QLatin1Char('\t')))
            return QStringLiteral("\t");
        int n = 0;
        while (n < t.size() && t[n] == QLatin1Char(' '))
            ++n;
        if ((n == 2 || n == 4) && n < t.size())
            return QString(n, QLatin1Char(' '));
    }
    return QStringLiteral("    ");
}

void Document::indent(int from, int to, bool out)
{
    if (!doc() || !m_readOnly.isEmpty())
        return;
    const QString step = stepOf(doc());
    QTextCursor c(doc());
    if (from == to && !out) {
        c.setPosition(from);
        c.insertText(step);
        return;
    }
    const int first = doc()->findBlock(qMin(from, to)).blockNumber();
    const int last = doc()->findBlock(qMax(from, to)).blockNumber();
    c.beginEditBlock();
    for (int i = first; i <= last; ++i) {
        const QTextBlock b = doc()->findBlockByNumber(i);
        c.setPosition(b.position());
        if (!out) {
            if (!b.text().isEmpty())
                c.insertText(step);
            continue;
        }
        const QString t = b.text();
        int n = 0;
        if (t.startsWith(QLatin1Char('\t')))
            n = 1;
        else
            while (n < t.size() && n < qMax<qsizetype>(1, step == "\t" ? 4 : step.size()) && t[n] == QLatin1Char(' '))
                ++n;
        c.setPosition(b.position() + n, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    }
    c.endEditBlock();
}

void Document::newLine(int at, int end)
{
    if (!doc() || !m_readOnly.isEmpty())
        return;
    const QTextBlock b = doc()->findBlock(qMin(at, end));
    const QString t = b.text().left(qMin(at, end) - b.position());
    qsizetype n = 0;
    while (n < t.size() && (t[n] == QLatin1Char(' ') || t[n] == QLatin1Char('\t')))
        ++n;
    QTextCursor c(doc());
    c.setPosition(at);
    c.setPosition(end, QTextCursor::KeepAnchor);
    c.insertText(QLatin1Char('\n') + t.left(n));
}

QVariantMap Document::where(int at) const
{
    if (!doc())
        return {};
    const QTextBlock b = doc()->findBlock(at);
    return {{"line", b.blockNumber() + 1}, {"column", at - b.position() + 1}, {"lines", doc()->blockCount()}};
}

int Document::startOfLine(int line) const
{
    if (!doc())
        return 0;
    return doc()->findBlockByNumber(qBound(1, line, doc()->blockCount()) - 1).position();
}

QVariantList Document::lines(qreal top, qreal bottom) const
{
    QVariantList out;
    if (!doc())
        return out;
    auto *l = doc()->documentLayout();
    // Heights only grow, so the first one is found by halves.
    int a = 0, z = doc()->blockCount() - 1;
    while (a < z) {
        const int m = (a + z) / 2;
        l->blockBoundingRect(doc()->findBlockByNumber(m)).bottom() < top ? a = m + 1 : z = m;
    }
    for (QTextBlock b = doc()->findBlockByNumber(a); b.isValid() && out.size() < 400; b = b.next()) {
        const QRectF r = l->blockBoundingRect(b);
        if (r.top() > bottom)
            break;
        out.append(QVariantMap{{"n", b.blockNumber() + 1}, {"y", r.top()}});
    }
    return out;
}

void Document::ink(const QColor &strong, const QColor &quiet)
{
    m_strong = strong, m_quiet = quiet;
    if (!m_ink || (m_ink->strong == strong && m_ink->quiet == quiet))
        return;
    m_ink->strong = strong, m_ink->quiet = quiet;
    m_ink->rehighlight();
}
