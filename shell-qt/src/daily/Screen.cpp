#include "Screen.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QtGui/qguiapplication_platform.h>

#include <cmath>

static QString mark() { return QDir::homePath() + QStringLiteral("/.cache/symbiote/player-card"); }

static void trying(bool now)
{
    if (!now) {
        QFile::remove(mark());
        return;
    }
    QDir().mkpath(QFileInfo(mark()).path());
    QFile f(mark());
    if (f.open(QIODevice::WriteOnly)) f.write("The card's decoder was being looked for. Delete this to have it tried again.\n");
}

/** There is a card, it is what draws, and looking at it did not end the last one. */
static bool decodes()
{
    if (QDir(QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System).isEmpty() || QFile::exists(mark()))
        return false;
    QOpenGLContext *c = QOpenGLContext::currentContext();
    const QByteArray name = c ? reinterpret_cast<const char *>(c->functions()->glGetString(GL_RENDERER)) : "";
    return !name.isEmpty() && !name.contains("llvmpipe") && !name.contains("softpipe");
}

class ScreenRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit ScreenRenderer(Screen *s) : m_screen(s), m_core(s->m_core) {}
    ~ScreenRenderer() override
    {
        if (m_render) m_core->api->renderFree(m_render);
    }
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override { return new QOpenGLFramebufferObject(size); }
    /** There is one at a time of what draws: asked again until the last has gone. */
    void prepare()
    {
        if (!m_render && m_core && m_core->mpv) {
            Mpv::GlInit init{[](void *, const char *name) -> void * {
                QOpenGLContext *c = QOpenGLContext::currentContext();
                return c ? reinterpret_cast<void *>(c->getProcAddress(name)) : nullptr;
            }, nullptr};
            /* With it the card decodes, and what it decoded stays there. What
               finds the card's decoder is a library that has been seen to fall
               over where there is no card, and may with a driver nobody tried:
               if it did the last time, the processor decodes from then on. */
            auto *wayland = decodes() ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
            if (wayland) trying(true);
            Mpv::RenderParam params[] = {{Mpv::PApiType, const_cast<char *>("opengl")}, {Mpv::PGlInit, &init},
                                         {wayland ? Mpv::PWayland : Mpv::PEnd, wayland ? wayland->display() : nullptr}, {Mpv::PEnd, nullptr}};
            const int bad = m_core->api->renderCreate(&m_render, m_core->mpv, params);
            if (wayland) trying(false);
            if (bad < 0) {
                m_render = nullptr;
            } else {
                m_core->api->renderOnUpdate(m_render, [](void *c) { static_cast<Core *>(c)->frame(); }, m_core.get());
                m_core->show(m_screen);
                if (m_screen->player())
                    QMetaObject::invokeMethod(m_screen->player(), &Player::screenReady, Qt::QueuedConnection);
            }
        }
    }
    void render() override
    {
        // It counts on finding everything as it is when there is nobody else.
        QOpenGLFunctions *gl = QOpenGLContext::currentContext()->functions();
        QQuickOpenGLUtils::resetOpenGLState();
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        framebufferObject()->bind();
        prepare();
        if (!m_render) {
            gl->glClearColor(0, 0, 0, 1);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            return;
        }
        m_core->api->renderUpdate(m_render);
        QOpenGLFramebufferObject *f = framebufferObject();
        Mpv::GlFbo to{int(f->handle()), f->width(), f->height(), 0};
        int flip = 0, wait = 0;
        Mpv::RenderParam params[] = {{Mpv::PGlFbo, &to}, {Mpv::PFlipY, &flip}, {Mpv::PBlock, &wait}, {Mpv::PEnd, nullptr}};
        m_core->api->render(m_render, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }
private:
    Screen *m_screen;
    std::shared_ptr<Core> m_core;
    Mpv::Render *m_render = nullptr;
};

Screen::Screen(QQuickItem *parent) : QQuickFramebufferObject(parent) { setMirrorVertically(false); }
Screen::~Screen()
{
    if (m_core) m_core->show(nullptr);
}
QQuickFramebufferObject::Renderer *Screen::createRenderer() const 
{
    if (m_player) m_core = m_player->core();
    return new ScreenRenderer(const_cast<Screen *>(this));
}

SoftScreen::SoftScreen(QQuickItem *parent) : QQuickItem(parent) { setFlag(ItemHasContents); }
SoftScreen::~SoftScreen()
{
    if (!m_render) return;
    m_core->show(nullptr);
    m_core->api->renderFree(m_render);
}

void SoftScreen::setPlayer(Player *p)
{
    if (m_player || !p) return;
    m_player = p;
    m_core = p->core();
    if (m_core->mpv && p->broken().isEmpty()) {
        Mpv::RenderParam params[] = {{Mpv::PApiType, const_cast<char *>("sw")}, {Mpv::PEnd, nullptr}};
        if (m_core->api->renderCreate(&m_render, m_core->mpv, params) < 0) {
            m_render = nullptr;
        } else {
            m_core->api->renderOnUpdate(m_render, [](void *c) { static_cast<Core *>(c)->frame(); }, m_core.get());
            m_core->show(this);
            QMetaObject::invokeMethod(p, &Player::screenReady, Qt::QueuedConnection);
        }
    }
    emit playerChanged();
}

QSGNode *SoftScreen::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const QSize size(qRound(width() * dpr), qRound(height() * dpr));
    if (!m_render || size.isEmpty()) {
        delete node;
        return nullptr;
    }
    m_core->api->renderUpdate(m_render);
    // Rows of sixteen pixels, which is how it is quickest at writing them.
    const int wide = (size.width() + 15) & ~15;
    if (m_frame.size() != QSize(wide, size.height())) {
        m_frame = QImage(wide, size.height(), QImage::Format_RGB32);
        m_frame.fill(Qt::black);
    }
    int wh[2] = {size.width(), size.height()}, wait = 0;
    size_t stride = size_t(m_frame.bytesPerLine());
    m_frame.detach();
    Mpv::RenderParam params[] = {{Mpv::PSwSize, wh}, {Mpv::PSwFormat, const_cast<char *>("bgr0")}, {Mpv::PSwStride, &stride},
                                 {Mpv::PSwPointer, m_frame.bits()}, {Mpv::PBlock, &wait}, {Mpv::PEnd, nullptr}};
    m_core->api->render(m_render, params);
    const int r = qMin(qRound(m_radius * dpr), qMin(size.width(), size.height()) / 2);
    QImage shown = m_frame;
    if (r > 0) {
        // Three numbers were written and the fourth is how solid it is.
        for (int y = 0; y < size.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(m_frame.scanLine(y));
            for (int x = 0; x < size.width(); ++x) line[x] |= 0xff000000;
            const int in = y < r ? r - y : y >= size.height() - r ? y - size.height() + r + 1 : 0;
            if (!in) continue;
            for (int x = 0; x < r; ++x) {
                const qreal far = std::hypot(r - x - 0.5, in - 0.5);
                const int solid = qBound(0, qRound((r - far + 0.5) * 255), 255);
                if (solid == 255) break;
                for (QRgb *c : {line + x, line + size.width() - 1 - x})
                    *c = qPremultiply((*c & 0xffffff) | QRgb(solid) << 24);
            }
        }
        shown = QImage(m_frame.constBits(), m_frame.width(), m_frame.height(), m_frame.bytesPerLine(), QImage::Format_ARGB32_Premultiplied).copy();
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    node->setTexture(window()->createTextureFromImage(shown, r > 0 ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque));
    node->setRect(boundingRect());
    node->setSourceRect(QRectF(0, 0, size.width(), size.height()));
    return node;
}
