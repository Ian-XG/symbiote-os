#include "Book.h"
#include "Iwa.h"

#include "SheetPaper.h"
#include "SheetXlsx.h"
#include "Zip.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

static bool isText(const QString &path)
{
    static const QStringList all{"csv", "tsv", "tab", "txt"};
    return all.contains(QFileInfo(path).suffix().toLower());
}

Book::Book(QObject *parent) : OfficeFile(parent)
{
    core.addRaw(QStringLiteral("Sheet 1"));
    connect(this, &OfficeFile::fileChanged, this, &Book::edited);
    connect(this, &OfficeFile::modifiedChanged, this, &Book::edited);
}

void Book::start()
{
    core.clear();
    core.addRaw(QStringLiteral("Sheet 1"));
    m_sheet = 0;
    begin();
    emit replaced();
    emit sheetChanged();
    emit edited();
}

bool Book::plain() const { return isText(path()); }

bool Book::run(const QString &what, const std::function<void()> &f)
{
    core.begin(what);
    f();
    const bool any = core.end();
    if (m_sheet >= int(core.sheets.size())) {
        m_sheet = int(core.sheets.size()) - 1;
        emit sheetChanged();
    }
    if (any) {
        touch();
        emit edited();
    }
    return any;
}

QString Book::read(const QString &path, QStringList *losses)
{
    QFile f(path);
    const bool mac = Iwa::is(path);          // which may be a folder
    if (!mac && !f.open(QIODevice::ReadOnly))
        return f.errorString();
    const QByteArray head = mac ? QByteArray() : f.peek(4);
    QString why;
    if (mac) {
        why = readNumbers(path, core, losses);
    } else if (head.startsWith("PK")) {
        Zip zip;
        const bool open = zip.open(path).isEmpty() && zip.has(QStringLiteral("content.xml"));
        why = open ? readOds(path, core, losses) : readXlsx(path, core, losses);
    } else if (head == QByteArray("\xd0\xcf\x11\xe0", 4)) {
        why = readXls(path, core, losses);
    } else {
        why = readText(f.readAll(), QFileInfo(path).fileName(), core, &m_text, losses);
    }
    if (core.sheets.empty())
        core.addRaw(QStringLiteral("Sheet 1"));
    m_sheet = qBound(0, core.shownSheet, int(core.sheets.size()) - 1);
    while (now()->meta.hidden && m_sheet + 1 < int(core.sheets.size())) ++m_sheet;
    if (now()->meta.hidden) for (m_sheet = 0; now()->meta.hidden; ++m_sheet) {}
    emit replaced();
    emit sheetChanged();
    emit edited();
    return why;
}

QByteArray Book::bytes(const QString &path, QString *why)
{
    core.shownSheet = m_sheet;
    if (path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        return pdfOf(core, why);
    if (isText(path)) {
        TextKind k = m_text;
        if (path != this->path()) {
            k = {};
            const QString e = QFileInfo(path).suffix().toLower();
            if (e != QLatin1String("csv")) k.between = u'\t';
        }
        return writeText(core, *now(), k, why);
    }
    return writeXlsx(core, why);
}

QStringList Book::lostAsText() const
{
    QStringList out;
    if (core.sheets.size() > 1) out << QStringLiteral("All sheets but this one");
    bool formulas = false, looks = false;
    const SheetData *s = now();
    s->each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int, int, Cell &x) { formulas = formulas || x.f; looks = looks || (x.style > 0 && !(core.style(x.style) == [&] { Style k; k.format = core.style(x.style).format; return k; }())); });
    if (formulas) out << QStringLiteral("Formulas; what they gave stays");
    if (looks || !s->meta.merges.isEmpty() || !s->meta.widths.isEmpty() || !s->meta.rules.isEmpty()) out << QStringLiteral("How it looks");
    if (!s->meta.charts.isEmpty()) out << QStringLiteral("Charts");
    return out;
}

QVariantList Book::tabs() const
{
    QVariantList out;
    for (const SheetP &s : core.sheets)
        out << QVariantMap{{"name", s->meta.name}, {"hidden", s->meta.hidden}, {"shade", s->meta.tab ? QVariant(QColor::fromRgba(s->meta.tab)) : QVariant()}};
    return out;
}

void Book::setSheet(int i)
{
    if (i < 0 || i >= int(core.sheets.size()) || i == m_sheet)
        return;
    m_sheet = i;
    emit sheetChanged();
}

void Book::step(bool back)
{
    int id = 0;
    Box b;
    if (!(back ? core.undo(&id, &b) : core.redo(&id, &b)))
        return;
    int to = qMin(m_sheet, int(core.sheets.size()) - 1);
    for (int i = 0; i < int(core.sheets.size()); ++i)
        if (core.sheets[size_t(i)]->id == id && !core.sheets[size_t(i)]->meta.hidden) to = i;
    if (now()->meta.hidden || to != m_sheet) {
        while (core.sheets[size_t(to)]->meta.hidden) to = (to + 1) % int(core.sheets.size());
        m_sheet = to;
        emit sheetChanged();
    }
    touch();
    emit edited();
    if (id) emit went(b.r1, b.c1, b.r2, b.c2);
}
void Book::undo() { step(true); }
void Book::redo() { step(false); }

void Book::addSheet()
{
    run(QStringLiteral("New sheet"), [&] {
        SheetData blank;
        blank.meta.name = QStringLiteral("Sheet %1").arg(core.sheets.size() + 1);
        core.addSheet(core.copySheet(blank), m_sheet + 1);
    });
    setSheet(m_sheet + 1);
}

void Book::copySheet(int i)
{
    if (i < 0 || i >= int(core.sheets.size())) return;
    run(QStringLiteral("Copy of a sheet"), [&] { core.addSheet(core.copySheet(*core.sheets[size_t(i)]), i + 1); });
    m_sheet = i + 1;
    emit sheetChanged();
}

void Book::removeSheet(int i)
{
    int seen = 0;
    for (const SheetP &s : core.sheets) seen += !s->meta.hidden;
    if (i < 0 || i >= int(core.sheets.size()) || (seen < 2 && !core.sheets[size_t(i)]->meta.hidden)) return;
    run(QStringLiteral("Delete a sheet"), [&] { core.removeSheet(i); });
    m_sheet = qMin(i < m_sheet ? m_sheet - 1 : m_sheet, int(core.sheets.size()) - 1);
    while (now()->meta.hidden) m_sheet = (m_sheet + 1) % int(core.sheets.size());
    emit sheetChanged();
}

void Book::moveSheet(int from, int to)
{
    run(QStringLiteral("Move a sheet"), [&] { core.moveSheet(from, to); });
    m_sheet = to;
    emit sheetChanged();
}

QString Book::renameSheet(int i, const QString &name)
{
    if (i < 0 || i >= int(core.sheets.size())) return {};
    const QString why = core.badSheetName(name.trimmed(), i);
    if (why.isEmpty()) run(QStringLiteral("Rename a sheet"), [&] { core.rename(*core.sheets[size_t(i)], name.trimmed()); });
    return why;
}

void Book::hideSheet(int i, bool hide)
{
    int seen = 0;
    for (const SheetP &s : core.sheets) seen += !s->meta.hidden;
    if (i < 0 || i >= int(core.sheets.size()) || (hide && seen < 2)) return;
    run(hide ? QStringLiteral("Hide a sheet") : QStringLiteral("Show a sheet"), [&] {
        Meta m = core.sheets[size_t(i)]->meta;
        m.hidden = hide;
        core.setMeta(*core.sheets[size_t(i)], m);
    });
    if (!hide) m_sheet = i;
    while (now()->meta.hidden) m_sheet = (m_sheet + 1) % int(core.sheets.size());
    emit sheetChanged();
}

void Book::shadeTab(int i, const QColor &c)
{
    if (i < 0 || i >= int(core.sheets.size())) return;
    run(QStringLiteral("Mark a sheet"), [&] {
        Meta m = core.sheets[size_t(i)]->meta;
        m.tab = c.isValid() && c.alpha() ? c.rgb() | 0xff000000u : 0;
        core.setMeta(*core.sheets[size_t(i)], m);
    });
}

QVariantList Book::names() const
{
    QVariantList out;
    for (auto i = core.names.begin(); i != core.names.end(); ++i)
        if (!i->hidden && !i->sheet) out << QVariantMap{{"name", core.nameText.value(i.key())}, {"means", i->means}};
    return out;
}

QString Book::setName(const QString &name, const QString &means)
{
    static const QRegularExpression good(QStringLiteral("^[\\p{L}_\\\\][\\p{L}\\p{N}_.\\\\]{0,254}$")), cell(QStringLiteral("^(\\$?[A-Za-z]{1,3}\\$?[0-9]+|[RrCc]|[Rr][0-9]*[Cc][0-9]*)$"));
    const QString n = name.trimmed(), k = QStringLiteral("0 ") + n.toUpper();
    if (!means.isEmpty() && (!good.match(n).hasMatch() || cell.match(n).hasMatch() || n.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || n.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0))
        return QStringLiteral("A name is made of letters, numbers and _, begins with a letter, and is not that of a cell");
    auto all = core.names;
    auto text = core.nameText;
    if (means.isEmpty()) { all.remove(k); text.remove(k); }
    else { all.insert(k, {means, 0, false}); text.insert(k, n); }
    run(means.isEmpty() ? QStringLiteral("Forget a name") : QStringLiteral("Name cells"), [&] { core.setNames(all, text); });
    return {};
}
