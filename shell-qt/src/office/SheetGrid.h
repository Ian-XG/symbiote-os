#pragma once

#include "Book.h"
#include "SheetPaint.h"

#include <QBasicTimer>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QTimer>

class QMimeData;

/** Marks the references of a formula while it is typed, as the grid outlines them. */
class SheetInk : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    SheetInk(QTextDocument *d, const class SheetGrid *grid) : QSyntaxHighlighter(d), m_grid(grid) {}
protected:
    void highlightBlock(const QString &text) override;
private:
    const SheetGrid *m_grid;
};

/* The sheet as it is seen and worked in. Draws only what is in sight, and
 * keeps selection, keys and the mouse to itself; what is said and asked is up
 * to the window round it. */
class SheetGrid : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(Book *book READ book WRITE setBook NOTIFY bookChanged)
    Q_PROPERTY(QColor ink MEMBER m_ink WRITE setInk NOTIFY inkChanged)
    Q_PROPERTY(QColor paper MEMBER m_paper WRITE setPaper NOTIFY inkChanged)
    Q_PROPERTY(QColor muted MEMBER m_muted WRITE setMuted NOTIFY inkChanged)
    /** References and charts in colours instead of shades. */
    Q_PROPERTY(bool colours MEMBER m_colours WRITE setColours NOTIFY inkChanged)
    Q_PROPERTY(double contentX READ contentX WRITE setContentX NOTIFY moved)
    Q_PROPERTY(double contentY READ contentY WRITE setContentY NOTIFY moved)
    Q_PROPERTY(double contentWidth READ contentWidth NOTIFY moved)
    Q_PROPERTY(double contentHeight READ contentHeight NOTIFY moved)
    Q_PROPERTY(double headLeft READ headLeft NOTIFY moved)
    Q_PROPERTY(double headTop READ headTop CONSTANT)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY moved)
    /** Kept free for what floats at the foot. */
    Q_PROPERTY(double foot MEMBER m_foot)

    Q_PROPERTY(QString where READ where NOTIFY chosen)
    Q_PROPERTY(QString typed READ typed NOTIFY chosen)
    Q_PROPERTY(QVariantMap look READ look NOTIFY chosen)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY counted)
    Q_PROPERTY(QString note READ note NOTIFY chosen)
    Q_PROPERTY(int chart READ chart NOTIFY chosen)
    Q_PROPERTY(QVariantMap chartLook READ chartLook NOTIFY chosen)
    Q_PROPERTY(bool filtered READ filtered NOTIFY chosen)
    Q_PROPERTY(bool frozen READ frozen NOTIFY chosen)

    // What is being typed, in the cell or above.
    Q_PROPERTY(bool typing READ typing NOTIFY typingChanged)
    Q_PROPERTY(QString draft READ draft NOTIFY draftChanged)
    Q_PROPERTY(int caret READ caret NOTIFY draftChanged)
    Q_PROPERTY(QRectF editRect READ editRect NOTIFY editMoved)
    Q_PROPERTY(QFont editFont READ editFont NOTIFY typingChanged)
    Q_PROPERTY(QColor editInk READ editInk NOTIFY typingChanged)
    Q_PROPERTY(QColor editFill READ editFill NOTIFY typingChanged)
    Q_PROPERTY(int editAlign READ editAlign NOTIFY typingChanged)
    Q_PROPERTY(QVariantList offers READ offers NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap hint READ hint NOTIFY draftChanged)

public:
    explicit SheetGrid(QQuickItem *parent = nullptr);
    ~SheetGrid() override;
    void paint(QPainter *p) override;

    Book *book() const { return m_book; }
    void setBook(Book *b);
    void setInk(const QColor &c) { m_ink = c; again(); }
    void setPaper(const QColor &c) { m_paper = c; again(); }
    void setMuted(const QColor &c) { m_muted = c; again(); }
    void setColours(bool on) { m_colours = on; again(); }
    double contentX() const { return m_x; }
    double contentY() const { return m_y; }
    void setContentX(double x);
    void setContentY(double y);
    double contentWidth() const;
    double contentHeight() const;
    double headLeft() const { return m_headLeft; }
    double headTop() const { return HEAD; }
    double zoom() const;
    void setZoom(double z);
    QString where() const;
    QString typed() const;
    QVariantMap look() const;
    QVariantMap stats() const { return m_stats; }
    QString note() const;
    int chart() const { return m_chart; }
    QVariantMap chartLook() const;
    bool filtered() const;
    bool frozen() const;
    bool typing() const { return m_typing; }
    QString draft() const { return m_draft; }
    int caret() const { return m_caret; }
    QRectF editRect() const;
    QFont editFont() const;
    QColor editInk() const;
    QColor editFill() const;
    int editAlign() const;
    QVariantList offers() const { return m_offers; }
    QVariantMap hint() const { return m_hint; }

    // ── typing ─────────────────────────────────────────────────
    /** With what is there, or with what was just typed instead of it. */
    Q_INVOKABLE void beginTyping(const QString &instead = QString(), bool replace = false);
    Q_INVOKABLE void setDraft(const QString &text, int caret);
    /** Into the cell, and on to the next. `all`: into every cell that is chosen. */
    Q_INVOKABLE bool commit(int down, int right, bool all = false);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void takeOffer(int i);
    Q_INVOKABLE void turnRef();
    Q_INVOKABLE void dress(QQuickTextDocument *d);
    /** Arrow keys while a formula waits for a reference. True if they were for that. */
    Q_INVOKABLE bool pointBy(int down, int right, bool extend);

    // ── choosing ───────────────────────────────────────────────
    Q_INVOKABLE QString goTo(const QString &place);
    Q_INVOKABLE void chooseAll();
    Q_INVOKABLE void unselectChart();
    Q_INVOKABLE QString chosenRef() const;

    // ── changing: SheetWork.cpp ────────────────────────────────
    Q_INVOKABLE void setLook(const QString &what, const QVariant &v);
    Q_INVOKABLE void setBorders(const QString &where, int kind, const QColor &c);
    Q_INVOKABLE void setPlaces(int more);
    Q_INVOKABLE void clearCells(bool looks, bool words);
    Q_INVOKABLE void copy(bool cut);
    Q_INVOKABLE void paste(const QString &what = QString());
    Q_INVOKABLE void fillDown();
    Q_INVOKABLE void fillRight();
    Q_INVOKABLE void insertCells(bool rows, bool after = false);
    Q_INVOKABLE void deleteCells(bool rows);
    Q_INVOKABLE void hideCells(bool rows, bool hide);
    Q_INVOKABLE void fitCells(bool rows);
    /** For a file that has no widths of its own. Not a change, so nothing to undo. */
    Q_INVOKABLE void fitAll();
    Q_INVOKABLE void resizeCells(bool rows, double size);
    Q_INVOKABLE void freeze(int how);           // 0 off, 1 at the cell, 2 first row, 3 first column
    Q_INVOKABLE void merge(bool on);
    Q_INVOKABLE void sum(const QString &function = QStringLiteral("SUM"));
    Q_INVOKABLE void now(bool time);
    Q_INVOKABLE void sort(bool down);
    Q_INVOKABLE void toggleFilter();
    Q_INVOKABLE QVariantMap filterOf(int column) const;
    Q_INVOKABLE void setFilter(int column, const QVariantMap &f);
    Q_INVOKABLE void sortFilter(int column, bool down);
    Q_INVOKABLE QVariantMap find(const QString &what, bool back, bool exact, bool here, bool formulas);
    Q_INVOKABLE int replace(const QString &what, const QString &with, bool exact, bool all, bool here);
    Q_INVOKABLE void addRule(const QVariantMap &r);
    Q_INVOKABLE QVariantList rules() const;
    Q_INVOKABLE void removeRule(int i);
    Q_INVOKABLE void setChoices(const QString &list);
    Q_INVOKABLE QVariantList choices() const;
    Q_INVOKABLE void setLink(const QString &to);
    Q_INVOKABLE QString link() const;
    Q_INVOKABLE void toggleLines();
    Q_INVOKABLE void addChart(int kind);
    Q_INVOKABLE void setChart(const QString &what, const QVariant &v);
    Q_INVOKABLE void removeChart();
    Q_INVOKABLE QVariantList chartKinds() const;

signals:
    void bookChanged();
    void inkChanged();
    void moved();
    void chosen();
    void counted();
    void typingChanged();
    void draftChanged();
    /** Put this into the field that is typed in. */
    void draftSet(const QString &text, int caret);
    void editMoved();
    void menuWanted(const QString &what, double x, double y);
    void filterWanted(int column, double x, double y);
    void choicesWanted(double x, double y, double width);
    void linkWanted(const QString &to);
    void said(const QString &text);

protected:
    void geometryChange(const QRectF &now, const QRectF &was) override;
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void timerEvent(QTimerEvent *e) override;

private:
    friend class SheetInk;
    static constexpr double HEAD = 82, STRIP = 24;     // down to the first row, and how high the letters are
    struct Outline { Box box; int sheet = 0; int nth = 0; int from = 0, to = 0; };
    struct Hit { enum What { Nothing, Corner, Column, Row, ColumnEdge, RowEdge, Cell, Handle, Rim, Funnel, ChartBody, ChartCorner } what = Nothing; int r = 0, c = 0, chart = -1; };

    SheetData *sheet() const { return m_book ? m_book->now() : nullptr; }
    SheetCore &core() const { return m_book->core; }
    void again() { update(); emit inkChanged(); }
    void changed();                                     // the book has
    void turned();                                      // another sheet is shown
    void measure();                                     // rows and columns
    void count();
    void choose(int r, int c, bool extend = false, bool add = false);
    void chooseBox(const Box &b, int r, int c);
    Box widened(Box b) const;                           // by merged cells it cuts through
    Box whole() const { return m_sel.isEmpty() ? Box{m_r, m_c, m_r, m_c} : m_sel.last(); }
    /** Only as far as there is anything, for whole columns. */
    Box bounded(const Box &b, bool looks = false) const;
    void show(int r, int c);
    void step(int dr, int dc, bool extend, bool far);
    void travel(int down, int right);                   // inside of what is chosen
    QRectF rectOf(const Box &b) const;
    QPointF corner() const;                             // where the cells that move begin
    int rowAt(double y) const;
    int colAt(double x) const;
    Hit hit(QPointF p) const;
    QRectF chartRect(const Chart &c, bool still, bool fast) const;
    void drag(QPointF p);
    bool waitsForRef() const;
    void point(int r, int c, bool extend);
    void study();                                       // what the draft refers to and could go on with
    Inks inks() const;
    void outline(QPainter &p, const QRectF &q, int nth, bool fill) const;

    // SheetWork.cpp
    template<class F> void eachChosen(F f, bool blanks = true);
    void restyle(const QString &what, const std::function<void(Style &)> &f);
    void fitRows(const Box &b);
    void fill(const Box &from, const Box &to);
    void series(const std::vector<Content> &from, std::vector<Content> &to, bool back, bool across, int r, int c);
    QMimeData *carry(const Box &b) const;
    void putBlock(int r, int c, const std::vector<std::vector<Content>> &block, bool words, bool looks);
    void moveBlock(SheetData &from, const Box &b, SheetData &to, int r, int c);
    void sortBox(const Box &b, int by, bool down);
    void applyFilter(Meta &m) const;
    bool passes(const Filter::Column &f, const SheetData &s, int r, int c, const Box &b) const;

    QPointer<Book> m_book;
    std::unique_ptr<SheetRules> m_rules;
    std::unique_ptr<SheetPainter> m_painter;
    SheetAxis m_rows, m_cols;
    QColor m_ink = Qt::black, m_paper = Qt::white, m_muted = Qt::gray;
    bool m_colours = false;
    double m_x = 0, m_y = 0, m_foot = 0, m_headLeft = 46;
    QList<Box> m_sel;                                   // the last one is grown
    int m_r = 0, m_c = 0;                               // the cell that is typed into
    int m_ar = 0, m_ac = 0, m_er = 0, m_ec = 0;         // where growing began, and is now
    int m_tab = 0;                                      // the column Enter comes back to
    struct Place { double x = 0, y = 0; QList<Box> sel; int r = 0, c = 0; };
    QHash<int, Place> m_places;                         // of the other sheets, by id
    int m_shown = 0;
    QVariantMap m_stats;
    QTimer m_counting;

    bool m_typing = false, m_fresh = false;             // fresh: arrows leave instead of moving the caret
    int m_typeSheet = 0;
    QString m_draft;
    int m_caret = 0;
    QList<Outline> m_outlines;
    int m_pointFrom = -1, m_pointTo = -1;               // the reference that arrows and mouse are changing
    int m_pr = 0, m_pc = 0, m_pr2 = 0, m_pc2 = 0;
    QVariantList m_offers;
    QVariantMap m_hint;

    Hit m_press;
    QPointF m_at, m_from;
    bool m_down = false, m_draggedFar = false;
    double m_size = 0;                                  // being dragged to
    Box m_drop;                                         // where a drag would put it
    bool m_dropping = false;
    QBasicTimer m_edge;
    int m_chart = -1;
    Chart m_chartWas;
    bool m_chartMoving = false;

    struct { int sheet = 0; Box box; bool cut = false, on = false; QString token; } m_taken;
};

/** "B2:D9", "C:C", "All". */
QString boxName(const Box &b);
