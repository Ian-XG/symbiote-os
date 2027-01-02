#include "Shelf.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamReader>

static QString s(const char *t) { return QString::fromLatin1(t); }

/* The chosen few, by the name each has in the library, in the order in which
 * they would be missed. Of each the newest is taken, with its `flavour`. */
static const QList<std::pair<QString, QString>> &chosen()
{
    static const QList<std::pair<QString, QString>> l = {
        {s("zimgit-water_en"), s("Water")}, {s("zimgit-medicine_en"), s("Medicine")}, {s("nhs.uk_en_medicines"), s("Medicine")},
        {s("mdwiki_en_all"), s("Medicine")}, {s("wikipedia_en_medicine"), s("Medicine")}, {s("wikipedia_es_medicine"), s("Medicine")},
        {s("zimgit-post-disaster_en"), s("After a disaster")}, {s("zimgit-food-preparation_en"), s("Food")}, {s("zimgit-knots_en"), s("Knots")},
        {s("ifixit_en_all"), s("Repair")}, {s("ifixit_es_all"), s("Repair")}, {s("appropedia_en_all"), s("Living off the grid")}, {s("energypedia_en_all"), s("Living off the grid")},
        {s("wikivoyage_en_all"), s("Travel")}, {s("wikivoyage_es_all"), s("Travel")},
        {s("wikipedia_en_all"), s("Encyclopedia")}, {s("wikipedia_es_all"), s("Encyclopedia")}, {s("wikipedia_en_100"), s("Encyclopedia")}};
    return l;
}

Shelf::Shelf(QObject *parent) : QObject(parent)
{
    connect(&m_fetch, &Fetch::changed, this, &Shelf::jobsChanged);
    connect(&m_fetch, &Fetch::done, this, [this](const QString &id) { if (const Book *b = one(id)) emit said(b->title + s(" is here")); emit changed(); });
    connect(&m_curl, &QProcess::finished, this, [this](int code) {
        const QByteArray got = m_curl.readAllStandardOutput();
        const QList<Book> all = code ? QList<Book>() : parse(got);
        if (all.isEmpty()) m_error = m_all.isEmpty() ? s("The list of books could not be brought. It needs a connection, this once") : s("There is no connection. This is the list from ") + since();
        else {
            m_error.clear();
            m_all = all;
            QDir().mkpath(QFileInfo(list()).path());
            QSaveFile f(list());
            if (f.open(QIODevice::WriteOnly)) { f.write(got); f.commit(); }
        }
        emit changed();
    });
    load();
}

QString Shelf::folder() { return qEnvironmentVariable("XDG_DATA_HOME", QDir::homePath() + s("/.local/share")) + s("/symbiote/library"); }
QString Shelf::list() { return qEnvironmentVariable("XDG_CACHE_HOME", QDir::homePath() + s("/.cache")) + s("/symbiote/library.xml"); }

QString Shelf::since() const
{
    const QFileInfo f(list());
    return f.exists() ? QLocale(QLocale::English).toString(f.lastModified().date(), s("d MMMM")) : QString();
}

void Shelf::load()
{
    QFile f(list());
    if (f.open(QIODevice::ReadOnly)) m_all = parse(f.readAll());
    emit changed();
}

void Shelf::ask()
{
    if (asking()) return;
    m_error.clear();
    m_curl.start(s("curl"), {s("-fsSL"), s("--compressed"), s("--max-time"), s("120"), s("-A"), s("Symbiote-OS"),
                             qEnvironmentVariable("SYMBIOTE_BOOKS", s("https://library.kiwix.org/catalog/v2/entries?count=-1&lang=eng,spa"))});
    emit changed();
}

QList<Shelf::Book> Shelf::parse(const QByteArray &feed)
{
    QList<Book> out;
    QXmlStreamReader x(feed);
    Book b;
    bool in = false;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        const auto n = x.name();
        if (t == QXmlStreamReader::StartElement) {
            if (n == u"entry") { in = true; b = {}; continue; }
            if (!in) continue;
            if (n == u"link") {
                const auto a = x.attributes();
                if (a.value(s("type")) == u"application/x-zim") {
                    b.url = a.value(s("href")).toString();
                    b.size = a.value(s("length")).toLongLong();
                    if (b.url.endsWith(s(".meta4"))) b.url.chop(6);
                }
                continue;
            }
            if (n == u"author" || n == u"publisher") { x.skipCurrentElement(); continue; }
            QString *to = n == u"id" ? &b.id : n == u"name" ? &b.name : n == u"title" ? &b.title : n == u"summary" ? &b.about : n == u"language" ? &b.lang
                : n == u"updated" ? &b.date : n == u"flavour" ? &b.kind : nullptr;
            if (to) *to = x.readElementText(QXmlStreamReader::SkipChildElements).simplified();
            else if (n == u"tags") b.pictures = !x.readElementText(QXmlStreamReader::SkipChildElements).contains(s("_pictures:no"));
        } else if (t == QXmlStreamReader::EndElement && n == u"entry") {
            in = false;
            // Its name becomes a file here.
            const QString file = fileOf(b);
            if (b.id.isEmpty() || !b.url.startsWith(s("https://")) || !file.endsWith(s(".zim")) || file.startsWith(u'.')) continue;
            b.date = b.date.left(10);
            out << b;
        }
    }
    return out;
}

const Shelf::Book *Shelf::one(const QString &id) const
{
    for (const Book &b : m_all) if (b.id == id) return &b;
    return nullptr;
}

void Shelf::search(const QString &words, const QString &lang)
{
    m_words = words.simplified().toLower();
    m_lang = lang;
    emit changed();
}

QVariantList Shelf::found() const
{
    QVariantList out;
    const auto put = [&](const Book &b, const QString &kind) {
        const QString file = folder() + u'/' + fileOf(b);
        const bool here = QFileInfo::exists(file);
        out << QVariantMap{{s("id"), b.id}, {s("name"), b.name}, {s("title"), b.title}, {s("about"), b.about}, {s("lang"), b.lang}, {s("kind"), kind},
                           {s("flavour"), b.kind}, {s("size"), double(b.size)}, {s("date"), b.date}, {s("here"), here}, {s("file"), file},
                           {s("part"), double(QFileInfo(Fetch::part(file)).size())}};
    };
    const auto fits = [this](const Book &b) { return m_lang.isEmpty() || b.lang.contains(m_lang); };
    if (m_words.isEmpty()) {
        for (const auto &[name, kind] : chosen())
            for (const Book &b : m_all)
                if (b.name == name && fits(b)) put(b, kind);
        return out;
    }
    const QStringList each = m_words.split(u' ');
    for (const Book &b : m_all) {
        const QString all = (b.title + u' ' + b.about + u' ' + b.name).toLower();
        bool ok = fits(b);
        for (const QString &w : each) ok = ok && all.contains(w);
        if (ok) put(b, {});
        if (out.size() >= 150) break;
    }
    return out;
}

QVariantList Shelf::mine() const
{
    QVariantList out;
    for (const QFileInfo &f : QDir(folder()).entryInfoList({s("*.zim")}, QDir::Files, QDir::Name)) {
        QString title = f.completeBaseName();
        for (const Book &b : m_all) if (fileOf(b) == f.fileName()) title = b.title;
        out << QVariantMap{{s("title"), title}, {s("file"), f.filePath()}, {s("size"), double(f.size())}};
    }
    return out;
}

QString Shelf::get(const QString &id)
{
    const Book *b = one(id);
    if (!b) return s("It is not in the list any more");
    return m_fetch.add({id, b->url, folder() + u'/' + fileOf(*b), b->url + s(".sha256"), b->size});
}

void Shelf::forget(const QString &id)
{
    m_fetch.stop(id, true);
    if (const Book *b = one(id); b && !m_fetch.jobs().contains(id)) QFile::remove(Fetch::part(folder() + u'/' + fileOf(*b)));
    emit changed();
}

QString Shelf::remove(const QString &file)
{
    if (QFileInfo(file).path() != folder()) return s("That is not one of them");
    const bool ok = QFile::remove(file);
    emit changed();
    return ok ? QString() : s("It could not be deleted");
}

QString Shelf::take(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.read(4) != QByteArray::fromHex("5a494d04")) return s("That is not a book of this kind: they end in .zim");
    const QString to = folder() + u'/' + QFileInfo(file).fileName();
    if (QFileInfo::exists(to)) return s("It is here already");
    QDir().mkpath(folder());
    // Gigabytes: not in the way of the window.
    if (f.size() + (100 << 20) > Fetch::room(to)) return s("There is not enough room on the disk");
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, to](int code) {
        p->deleteLater();
        if (code || !QFile::rename(Fetch::part(to), to)) { QFile::remove(Fetch::part(to)); emit failed(s("It could not be copied")); }
        else emit said(QFileInfo(to).completeBaseName() + s(" is here"));
        emit changed();
    });
    p->start(s("cp"), {s("--reflink=auto"), s("--"), file, Fetch::part(to)});
    emit said(s("Copying it here"));
    return {};
}

void Shelf::read(const QString &file)
{
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        const QString url = QString::fromUtf8(p->readAllStandardOutput()).trimmed(), why = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        if (code || !url.startsWith(s("http://127.0.0.1:"))) emit failed(why.isEmpty() ? s("It could not be opened") : why.section(u'\n', -1));
        else emit opened(url);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); emit failed(s("What reads them is not on this system")); } });
    p->start(s("symbiote-library"), {file});
}
