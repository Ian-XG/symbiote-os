#pragma once

#include "Player.h"

#include <QImage>
#include <QPointer>
#include <QQuickFramebufferObject>
#include <QQuickItem>

/* Where a film is seen. There are two: with a graphics card the frames never
 * leave it, and without one they are drawn into a picture. */
class Screen : public QQuickFramebufferObject
{
    Q_OBJECT
    Q_PROPERTY(Player *player MEMBER m_player NOTIFY playerChanged)
public:
    explicit Screen(QQuickItem *parent = nullptr);
    ~Screen() override;
    Renderer *createRenderer() const override;
    Player *player() const { return m_player; }
signals:
    void playerChanged();
private:
    QPointer<Player> m_player;
    mutable std::shared_ptr<Core> m_core;
    friend class ScreenRenderer;
};

class SoftScreen : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Player *player READ player WRITE setPlayer NOTIFY playerChanged)
    /** Of its corners; drawn here, as there is no shader without a card. */
    Q_PROPERTY(qreal radius MEMBER m_radius WRITE setRadius)
public:
    explicit SoftScreen(QQuickItem *parent = nullptr);
    ~SoftScreen() override;
    Player *player() const { return m_player; }
    void setPlayer(Player *p);
    void setRadius(qreal r) { if (r != m_radius) { m_radius = r; update(); } }
signals:
    void playerChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    QPointer<Player> m_player;
    std::shared_ptr<Core> m_core;
    Mpv::Render *m_render = nullptr;
    QImage m_frame;
    qreal m_radius = 0;
};
