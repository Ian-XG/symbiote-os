#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantList>
#include <QVector>

/* A PDF, as the reader sees it. What knows the format is in a file of its own,
 * symbiote-pdf.so, which only the reader opens: the desktop is this same program
 * and has no use for it. Places are in points, from the top left of the page. */
namespace Pdf {

struct Letter { QRectF box; QString text; bool space = false, line = false; };   // what comes after it
struct Spot { QRectF box; int page = -1; double top = 0; QString url; };
struct Field { int id = 0; QString kind, value, label; QRectF box; QStringList choices; bool lines = false, locked = false; int most = -1; double size = 0; };
/** highlight, underline, strike, note, text or ink; `name` is what it is known by. */
struct Mark { QString kind, text, name; QList<QRectF> boxes; QList<QVector<QPointF>> lines; QColor colour; double width = 2; };

class Document
{
public:
    virtual ~Document() = default;
    /** "" if it is open, "password", or what is wrong. */
    virtual QString open(const QString &path, const QString &password) = 0;
    virtual int pages() const = 0;
    virtual QSizeF size(int page) const = 0;
    virtual QString label(int page) const = 0;
    virtual QImage draw(int page, double scale, const QRect &part) = 0;
    virtual QList<Letter> letters(int page) = 0;
    virtual QList<Spot> links(int page) = 0;
    virtual QList<Field> fields(int page) = 0;
    /** False if it would not take it. */
    virtual bool fill(int page, int id, const QString &value) = 0;
    virtual bool mark(int page, const Mark &m) = 0;
    /** Those that are on it: of each the kind, the words, the name and one box. */
    virtual QList<Mark> marks(int page) = 0;
    virtual bool unmark(int page, const QString &name) = 0;
    /** [{ title, level, page, top }] */
    virtual QVariantList outline() = 0;
    /** { title, author, … } */
    virtual QVariantMap about() = 0;
    /** What its maker lets be done: "copy", "mark", "fill", "print". */
    virtual bool may(const QString &what) const = 0;
    virtual bool save(const QString &to) = 0;
};

} // namespace Pdf

/** The one thing the file has in it that is called by name. */
#define SYMBIOTE_PDF "symbiote_pdf_2"
