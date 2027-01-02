#pragma once

#include "Tiles.h"

#include <QColor>
#include <QImage>
#include <QQuickItem>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

/* A map that is moved with the hand, drawn in ink and paper.
 *
 * What is seen and some more around it is drawn in one go, away from the
 * window, and that picture follows the hand until the next one is ready. */
class MapView : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QStringList files MEMBER m_files NOTIFY sourceChanged)
    Q_PROPERTY(QString live MEMBER m_live NOTIFY sourceChanged)
    Q_PROPERTY(double lon READ lon NOTIFY moved)
    Q_PROPERTY(double lat READ lat NOTIFY moved)
    Q_PROPERTY(double zoom READ zoom NOTIFY moved)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY lookChanged)
    Q_PROPERTY(QColor paper MEMBER m_paper NOTIFY lookChanged)
    Q_PROPERTY(QString face MEMBER m_face NOTIFY lookChanged)
    Q_PROPERTY(double radius MEMBER m_radius NOTIFY lookChanged)
    /** Changes every time something moves: for what is put on top. */
    Q_PROPERTY(int step READ step NOTIFY moved)
    /** How many metres a point of the screen is, in the middle. */
    Q_PROPERTY(double metre READ metre NOTIFY moved)
    Q_PROPERTY(bool drawing READ drawing NOTIFY drawn)
    /** The furthest in there is something for here, when what is seen has less detail than asked. */
    Q_PROPERTY(bool rough MEMBER m_rough NOTIFY drawn)

public:
    struct Label { QString name; QByteArray kind; QPointF world; QRectF box; int counts = 0; };
    struct Job {
        std::shared_ptr<Tiles::Atlas> atlas;
        QPointF centre;
        double zoom = 2, dpr = 1;
        int w = 0, h = 0;
        QColor ink, paper;
        QString face;
    };
    struct Frame {
        QImage image;
        QPointF centre;
        double zoom = 0;
        int w = 0, h = 0;
        QList<Label> labels, towns;
        QVariantList missing;
        bool rough = false;
    };
    static Frame draw(const Job &j);

    explicit MapView(QQuickItem *parent = nullptr);
    ~MapView() override;

    double lon() const { return Tiles::fromWorld(m_centre).x(); }
    double lat() const { return Tiles::fromWorld(m_centre).y(); }
    double zoom() const { return m_zoom; }
    int step() const { return m_step; }
    double metre() const;
    bool drawing() const { return m_running; }

    Q_INVOKABLE void go(double lon, double lat, double zoom);
    /** So that all of it is seen. */
    Q_INVOKABLE void show(double west, double south, double east, double north);
    Q_INVOKABLE void pan(double dx, double dy);
    Q_INVOKABLE void zoomAt(double by, double x, double y);
    Q_INVOKABLE QPointF toScreen(double lon, double lat) const;
    Q_INVOKABLE QPointF toPlace(double x, double y) const;
    /** What is written there, { name, kind, lon, lat }, or nothing. */
    Q_INVOKABLE QVariantMap at(double x, double y) const;
    /** The largest town in that piece of the window, or "". */
    Q_INVOKABLE QString title(double x, double y, double w, double h) const;
    /** To look again for what was missing. */
    Q_INVOKABLE void again();

signals:
    void sourceChanged();
    void lookChanged();
    void moved();
    void drawn();
    void missing(const QVariantList &tiles);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    void itemChange(ItemChange c, const ItemChangeData &d) override;

private:
    void place(QPointF centre, double zoom);
    void plan();
    void begin();

    QStringList m_files;
    QString m_live, m_face;
    double m_radius = 0;
    QColor m_ink = Qt::black, m_paper = Qt::white;
    QPointF m_centre{0.5, 0.42};
    double m_zoom = 1.6;
    int m_step = 0;
    std::shared_ptr<Tiles::Atlas> m_atlas;
    Frame m_frame;
    bool m_running = false, m_dirty = false, m_new = false, m_rough = false;
    QTimer m_wait;
    QThreadPool m_pool;
};
