#pragma once

#include <QAbstractTextDocumentLayout>
#include <QHash>
#include <QTextBlockUserData>
#include <QTextTable>
#include <QVector>

#include "PaperModel.h"

/* Where every line of a document goes.
 *
 * Counted in twentieths of a point, on sheets that lie one below the other
 * without a gap, so that a place on the screen, on paper and in an exported
 * file is the same place. The letters of a paragraph are only measured again
 * when it changes; setting the lines on the pages is quick, and stops as soon
 * as a page begins the way it did before. */

constexpr qreal TWIP = 20;                      // of them in a point

struct PageBox {
    int section = 0, number = 1, inSection = 0;
    qreal top = 0;
    QSizeF size;
    qreal left = 0, right = 0;                  // of the text, from the left edge
    qreal bodyTop = 0, bodyEnd = 0;
    qreal under = 0;                            // taken by the notes at its foot
    QVector<int> notes;
    int from = 0;                               // the first paragraph or table that is seen on it
    // How things stood when the first one of its own began.
    int startAt = -1, startNotes = 0;
    qreal startY = 0, startUnder = 0;
    QVector<int> startNotesHere;
    QHash<int, QVector<int>> counts;
    bool startSoft = false, startLast = false;  // startLast: right under another paragraph
    qreal startAfter = 0, startGap = 0;
    qreal bottom() const { return top + size.height(); }
};

/** What the layout knows about one paragraph. */
class BlockBox : public QTextBlockUserData
{
public:
    struct Line { float top = 0, height = 0, up = 0; };  // up: from its top to its letters
    qreal width = -1;
    QPointF at;                                 // where its first line begins
    qreal top = 0, bottom = 0;                  // with what is painted behind it
    QVector<Line> lines;
    QVector<float> heights;
    QString label;
    QTextCharFormat labelFormat;
    qreal labelAt = 0, push = 0;                // push: how far a wide label moves the first line
    QVector<QPair<int, int>> notes;             // line, number of the text
    // The first line may begin elsewhere than the others, and tabs count from there.
    bool tabs = false, twice = false;
    QList<QTextOption::Tab> firstStops, stops;
};

struct TableBox {
    qreal x = 0, top = 0, bottom = 0, headHeight = 0;
    int heads = 0;
    QVector<qreal> cols;                        // the edges
    struct Row { qreal top = 0, bottom = 0; };
    QVector<Row> rows;
    QVector<QPair<int, qreal>> repeats;         // page, where the headings are again
};

/** How it is to be painted. */
struct PaperLook {
    bool dark = false, marks = false, forPrint = false;
    int from = -1, to = -1;                     // selected
    const QTextTable *table = nullptr;          // cells selected instead
    int row = 0, col = 0, rows = 0, cols = 0;
    QVector<QPair<int, int>> found;             // hits of a search, from and length
    int remark = -1;
    QRectF clip;                                // in the layout's own measure
    int page = 0, pages = 1;                    // what a field says
    int area = 0, areaPage = 0, areaFrom = -1, areaTo = -1;     // written in now: a note, or the head or foot
    bool areaStrip = false;
    QColor ink() const { return dark ? QColor(0xec, 0xec, 0xec) : QColor(Qt::black); }
    QColor sheet() const { return dark ? QColor(0x16, 0x16, 0x16) : QColor(Qt::white); }
    QColor seen(const QColor &c, bool behind = false) const;
};

class PaperLayout : public QAbstractTextDocumentLayout
{
    Q_OBJECT
public:
    PaperLayout(QTextDocument *d, PaperModel *model);

    /** On sheets, or one column of this width. */
    void setSheets(bool on);
    void setWidth(qreal width);
    bool sheets() const { return m_sheets; }
    void again(bool all);                       // all: measure the letters again too

    int pageCount() const override { return int(m_pages.size()); }
    const PageBox &page(int i) const { return m_pages[qBound(0, i, int(m_pages.size()) - 1)]; }
    int pageAt(qreal y) const;
    int pageOf(int pos) const;
    qreal height() const { return m_height; }

    void draw(QPainter *p, const PaintContext &) override;
    /** Text, notes, head and foot of a page. The painter counts in twips from
        the top left corner of the page. */
    void drawPage(QPainter *p, int page, const PaperLook &look);
    void drawFlow(QPainter *p, const PaperLook &look);
    void drawBody(QPainter *p, qreal top, qreal bottom, int from, const PaperLook &look);
    /** The text at the head or foot of a page, and where it goes. */
    int strip(int page, bool foot) const;
    QRectF stripRect(int page, bool foot) const;
    QRectF noteRect(int page, int id) const;

    int hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const override;
    QRectF caret(int pos) const;
    /** The place a line above or below, keeping to `x`. */
    int beside(int pos, int lines, qreal x) const;
    int lineEdge(int pos, bool end) const;
    BlockBox *box(const QTextBlock &b) const;
    const TableBox *tableBox(const QTextTable *t) const;
    /** A picture, by where it is in the text. */
    QRectF objectRect(int pos) const;
    /** The table at a point and which edge of its columns is there, or -1. */
    QTextTable *edgeAt(const QPointF &at, qreal reach, int *edge) const;
    QTextTable *tableAt(const QPointF &at) const;

    QSizeF documentSize() const override { return {m_width, m_height}; }
    QRectF frameBoundingRect(QTextFrame *f) const override;
    QRectF blockBoundingRect(const QTextBlock &b) const override;

    /** What is being composed with the keyboard and is not in the text yet. */
    void compose(const QTextBlock &b);
    int noteNumber(int id) const { return m_numbers.value(id); }

signals:
    void placed(qreal from);

protected:
    void documentChanged(int from, int removed, int added) override;
    void resizeInlineObject(QTextInlineObject item, int pos, const QTextFormat &f) override;
    void positionInlineObject(QTextInlineObject, int, const QTextFormat &) override {}
    void drawInlineObject(QPainter *p, const QRectF &r, QTextInlineObject item, int pos, const QTextFormat &f) override;

private:
    struct Flow {
        bool sheets = false;
        int page = 0;
        qreal y = 0;
        bool soft = false;                      // at the top of a page because the last one was full
        qreal head = 0;                         // of a table, on every page
        TableBox *table = nullptr;
        QTextBlock last;
        qreal lastAfter = 0, lastGap = 0;       // all that was left under it; what of that is only space
    };
    QTextTable *outerTable(int pos) const;
    bool together(const QTextBlock &a, const QTextBlock &b) const;
    bool joins(const QTextBlock &a, const QTextBlock &b) const;
    int elementAt(qreal y) const;
    void takeNotes(int page);
    void place(int from, int changedEnd);
    void shape(const QTextBlock &b, BlockBox *box, qreal width);
    void placeBlock(const QTextBlock &b, qreal x, qreal width, Flow &fl);
    void placeTable(QTextTable *t, qreal x, qreal width, Flow &fl, int depth);
    void placeInside(QTextFrame::iterator it, qreal x, qreal width, Flow &fl, int depth);
    qreal placeRow(QTextTable *t, TableBox &tb, int row, qreal x, Flow &fl, int depth);
    void shiftInside(QTextFrame::iterator it, qreal by, int depth);
    qreal chainHeight(QTextBlock b, qreal width);
    void newPage(Flow &fl, bool soft);
    PageBox makePage(int i, int section);
    qreal room(const Flow &fl) const;
    void label(const QTextBlock &b, BlockBox *box);
    void drawBlock(QPainter *p, const QTextBlock &b, const PaperLook &look);
    void drawTable(QPainter *p, QTextTable *t, const PaperLook &look, int depth);
    void drawInside(QPainter *p, QTextFrame::iterator it, const PaperLook &look, int depth);
    int hitInside(QTextFrame::iterator it, const QPointF &at, int depth) const;
    int hitBlock(const QTextBlock &b, const QPointF &at) const;
    int hitTable(QTextTable *t, const QPointF &at, int depth) const;
    int lineAt(const QTextBlock &b, int pos) const;
    qreal noteHeight(int id) const;

    PaperModel *m_model;
    bool m_sheets = false, m_placing = false;
    qreal m_width = 9000, m_height = 0;
    QVector<PageBox> m_pages;
    int m_made = 0;                             // pages made in this round
    PageBox m_was;                              // the last page that was made anew, as it was
    int m_wasAt = -1;
    QVector<int> m_waiting;                     // notes in a row of a table that has no page yet
    int m_section = 0, m_noteCount = 0;
    int m_topLevel = 0;                         // the one being placed
    QHash<int, QVector<int>> m_counts;          // how far each list has counted
    QHash<int, int> m_numbers;                  // of the notes
    QHash<int, TableBox> m_tables;
    QTextBlock m_composing;
    const PaperLook *m_look = nullptr;
};
