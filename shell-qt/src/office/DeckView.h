#pragma once

#include "Deck.h"

#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QTimer>

/** One slide as a picture: at the side, in a chooser, in the show. */
class DeckSlide : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Deck *deck READ deck WRITE setDeck NOTIFY asked)
    Q_PROPERTY(int index MEMBER m_index NOTIFY asked)
    Q_PROPERTY(int layout MEMBER m_layout NOTIFY asked)     // instead: an empty one of this kind
    Q_PROPERTY(QString theme MEMBER m_theme NOTIFY asked)   // instead: the first one of this theme
    /** Draw it before the next frame, not whenever there is time. */
    Q_PROPERTY(bool wait MEMBER m_wait NOTIFY asked)
    /** On the way from this slide to `index`, by `t`: what is on both moves. */
    Q_PROPERTY(int from MEMBER m_from NOTIFY asked)
    Q_PROPERTY(double t MEMBER m_t NOTIFY asked)
public:
    explicit DeckSlide(QQuickItem *parent = nullptr);
    Deck *deck() const { return m_deck; }
    void setDeck(Deck *d);

signals:
    void asked();

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &was) override;
    void itemChange(ItemChange c, const ItemChangeData &d) override;

private:
    QPointer<Deck> m_deck;
    int m_index = 0, m_layout = -1, m_from = -1;
    double m_t = 1;
    QString m_theme, m_key;
    bool m_wait = false, m_busy = false, m_fresh = false;
    QImage m_image;
};

/** A shape small, to choose it by. */
class DeckShape : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QString shape MEMBER m_shape NOTIFY shapeChanged)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY shapeChanged)
public:
    explicit DeckShape(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { connect(this, &DeckShape::shapeChanged, this, [this] { update(); }); }
    void paint(QPainter *p) override;
signals:
    void shapeChanged();

private:
    QString m_shape;
    QColor m_ink;
};

/** Where a slide is worked on. */
class DeckCanvas : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Deck *deck READ deck WRITE setDeck NOTIFY viewChanged)
    /** "", "text", "pen", or the name of a shape to be drawn. */
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY viewChanged)      // 0: all of it
    Q_PROPERTY(double shownZoom READ shownZoom NOTIFY viewChanged)
    Q_PROPERTY(QRectF room READ room WRITE setRoom NOTIFY viewChanged)      // what is not under the panels
    Q_PROPERTY(QRectF slideRect READ slideRect NOTIFY viewChanged)
    Q_PROPERTY(bool cropping READ cropping WRITE setCropping NOTIFY toolChanged)
    Q_PROPERTY(bool snapping MEMBER m_snapping NOTIFY toolChanged)
public:
    explicit DeckCanvas(QQuickItem *parent = nullptr);
    Deck *deck() const { return m_deck; }
    void setDeck(Deck *d);
    QString tool() const { return m_tool; }
    void setTool(const QString &t);
    double zoom() const { return m_zoom; }
    void setZoom(double z);
    double shownZoom() const { return m_scale * .75; }
    QRectF room() const { return m_room; }
    void setRoom(const QRectF &r);
    QRectF slideRect() const;
    bool cropping() const { return m_cropping; }
    void setCropping(bool on);
    Q_INVOKABLE QPointF toSlide(double x, double y) const { return (QPointF(x, y) - m_at) / m_scale; }

signals:
    void viewChanged();
    void toolChanged();
    void menuWanted(double x, double y);
    void pictureWanted(int into);
    void chartWanted();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void updatePolish() override;
    void geometryChange(const QRectF &now, const QRectF &was) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void focusInEvent(QFocusEvent *) override { m_over = true; polish(); }
    void focusOutEvent(QFocusEvent *) override { m_over = true; polish(); }

private:
    enum Act { None, Press, Move, Size, Turn, Knob, End, Band, Draw, Pen, Writing, Pan, Crop, Slip, Column, Row, Cells };
    struct Handle { Act act; int x, y; QPointF at; };           // at: on the item
    struct Guide { QPointF a, b; bool gap; };

    void place(bool centre = false);
    void slideDirty() { m_slide = m_over = true; polish(); }
    QPointF fromSlide(const QPointF &p) const { return p * m_scale + m_at; }
    int hit(const QPointF &p, bool inside) const;
    QVector<Handle> handles() const;
    bool cellAt(const deck::Element &e, const QPointF &p, int *r, int *c) const;
    bool borderAt(const QPointF &p, Act *act, int *which) const;
    void drawOver(QPainter &p);
    QPointF snap(const QRectF &r, bool x, bool y, const QVector<double> &ownX, const QVector<double> &ownY);
    void dragTo(const QPointF &item, Qt::KeyboardModifiers mods);
    void sizeTo(const QPointF &p, Qt::KeyboardModifiers mods);
    int textAt(const QPointF &p) const;
    void toWord(int at);
    void toParagraph(int at);
    void see();

    QPointer<Deck> m_deck;
    QString m_tool;
    double m_zoom = 0, m_scale = 1;
    QPointF m_at, m_pan;
    QRectF m_room;
    bool m_cropping = false, m_snapping = true;
    bool m_slide = true, m_over = true, m_newSlide = false, m_newOver = false;
    QImage m_below, m_above;

    Act m_act = None;
    Handle m_handle{None, 0, 0, {}};
    QPointF m_from, m_fromItem, m_to;
    int m_hit = 0, m_which = 0, m_serial = 0, m_clicks = 0;
    bool m_was = false, m_copy = false;         // m_was: selected already when it was pressed
    QElapsedTimer m_last;
    QVector<QPointF> m_points;
    QVector<Guide> m_guides;
    QString m_hint, m_preedit;
    QTimer m_blink;
    bool m_caretOn = true;
    double m_keepX = -1;
};
