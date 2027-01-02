#include "Reader.h"

#include "../Printers.h"
#include "../apps/Drafts.h"

#include <QBuffer>
#include <QCollator>
#include <QDeadlineTimer>
#include <QDirIterator>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <deque>
#include <cstdio>
#include <unistd.h>

static QString s(const char *t) { return QString::fromLatin1(t); }

static std::unique_ptr<Pdf::Document> newDocument()
{
    using Make = Pdf::Document *(*)();
    static const Make make = [] {
        QLibrary l(qEnvironmentVariable("SYMBIOTE_PDF_FILE", QCoreApplication::applicationDirPath() + s("/symbiote-pdf.so")));
        const auto f = reinterpret_cast<Make>(l.resolve(SYMBIOTE_PDF));
        if (!f) qWarning("%s", qPrintable(l.errorString()));
        return f;
    }();
    return std::unique_ptr<Pdf::Document>(make ? make() : nullptr);
}

int pdfLook(const QString &path, const QSize &box)
{
    const auto doc = newDocument();
    if (!doc || !doc->open(path, {}).isEmpty() || doc->pages() < 1) return 1;
    const QSizeF page = doc->size(0);
    if (page.width() < 1 || page.height() < 1) return 1;
    const double scale = qMin(box.width() / page.width(), box.height() / page.height());
    const QImage im = doc->draw(0, scale, {});
    QFile out;
    return !im.isNull() && out.open(stdout, QIODevice::WriteOnly) && im.save(&out, "PNG") ? 0 : 1;
}

/* The thread that draws. What is asked for last is done first, for that is what
 * is being looked at; searching waits until nothing is to be drawn. */
class PdfWork : public QThread
{
public:
    struct Job { const void *who = nullptr; int slot = 0, rank = 0; std::function<void(Pdf::Document *)> what; };

    PdfWork(const QString &file, const QString &password) : m_file(file), m_password(password) { start(LowPriority); }
    ~PdfWork() override
    {
        {
            QMutexLocker l(&m_lock);
            m_over = true;
            m_jobs.clear();
        }
        m_more.wakeAll();
        wait();
    }
    void add(Job j)
    {
        QMutexLocker l(&m_lock);
        if (j.who) leaveOut([&j](const Job &o) { return o.who == j.who && o.slot == j.slot; });
        m_jobs.push_back(std::move(j));
        m_more.wakeOne();
    }
    void drop(const void *who)
    {
        QMutexLocker l(&m_lock);
        leaveOut([who](const Job &o) { return o.who == who; });
    }

protected:
    void run() override
    {
        const auto doc = newDocument();
        const bool ok = doc && doc->open(m_file, m_password).isEmpty();
        for (;;) {
            Job j;
            {
                QMutexLocker l(&m_lock);
                while (m_jobs.empty() && !m_over) m_more.wait(&m_lock);
                if (m_over) return;
                // A change comes before whatever was asked for after it.
                auto best = m_jobs.begin();
                for (auto i = m_jobs.begin(); i != m_jobs.end(); ++i) {
                    if (i->rank == 0) { best = i; break; }
                    if (i->rank <= best->rank) best = i;
                }
                j = std::move(*best);
                m_jobs.erase(best);
            }
            if (ok) j.what(doc.get());
        }
    }

private:
    template<typename F> void leaveOut(F f) { m_jobs.erase(std::remove_if(m_jobs.begin(), m_jobs.end(), f), m_jobs.end()); }

    QString m_file, m_password;
    QMutex m_lock;
    QWaitCondition m_more;
    std::deque<Job> m_jobs;
    bool m_over = false;
};

// ── what it opens ──────────────────────────────────────────────────────────

static const QStringList &comics() { static const QStringList l{s("cbz"), s("cbr"), s("cb7"), s("cbt")}; return l; }
static const QStringList &printed() { static const QStringList l{s("ps"), s("eps"), s("ps.gz"), s("eps.gz")}; return l; }

QStringList Reader::endings()
{
    return QStringList{s("pdf"), s("ai"), s("djvu"), s("djv"), s("pdf.gz"), s("pdf.bz2")} + comics() + printed();
}

Reader::Reader(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(400);
    connect(&m_soon, &QTimer::timeout, this, &Reader::reload);
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this] { m_soon.start(); });
    m_aside.setSingleShot(true);
    m_aside.setInterval(15000);
    connect(&m_aside, &QTimer::timeout, this, &Reader::keepDraft);
    Drafts::endings().insert(this, [this] { keepDraft(); });
}

Reader::~Reader()
{
    Drafts::endings().remove(this);
    m_work.reset();
}

QString Reader::name() const { return QFileInfo(m_path).fileName(); }

void Reader::fail(const QString &why)
{
    m_state = s("failed");
    m_why = why;
    emit stateChanged();
}

void Reader::open(const QString &path)
{
    m_work.reset();
    m_doc.reset();
    m_folder.reset();
    m_path = m_file = path;
    m_password.clear();
    m_sizes.clear();
    m_outline.clear();
    m_undo.clear();
    m_ours.clear();
    m_changes = m_saved = 0;
    m_plain = false;
    m_why.clear();
    m_draft.clear();
    setWanted({});
    emit modifiedChanged();
    if (!QFileInfo(path).isFile()) return fail(s("It is not there any more"));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(s("You may not read it"));
    // What it is, is in it and not in its name.
    const QByteArray head = f.peek(1024);
    if (head.contains("%PDF-")) return load(path, {});
    m_state = s("opening");
    emit stateChanged();
    if (head.startsWith("AT&TFORM")) return make(s("djvu"));
    if (head.startsWith("%!") || head.startsWith("\xC5\xD0\xD3\xC6")) return make(s("ps"));
    if (head.startsWith("\x1f\x8b") || head.startsWith("BZh")) return make(s("gz"));
    if (head.startsWith("PK") || head.startsWith("Rar!") || head.startsWith("7z\xBC\xAF") || comics().contains(QFileInfo(path).suffix().toLower())) return make(s("comic"));
    fail(s("It is not a PDF, or it is damaged"));
}

void Reader::run(const QString &program, const QStringList &args, const std::function<void(bool)> &then)
{
    auto *p = new QProcess(this);
    p->setStandardErrorFile(QProcess::nullDevice());
    const QString of = m_path;
    connect(p, &QProcess::finished, this, [this, p, then, of](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        if (of == m_path) then(code == 0 && how == QProcess::NormalExit);
    });
    connect(p, &QProcess::errorOccurred, this, [p, then, this, of](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (of == m_path) then(false);
    });
    p->start(program, args);
}

void Reader::make(const QString &what)
{
    m_folder = std::make_unique<QTemporaryDir>(QDir::tempPath() + s("/symbiote-reader-XXXXXX"));
    if (!m_folder->isValid()) return fail(s("There is no room to open it in"));
    const QString dir = m_folder->path(), out = dir + s("/made.pdf");
    const auto missing = [this](const char *program, const char *is) {
        if (!QStandardPaths::findExecutable(s(program)).isEmpty()) return false;
        fail(s("%1 needs the program %2, which is not installed").arg(s(is), s(program)));
        return true;
    };
    if (what == s("djvu")) {
        if (missing("ddjvu", "DjVu")) return;
        return run(s("ddjvu"), {s("-format=pdf"), s("-quality=85"), m_path, out}, [this, out](bool ok) { ok ? load(out, {}) : fail(s("It is damaged")); });
    }
    if (what == s("ps")) {
        if (missing("gs", "PostScript")) return;
        return run(s("gs"), {s("-q"), s("-dSAFER"), s("-dBATCH"), s("-dNOPAUSE"), s("-dEPSCrop"), s("-sDEVICE=pdfwrite"), s("-sOutputFile=") + out, s("-f"), m_path},
                   [this, out](bool ok) { ok ? load(out, {}) : fail(s("It is damaged")); });
    }
    if (what == s("gz")) {
        // What is in it may be either of the two.
        const QString in = dir + s("/in");
        return run(s("sh"), {s("-c"), s("case \"$1\" in *.bz2) bzip2 -dc -- \"$1\";; *) gzip -dc -- \"$1\";; esac | head -c 1000000000 > \"$2\""), s("sh"), m_path, in}, [this, in, out](bool ok) {
            QFile f(in);
            if (!ok || !f.open(QIODevice::ReadOnly)) return fail(s("It is damaged"));
            const QByteArray head = f.read(1024);
            if (head.contains("%PDF-")) return load(in, {});
            if (!head.startsWith("%!")) return fail(s("There is no document in it"));
            run(s("gs"), {s("-q"), s("-dSAFER"), s("-dBATCH"), s("-dNOPAUSE"), s("-sDEVICE=pdfwrite"), s("-sOutputFile=") + out, s("-f"), in},
                [this, out](bool good) { good ? load(out, {}) : fail(s("It is damaged")); });
        });
    }
    if (missing("7z", "A comic")) return;
    const QString pages = dir + s("/pages");
    run(s("7z"), {s("x"), s("-y"), s("-bd"), s("-p-"), s("-o") + pages, s("--"), m_path}, [this, pages, out](bool ok) {
        QStringList l;
        // Links are not followed: one could lead anywhere.
        for (QDirIterator i(pages, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories); i.hasNext();) {
            const QString f = i.next();
            if (!f.contains(s("__MACOSX")) && QImageReader::supportedImageFormats().contains(QFileInfo(f).suffix().toLower().toLatin1())) l << f;
        }
        if (l.isEmpty()) return fail(ok ? s("There are no pictures in it") : s("It is damaged, or it has a password"));
        auto *t = QThread::create([l, out, pages] { bind(l, out); QDir(pages).removeRecursively(); });
        const QString of = m_path;
        connect(t, &QThread::finished, this, [this, t, out, of] { t->deleteLater(); if (of == m_path) QFile::exists(out) ? load(out, {}) : fail(s("It could not be opened")); });
        t->start();
    });
}

bool Reader::bind(const QStringList &pictures, const QString &to)
{
    QStringList l = pictures;
    // Page 10 after page 9.
    QCollator c(QLocale(QLocale::English));
    c.setNumericMode(true);
    c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(l.begin(), l.end(), [&c](const QString &a, const QString &b) { return c.compare(a, b) < 0; });
    QFile f(to);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QList<qint64> at{0, 0, 0};      // 1 is the root and 2 the list of pages, both at the end
    const auto object = [&](const QByteArray &dict, const QByteArray &stream = {}) {
        at << f.pos();
        f.write(QByteArray::number(at.size() - 1) + " 0 obj\n" + dict + (stream.isNull() ? QByteArray() : "\nstream\n" + stream + "\nendstream") + "\nendobj\n");
        return QByteArray::number(at.size() - 1) + " 0 R";
    };
    f.write("%PDF-1.5\n");
    QByteArray kids;
    for (const QString &p : std::as_const(l)) {
        QImageReader r(p);
        QSize size = r.size();
        QByteArray jpeg;
        QImage::Format how = r.imageFormat();
        QFile in(p);
        // A photograph goes in as it is, unless it has a turn or colours for paper.
        if (r.format() == "jpeg" && size.isValid() && r.transformation() == QImageIOHandler::TransformationNone && (how == QImage::Format_RGB32 || how == QImage::Format_Grayscale8) && in.open(QIODevice::ReadOnly)) {
            jpeg = in.readAll();
        } else {
            r.setAutoTransform(true);
            QImage i = r.read();
            if (i.isNull()) continue;
            if (i.hasAlphaChannel()) {
                QImage on(i.size(), QImage::Format_RGB32);
                on.fill(Qt::white);
                for (int y = 0; y < i.height(); ++y) {
                    const QImage line = i.copy(0, y, i.width(), 1).convertToFormat(QImage::Format_ARGB32_Premultiplied);
                    const auto *from = reinterpret_cast<const QRgb *>(line.constScanLine(0));
                    auto *to_ = reinterpret_cast<QRgb *>(on.scanLine(y));
                    for (int x = 0; x < i.width(); ++x) {
                        const int rest = 255 - qAlpha(from[x]);
                        to_[x] = qRgb(qRed(from[x]) + rest, qGreen(from[x]) + rest, qBlue(from[x]) + rest);
                    }
                }
                i = on;
            }
            how = i.isGrayscale() ? QImage::Format_Grayscale8 : QImage::Format_RGB32;
            i = i.convertToFormat(how);
            size = i.size();
            QBuffer b(&jpeg);
            b.open(QIODevice::WriteOnly);
            i.save(&b, "JPEG", 92);
        }
        if (jpeg.isEmpty()) continue;
        const QByteArray w = QByteArray::number(size.width()), h = QByteArray::number(size.height());
        const QByteArray image = object("<</Type/XObject/Subtype/Image/Width " + w + "/Height " + h + "/BitsPerComponent 8/ColorSpace/"
                                        + (how == QImage::Format_Grayscale8 ? "DeviceGray" : "DeviceRGB") + "/Filter/DCTDecode/Length " + QByteArray::number(jpeg.size()) + ">>", jpeg);
        // All of them as tall as a page of a book, whatever they were scanned at.
        const double k = 842.0 / size.height();
        const QByteArray pw = QByteArray::number(size.width() * k, 'f', 2);
        const QByteArray draws = "q " + pw + " 0 0 842 0 0 cm /I Do Q";
        const QByteArray content = object("<</Length " + QByteArray::number(draws.size()) + ">>", draws);
        kids += object("<</Type/Page/Parent 2 0 R/MediaBox[0 0 " + pw + " 842]/Resources<</XObject<</I " + image + ">>>>/Contents " + content + ">>") + ' ';
    }
    if (kids.isEmpty()) { f.remove(); return false; }
    at[1] = f.pos();
    f.write("1 0 obj\n<</Type/Catalog/Pages 2 0 R>>\nendobj\n");
    at[2] = f.pos();
    f.write("2 0 obj\n<</Type/Pages/Count " + QByteArray::number(kids.count('R')) + "/Kids[" + kids + "]>>\nendobj\n");
    const qint64 table = f.pos();
    f.write("xref\n0 " + QByteArray::number(at.size()) + "\n0000000000 65535 f \n");
    for (qsizetype i = 1; i < at.size(); ++i) f.write(QByteArray::number(at[i]).rightJustified(10, '0') + " 00000 n \n");
    f.write("trailer\n<</Size " + QByteArray::number(at.size()) + "/Root 1 0 R>>\nstartxref\n" + QByteArray::number(table) + "\n%%EOF\n");
    return f.error() == QFileDevice::NoError;
}

void Reader::load(const QString &file, const QString &password)
{
    auto doc = newDocument();
    if (!doc) return fail(s("The part that reads PDF is missing"));
    const QString no = doc->open(file, password);
    m_file = file;
    if (no == s("password")) {
        m_state = no;
        m_why = password.isEmpty() ? QString() : s("That is not it");
        emit stateChanged();
        return;
    }
    if (!no.isEmpty()) return fail(no);
    m_work = std::make_unique<PdfWork>(file, password);
    m_doc = std::move(doc);
    m_password = password;
    m_sizes.clear();
    for (int i = 0, n = m_doc->pages(); i < n; ++i) m_sizes << m_doc->size(i);
    m_outline = m_doc->outline();
    m_letters.clear();
    m_links.clear();
    m_fields.clear();
    m_marks.clear();
    m_drawn.clear();
    m_turns.clear();
    if (!m_watch.files().contains(m_path)) m_watch.addPath(m_path);
    if (!modified()) m_draft = Drafts::left(m_path, s(".pdf")).value(0);
    m_state = s("open");
    m_why.clear();
    emit stateChanged();
    emit modifiedChanged();
    if (!m_wanted.isEmpty()) setWanted(std::exchange(m_wanted, {}));
}

void Reader::unlock(const QString &password) { load(m_file, password); }

/** It was written again by another program: what is seen is what there is now. */
void Reader::reload()
{
    if (!m_watch.files().contains(m_path) && QFile::exists(m_path)) m_watch.addPath(m_path);
    if (m_state != s("open") || m_file != m_path || !QFile::exists(m_path)) return;
    if (modified()) { emit said(s("Another program has changed this file. What you changed is still here")); return; }
    // Half written, it stays as it was until there is more.
    const auto now = newDocument();
    if (!now || !now->open(m_path, m_password).isEmpty()) return;
    m_undo.clear();
    load(m_path, m_password);
}

// ── saving ─────────────────────────────────────────────────────────────────

QString Reader::save(const QString &to)
{
    if (!m_doc) return s("There is nothing to save");
    const QString target = QFileInfo(to.isEmpty() ? m_path : to).canonicalFilePath().isEmpty() ? (to.isEmpty() ? m_path : to) : QFileInfo(to.isEmpty() ? m_path : to).canonicalFilePath();
    const QFileInfo where(target);
    // Beside it, and then in its place: it is never half there.
    const QString part = where.path() + s("/.") + where.fileName() + s(".") + QString::number(QCoreApplication::applicationPid());
    if (!QFileInfo(where.path()).isWritable()) return s("You may not write in that folder");
    if (where.exists() && !where.isWritable()) return s("You may not change that file");
    if (!m_doc->save(part)) { QFile::remove(part); return s("It could not be written. Is the disk full?"); }
    {
        const auto check = newDocument();
        if (!check->open(part, m_password).isEmpty() || check->pages() != count()) { QFile::remove(part); return s("It did not come out right, so the one on the disk was left as it was"); }
    }
    QFile done(part);
    if (!done.open(QIODevice::ReadWrite) || ::fsync(done.handle())) { QFile::remove(part); return s("It could not be written"); }
    done.close();
    if (where.exists()) QFile::setPermissions(part, where.permissions());
    if (::rename(QFile::encodeName(part).constData(), QFile::encodeName(target).constData())) { QFile::remove(part); return s("It could not be written"); }
    Drafts::drop(Drafts::mine(m_path, s(".pdf")));
    m_watch.removePath(m_path);
    m_soon.stop();
    m_aside.stop();
    if (!to.isEmpty()) m_path = to;
    m_watch.addPath(m_path);
    m_file = m_path;
    m_plain = false;
    m_saved = m_changes;
    emit modifiedChanged();
    emit stateChanged();
    return {};
}

QString Reader::print(const QVariantMap &how)
{
    if (!m_doc) return {};
    if (!m_doc->may(s("print"))) return s("Whoever made it does not let it be printed");
    if (!modified() && m_password.isEmpty()) return Printers::send(m_file, name(), how);
    QTemporaryDir d;
    const QString f = d.path() + s("/print.pdf");
    if (!d.isValid() || !m_doc->save(f)) return s("There is no room to print it from");
    return Printers::send(f, name(), how);
}

bool Reader::keepDraft()
{
    if (!modified() || !m_doc) return true;
    // A very large one is not written again and again.
    if (QFileInfo(m_file).size() > 120'000'000 && !m_aside.isActive()) return false;
    QTemporaryDir d;
    const QString f = d.path() + s("/draft.pdf");
    if (!d.isValid() || !m_doc->save(f)) return false;
    QFile in(f);
    return in.open(QIODevice::ReadOnly) && Drafts::keep(Drafts::mine(m_path, s(".pdf")), in.readAll(), s("reader"), m_path);
}

void Reader::takeDraft(const QString &file)
{
    const QString from = file.isEmpty() ? m_draft : file;
    QFile of(from + s(".of"));
    const QString path = of.open(QIODevice::ReadOnly) ? QString::fromUtf8(of.readAll().split('\n').value(1)) : m_path;
    if (from.isEmpty() || !QFile::exists(from)) return path.isEmpty() ? void() : open(path);
    open(path);
    // It is read from a place of its own, for the draft is going to be another.
    m_folder = std::make_unique<QTemporaryDir>(QDir::tempPath() + s("/symbiote-reader-XXXXXX"));
    const QString f = m_folder->path() + s("/draft.pdf");
    if (!QFile::copy(from, f)) return;
    m_path = path;
    QFile was(path);
    m_plain = was.open(QIODevice::ReadOnly) ? was.read(1024).contains("%PDF") : path.endsWith(s(".pdf"), Qt::CaseInsensitive);
    m_changes = 1;
    m_draft.clear();
    load(f, m_password);
    if (m_state == s("open") && keepDraft()) Drafts::drop(from);
    emit modifiedChanged();
}

void Reader::dropDraft()
{
    Drafts::drop(m_draft);
    m_draft.clear();
    emit modifiedChanged();
}

void Reader::forget()
{
    m_aside.stop();
    m_saved = m_changes;
    Drafts::drop(Drafts::mine(m_path, s(".pdf")));
    emit modifiedChanged();
}

static QString placesFile() { return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + s("/.local/state")) + s("/symbiote/reader.json"); }
static QJsonObject places()
{
    QFile f(placesFile());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

void Reader::stay(const QVariantMap &place)
{
    if (m_state != s("open")) return;
    QJsonObject all = places();
    QJsonObject one = QJsonObject::fromVariantMap(place);
    one[s("when")] = QDateTime::currentSecsSinceEpoch();
    all[Drafts::key(m_path)] = one;             // what was read is nobody else's business
    while (all.size() > 300) {
        auto old = all.begin();
        for (auto i = all.begin(); i != all.end(); ++i)
            if (i.value().toObject()[s("when")].toDouble() < old.value().toObject()[s("when")].toDouble()) old = i;
        all.erase(old);
    }
    QDir().mkpath(QFileInfo(placesFile()).path());
    QSaveFile f(placesFile());
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(all).toJson(QJsonDocument::Compact)); f.commit(); }
}
QVariantMap Reader::place() const { return places()[Drafts::key(m_path)].toObject().toVariantMap(); }

// ── what is in it ──────────────────────────────────────────────────────────

QVariantList Reader::about()
{
    QVariantList out;
    if (!m_doc) return out;
    const QVariantMap m = m_doc->about();
    const auto row = [&out](const char *what, const QString &is) { if (!is.isEmpty()) out << QVariant(QVariantList{s(what), is}); };
    const QLocale l;
    row("Title", m.value(s("title")).toString());
    row("Author", m.value(s("author")).toString());
    row("About", m.value(s("subject")).toString());
    row("Words", m.value(s("keywords")).toString());
    row("Pages", QString::number(count()));
    const QSizeF z = size(0) * 25.4 / 72;
    row("Page", s("%1 × %2 mm").arg(qRound(z.width())).arg(qRound(z.height())));
    row("Size", l.formattedDataSize(QFileInfo(m_path).size()));
    row("Made", l.toString(m.value(s("creationdate")).toDateTime(), QLocale::ShortFormat));
    row("Changed", l.toString(m.value(s("moddate")).toDateTime(), QLocale::ShortFormat));
    row("With", m.value(s("creator")).toString().isEmpty() ? m.value(s("producer")).toString() : m.value(s("creator")).toString());
    row("Format", s("PDF ") + m.value(s("version")).toString());
    if (m.value(s("locked")).toBool()) row("Locked", s("Yes"));
    QStringList no;
    if (!may(s("copy"))) no << s("copying");
    if (!may(s("print"))) no << s("printing");
    if (!may(s("mark"))) no << s("marking");
    if (!may(s("fill"))) no << s("filling in");
    row("Not let", no.join(s(", ")));
    row("Folder", QFileInfo(m_path).path());
    return out;
}

/** What the book calls it: a roman number, perhaps. */
QString Reader::label(int page) const
{
    const QString l = m_doc ? m_doc->label(page) : QString();
    return l.isEmpty() ? QString::number(page + 1) : l;
}

template<typename T, typename F> static const QList<T> &once(QCache<int, QList<T>> &c, int page, F &&get)
{
    if (QList<T> *l = c.object(page)) return *l;
    auto *l = new QList<T>(get());
    c.insert(page, l);
    return *l;
}
const QList<Pdf::Letter> &Reader::letters(int p) { return once(m_letters, p, [&] { return m_doc ? m_doc->letters(p) : QList<Pdf::Letter>(); }); }
const QList<Pdf::Spot> &Reader::links(int p) { return once(m_links, p, [&] { return m_doc ? m_doc->links(p) : QList<Pdf::Spot>(); }); }
const QList<Pdf::Field> &Reader::fields(int p) { return once(m_fields, p, [&] { return m_doc ? m_doc->fields(p) : QList<Pdf::Field>(); }); }
const QList<Pdf::Mark> &Reader::marks(int p) { return once(m_marks, p, [&] { return m_doc ? m_doc->marks(p) : QList<Pdf::Mark>(); }); }

QList<QRectF> Reader::lines(const QList<Pdf::Letter> &l, int from, int to)
{
    QList<QRectF> out;
    for (int i = qMax(0, from); i < qMin<int>(to, int(l.size())); ++i) {
        const QRectF &b = l[i].box;
        if (!out.isEmpty()) {
            QRectF &o = out.last();
            const double same = qMin(o.bottom(), b.bottom()) - qMax(o.top(), b.top());
            // On the same line, and not in the next column.
            if (same > 0.5 * qMin(o.height(), b.height()) && b.left() > o.left() - b.width() && b.left() < o.right() + 3 * b.height()) { o |= b; continue; }
        }
        out << b;
    }
    return out;
}

QString Reader::plain(const QString &t)
{
    QString out;
    for (const QChar c : t.normalized(QString::NormalizationForm_KD))
        if (!c.isMark() && c != QChar(0xAD)) out += c;
    return out.toCaseFolded();
}

QList<QPair<int, int>> Reader::seek(const QList<Pdf::Letter> &l, const QString &what)
{
    QList<QPair<int, int>> out;
    const QString want = plain(what).simplified();
    if (want.isEmpty()) return out;
    QString all;
    QList<int> of;
    for (int i = 0; i < l.size(); ++i) {
        // A word that goes on in the next line is one word.
        if (l[i].line && (l[i].text == QLatin1String("-") || l[i].text == QChar(0x2010)) && i && i + 1 < l.size()) continue;
        const QString t = plain(l[i].text);
        all += t;
        for (qsizetype k = 0; k < t.size(); ++k) of << i;
        if ((l[i].space || l[i].line) && !all.endsWith(u' ')) { all += u' '; of << i; }
    }
    for (qsizetype at = all.indexOf(want); at >= 0; at = all.indexOf(want, at + want.size()))
        out.append({of[at], of[at + want.size() - 1] + 1});
    return out;
}

void Reader::setWanted(const QString &w)
{
    if (w == m_wanted) return;
    m_wanted = w;
    m_hits.clear();
    m_hit = -1;
    const int round = ++m_round;
    m_searching = m_work && !w.trimmed().isEmpty();
    if (m_work) m_work->drop(this);
    emit foundChanged();
    if (!m_searching) return;
    // A page at a time, each asking for the next, so that it can be left off.
    const int n = count();
    auto page = std::make_shared<std::function<void(int)>>();
    *page = [this, w, round, n, weak = std::weak_ptr(page)](int p) {
        auto again = weak.lock();
        PdfWork::Job j;
        j.who = this;
        j.rank = 9;
        j.what = [this, w, round, n, p, again](Pdf::Document *d) {
            QList<Hit> got;
            int i = p;
            for (const auto start = QDeadlineTimer(25); i < n && !start.hasExpired(); ++i) {
                const auto l = d->letters(i);
                for (const auto &[a, b] : seek(l, w)) got.append({i, lines(l, a, b)});
            }
            QMetaObject::invokeMethod(this, [this, got, i, n, round, again] {
                if (round != m_round) return;
                m_hits += got;
                if (m_hit < 0)
                    for (qsizetype k = 0; k < m_hits.size(); ++k)
                        if (m_hits[k].page >= m_from) { m_hit = int(k); break; }
                m_searching = i < n;
                if (!m_searching && m_hit < 0 && !m_hits.isEmpty()) m_hit = 0;
                emit foundChanged();
                if (m_searching) (*again)(i);
            }, Qt::QueuedConnection);
        };
        if (m_work) m_work->add(std::move(j));
    };
    (*page)(0);
}

void Reader::step(int by)
{
    if (m_hits.isEmpty()) return;
    m_hit = int((qMax(0, m_hit) + by + m_hits.size()) % m_hits.size());
    emit foundChanged();
}

// ── changing it ────────────────────────────────────────────────────────────

void Reader::changed(int page)
{
    ++m_changes;
    ++m_turns[page];
    m_fields.remove(page);
    m_marks.remove(page);
    if (!m_aside.isActive()) m_aside.start();
    emit modifiedChanged();
    emit pageChanged(page);
}

bool Reader::fill(int page, int id, const QString &value)
{
    QString was;
    bool there = false;
    for (const Pdf::Field &f : fields(page)) {
        if (f.id == id) { was = f.value; there = true; }
        // Of a few to choose one from, the one that was chosen is what is put back.
    }
    if (!there || was == value) return there;
    int before = id;
    for (const Pdf::Field &f : fields(page))
        if (f.kind == s("radio") && f.id != id && !f.value.isEmpty() && !value.isEmpty()) before = f.id;
    const auto put = [this, page](int field, const QString &v) {
        if (!m_doc->fill(page, field, v)) return false;
        PdfWork::Job j;
        j.what = [page, field, v](Pdf::Document *d) { d->fill(page, field, v); };
        m_work->add(std::move(j));
        changed(page);
        return true;
    };
    if (!put(id, value)) return false;
    bool radio = false;
    for (const Pdf::Field &f : fields(page)) radio |= f.id == id && f.kind == s("radio");
    m_undo.append({page, [put, id, was, before, radio] { if (radio) put(before, before == id ? QString() : s("1")); else put(id, was); }});
    emit modifiedChanged();
    return true;
}

bool Reader::mark(int page, Pdf::Mark m)
{
    if (!m_doc) return false;
    if (m.name.isEmpty()) m.name = s("symbiote-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_doc->mark(page, m)) return false;
    PdfWork::Job j;
    j.what = [page, m](Pdf::Document *d) { d->mark(page, m); };
    m_work->add(std::move(j));
    m_ours.insert(m.name, m);
    changed(page);
    m_undo.append({page, [this, page, name = m.name] { unmark(page, name); }});
    emit modifiedChanged();
    return true;
}

void Reader::unmark(int page, const QString &name)
{
    if (!m_doc || name.isEmpty() || !m_doc->unmark(page, name)) return;
    PdfWork::Job j;
    j.what = [page, name](Pdf::Document *d) { d->unmark(page, name); };
    m_work->add(std::move(j));
    changed(page);
    // One that came with the file cannot be drawn again as it was.
    if (m_ours.contains(name)) m_undo.append({page, [this, page, m = m_ours.value(name)] { mark(page, m); }});
    else m_undo.append({-1, [this] { emit said(s("What came with the file is put back by closing it without saving")); }});
    emit modifiedChanged();
}

int Reader::undo()
{
    if (m_undo.isEmpty()) return -1;
    const Undo u = m_undo.takeLast();
    const auto rest = m_undo.size();
    u.back();
    // What it does is itself a change that could be undone, and is not meant so.
    while (m_undo.size() > rest) m_undo.removeLast();
    emit modifiedChanged();
    return u.page;
}

// ── drawing ────────────────────────────────────────────────────────────────

/** Light for dark, and the colours the same ones: turned about, and the hue put
 *  back where it was. A blue that is read on white is a light blue on black. */
static void invert(QImage &i)
{
    const auto fit = [](int v) { return 20 + qBound(0, v / 1000, 255) * 235 / 255; };    // not quite black, which is hard to look at for long
    for (int y = 0; y < i.height(); ++y) {
        auto *p = reinterpret_cast<QRgb *>(i.scanLine(y));
        QRgb was = 0, is = 0;
        for (int x = 0; x < i.width(); ++x) {
            if (x && p[x] == was) { p[x] = is; continue; }      // most of a page is paper
            was = p[x];
            const int r = 255 - qRed(was), g = 255 - qGreen(was), b = 255 - qBlue(was);
            is = p[x] = qRgb(fit(-574 * r + 1430 * g + 144 * b), fit(426 * r + 430 * g + 144 * b), fit(426 * r + 1430 * g - 856 * b));
        }
    }
}

void Reader::draw(QObject *who, int slot, const Ask &a, int rank, const Drawn &then)
{
    if (!m_work) return;
    const QString key = a.part.isEmpty() ? s("%1 %2 %3 %4 %5").arg(a.page).arg(m_turns.value(a.page)).arg(a.scale, 0, 'f', 4).arg(a.dark).arg(a.turn) : QString();
    if (!key.isEmpty())
        if (const QImage *i = m_drawn.object(key)) return then(*i, a);
    PdfWork::Job j;
    j.who = who;
    j.slot = slot;
    j.rank = rank + 1;
    j.what = [this, a, key, then, who = QPointer<QObject>(who)](Pdf::Document *d) {
        QImage i = d->draw(a.page, a.scale, a.part);
        if (i.isNull()) return;
        if (i.format() != QImage::Format_RGB32) i = i.convertToFormat(QImage::Format_RGB32);
        if (a.dark) invert(i);
        if (a.turn) i = i.transformed(QTransform().rotate(a.turn));
        QMetaObject::invokeMethod(this, [this, i, a, key, then, who] {
            if (!key.isEmpty()) m_drawn.insert(key, new QImage(i), qMax(1, int(i.sizeInBytes() / 1024)));
            if (who) then(i, a);
        }, Qt::QueuedConnection);
    };
    m_work->add(std::move(j));
}

void Reader::forgetWho(QObject *who) { if (m_work) m_work->drop(who); }
