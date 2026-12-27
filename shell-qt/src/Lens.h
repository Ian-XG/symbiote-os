#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QVariant>

/* Two pictures for glass to bend: the desktop's own ground, on machines that
 * have no shaders to do it live, and the whole screen as it was the moment a
 * menu opened over somebody else's window. A program cannot see what is behind
 * its own window, and this compositor will not blur it for one, so without the
 * second a menu over a window can only be a plain sheet. */
class Photos : public QObject
{
    Q_OBJECT
    /** Go up with each new picture; 0 while there is none. */
    Q_PROPERTY(int desk READ desk NOTIFY changed)
    Q_PROPERTY(int screen READ screen NOTIFY changed)

public:
    struct Picture {
        QImage sharp;       // one pixel for each logical one
        QImage half;
        QImage soft;        // a quarter, and out of focus
        int serial = 0;
    };

    explicit Photos(QObject *parent = nullptr);
    static Photos *one();

    int desk() const { return m_desk.serial; }
    int screen() const { return m_screen.serial; }
    const Picture &picture(bool screen) const { return screen ? m_screen : m_desk; }

    /** From Item.grabToImage(). */
    Q_INVOKABLE void setDesk(const QVariant &image);
    /** Photograph an output. taken() follows, whether it worked or not. */
    Q_INVOKABLE void take(const QString &output);
    /** Throw it away, and one still being taken: it would have the menu in it. */
    Q_INVOKABLE void dropScreen();

signals:
    void changed();
    void taken();

private:
    void develop(Picture &p, const QImage &image);
    Picture m_desk, m_screen;
    int m_turn = 0;
    int m_shot = 0;
};

/* A piece of glass worked out on the processor, once each time it moves or
 * changes size. The same light and the same bend as shaders/glass.frag. */
class Lens : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(bool screen MEMBER m_screen NOTIFY changed)
    /** Which picture it was, so that a new one is drawn. */
    Q_PROPERTY(int serial MEMBER m_serial NOTIFY changed)
    /** The glass itself in window coordinates; the item is `bleed` larger. */
    Q_PROPERTY(QRectF box MEMBER m_box NOTIFY changed)
    Q_PROPERTY(qreal bleed MEMBER m_bleed NOTIFY changed)
    Q_PROPERTY(qreal radius MEMBER m_radius NOTIFY changed)
    Q_PROPERTY(qreal clarity MEMBER m_clarity NOTIFY changed)
    Q_PROPERTY(qreal bend MEMBER m_bend NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)

public:
    explicit Lens(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    bool m_screen = false, m_dark = false;
    int m_serial = 0;
    QRectF m_box;
    qreal m_bleed = 26, m_radius = 18, m_clarity = 0.4, m_bend = 0.6;
};
