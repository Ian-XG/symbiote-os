#pragma once

#include <QPointer>
#include <QQuickPaintedItem>
#include <QTextCursor>

#include <memory>

#include "Paper.h"
#include "PaperLayout.h"

/* The sheets, and the hands on them: painting what is in sight, the mouse,
 * the keyboard and what is composed with it. It is as large as the window and
 * is told how far down it is, so a long document costs no more than a short
 * one. */
class PaperView : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(Paper *paper READ paper WRITE setPaper NOTIFY paperChanged)
    /** 1 is as large as on paper. */
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(qreal scrollX MEMBER m_sx WRITE setScrollX NOTIFY scrolled)
    Q_PROPERTY(qreal scrollY MEMBER m_sy WRITE setScrollY NOTIFY scrolled)
    Q_PROPERTY(qreal roomAbove MEMBER m_above WRITE setAbove NOTIFY scrolled)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY sized)
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY sized)
    /** Of the widest sheet, at a zoom of 1. */
    Q_PROPERTY(qreal sheetWidth READ sheetWidth NOTIFY sheetChanged)
    Q_PROPERTY(qreal sheetHeight READ sheetHeight NOTIFY sheetChanged)
    Q_PROPERTY(bool dark MEMBER m_dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(QRectF caret READ caret NOTIFY caretChanged)
    Q_PROPERTY(bool caretShown READ caretShown NOTIFY caretChanged)
    /** The page in the middle of the window, from 1. */
    Q_PROPERTY(int page READ page NOTIFY scrolled)

public:
    explicit PaperView(QQuickItem *parent = nullptr);
    Paper *paper() const { return m_paper; }
    void setPaper(Paper *p);
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal z);
    void setScrollX(qreal v);
    void setScrollY(qreal v);
    void setAbove(qreal v);
    void setDark(bool on);
    qreal contentHeight() const;
    qreal contentWidth() const;
    qreal sheetWidth() const;
    qreal sheetHeight() const;
    QRectF caret() const { return m_caret; }
    bool caretShown() const;
    int page() const;

    void paint(QPainter *p) override;
    /** The caret goes to a point of the window. */
    Q_INVOKABLE void placeAt(qreal x, qreal y);
    /** How far down one has to be for a page to be at the top. */
    Q_INVOKABLE qreal topOf(int page) const;

signals:
    void paperChanged();
    void zoomChanged();
    void scrolled();
    void sized();
    void sheetChanged();
    void darkChanged();
    void caretChanged();
    /** Come to this height, so that the caret is in sight. */
    void wants(qreal y, qreal x);
    void menuAsked(qreal x, qreal y);
    void linkPressed(const QString &href);
    void escaped();

protected:
    void geometryChange(const QRectF &now, const QRectF &was) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void timerEvent(QTimerEvent *e) override;

private:
    struct Spot { int page = 0; QPointF at; };  // in the layout's measure
    qreal scale() const { return m_zoom / 15; }
    QPointF pageCorner(int i) const;
    Spot spotAt(const QPointF &v) const;
    QPointF viewOf(int page, const QPointF &at) const;
    QRectF areaRect() const;                    // where the text beside the text is, in the layout's measure
    int posAt(const QPointF &v) const;
    void moveTo(int pos, bool keep);
    void follow();
    void fitColumn();
    void locate();
    void measure();
    QSizeF m_sheet;
    void dragTo(const QPointF &v);
    void vertical(int lines, bool keep);
    QRectF pictureRect() const;                 // in the window
    int handleAt(const QPointF &v) const;
    void endCompose(bool take);

    QPointer<Paper> m_paper;
    qreal m_zoom = 1, m_sx = 0, m_sy = 0, m_above = 70, m_x = -1;
    bool m_dark = false, m_pressed = false, m_settling = false;
    QRectF m_caret;
    int m_clicks = 0, m_wordFrom = 0, m_wordTo = 0;
    QPointF m_pressAt, m_dragAt;
    qint64 m_pressWhen = 0;
    int m_scroller = 0;
    // An edge of a table, or a corner of a picture, in the hand.
    QPointer<QTextTable> m_table;
    int m_edge = -1, m_handle = -1;
    qreal m_edgeFrom = 0, m_edgeNow = 0;
    QRectF m_size;
    QTextBlock m_composing;
};

/** The first page of a template, small. */
class PaperThumb : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QString kind MEMBER m_kind WRITE setKind NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark WRITE setDark NOTIFY changed)

public:
    using QQuickPaintedItem::QQuickPaintedItem;
    void setKind(const QString &k) { m_kind = k; m_model.reset(); emit changed(); update(); }
    void setDark(bool on) { m_dark = on; emit changed(); update(); }
    void paint(QPainter *p) override;

signals:
    void changed();

private:
    QString m_kind;
    bool m_dark = false;
    std::unique_ptr<PaperModel> m_model;
};
