#pragma once

#include "DeckModel.h"

#include <QFont>
#include <QPainter>
#include <QTextLayout>

#include <vector>

/* The one way a slide is drawn: on the canvas, at the side, in the show, in a
 * picture and in a PDF. The painter counts in points and does not know which
 * of them it is drawing for. */
namespace deck {

/** Text broken into lines. It is measured finely and without hinting, so that
    a line ends at the same word however large it is looked at. */
class Laid
{
public:
    struct Par {
        std::unique_ptr<QTextLayout> text;
        int start = 0, size = 0;                // in the text as a whole
        QString mark;
        QFont markFont;
        QColor markInk;
        QPointF markAt;                         // its baseline
        bool rtl = false;
    };
    struct Row { int par, line; double x, y, h; };

    std::vector<Par> pars;
    QVector<Row> rows;
    double tall = 0, wide = 0, scale = 1;       // scale: what the letters were shrunk to
    QTransform place;                           // from the text to its element's box

    void draw(QPainter &p) const;
    /** Of a point in the box. */
    int at(const QPointF &q) const;
    QRectF caret(int pos) const;                // in the text's own coordinates, as are these
    QVector<QRectF> marked(int from, int to) const;
    int rowOf(int pos) const;
    int rowStart(int row) const;
    int rowEnd(int row) const;
    /** One line up or down, keeping to `x`. -1: there is none. */
    int beside(int pos, int by, double x) const;
    int next(int pos, bool back, bool word) const;
    QString linkAt(const QPointF &q) const;
    QVector<QPair<QRectF, QString>> links;
};
using LaidP = std::shared_ptr<const Laid>;

/** `raw`: fields as they are stored, for editing. */
LaidP lay(const Scene &in, const Words &words, const Levels &levels, const Words &frame, const QRectF &area, bool raw = false);
LaidP lay(const Scene &in, const Element &e, bool raw = false);

/** Where the lines of a table run once its text is in it, from its corner. */
struct Spread {
    QVector<double> x, y;
    std::vector<LaidP> text;                    // null where nothing is written
    QRectF cell(const Table &t, int r, int c) const;
};
Spread spread(const Scene &in, const Element &e, bool raw = false);

struct Manner {
    bool places = false;                        // show the empty ones, with what belongs there
    int writing = 0;                            // the element whose text is being written
    int without = 0;                            // leave this one out
    bool ground = true;
};
void paintSlide(QPainter &p, const Scene &in, const Manner &how = {});
void paintElement(QPainter &p, const Scene &in, const Element &e, const Manner &how = {});
void paintGround(QPainter &p, const Scene &in);
/** How far outside its box it may draw: shadow, line, arrow heads. */
double spill(const Scene &in, const Element &e);
QImage paintImage(const State &s, int slide, int width, const Manner &how = {});
QByteArray paintPdf(const State &s);
QFont fontFor(const QString &family, double size);
QString numberMark(const QString &kind, int n);
QColor seriesInk(const Scene &in, const Chart &c, int i, bool slice);

} // namespace deck
