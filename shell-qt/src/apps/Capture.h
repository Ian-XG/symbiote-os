#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <QVariantList>

/* The picture of the screen, and what is drawn on it. What is seen while
 * drawing and what ends up in the file are painted by the same few lines. */
class Capture : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QSize size READ pixels NOTIFY loaded)
    /** Pixels of the picture to one of the screen's units: how thick a line is. */
    Q_PROPERTY(qreal dots READ dots WRITE setDots NOTIFY loaded)
    /** [{ kind, points: [x, y, …], text }] in pixels of the picture. */
    Q_PROPERTY(QVariantList marks READ marks WRITE setMarks NOTIFY marksChanged)

public:
    explicit Capture(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) {}
    QSize pixels() const { return m_image.size(); }
    qreal dots() const { return m_dots; }
    void setDots(qreal d);
    QVariantList marks() const { return m_marks; }
    void setMarks(const QVariantList &m);
    void paint(QPainter *p) override;

    /** These return why not, or nothing. */
    Q_INVOKABLE QString grab(const QString &screen);
    Q_INVOKABLE QString open(const QString &path);
    /** The part of it in `box`, as a file in Pictures: { path } or { error }. */
    Q_INVOKABLE QVariantMap save(const QRectF &box) const;
    Q_INVOKABLE QString copy(const QRectF &box) const;

    static void drawMark(QPainter &p, const QVariantMap &mark, qreal dots, const QString &family);
    QImage cut(const QRectF &box) const;

signals:
    void loaded();
    void marksChanged();

private:
    QImage m_image;
    QVariantList m_marks;
    qreal m_dots = 1;
};
