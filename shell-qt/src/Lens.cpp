#include "Lens.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QQuickWindow>
#include <QSemaphore>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <cmath>

// ── pictures ───────────────────────────────────────────────────

namespace {

Photos *instance = nullptr;

/** One pass of a box blur along the rows, turned on its side as it is written:
    two passes are both directions and the right way up again. */
QImage smear(const QImage &in, int r)
{
    const int w = in.width(), h = in.height(), n = 2 * r + 1;
    QImage out(h, w, QImage::Format_RGB32);
    const int step = out.bytesPerLine() / 4;
    QRgb *to = reinterpret_cast<QRgb *>(out.bits());
    for (int y = 0; y < h; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(in.constScanLine(y));
        int R = 0, G = 0, B = 0;
        for (int i = -r; i <= r; ++i) {
            const QRgb c = row[std::clamp(i, 0, w - 1)];
            R += qRed(c), G += qGreen(c), B += qBlue(c);
        }
        for (int x = 0; x < w; ++x) {
            to[x * step + y] = qRgb(R / n, G / n, B / n);
            const QRgb a = row[std::min(x + r + 1, w - 1)], b = row[std::max(x - r, 0)];
            R += qRed(a) - qRed(b), G += qGreen(a) - qGreen(b), B += qBlue(a) - qBlue(b);
        }
    }
    return out;
}

struct Colour { float r, g, b; };

/** Bilinear, in logical coordinates whatever the size of the picture. */
Colour look(const QImage &im, float scale, float x, float y)
{
    x = std::clamp(x * scale - 0.5f, 0.0f, im.width() - 1.001f);
    y = std::clamp(y * scale - 0.5f, 0.0f, im.height() - 1.001f);
    const int xi = int(x), yi = int(y);
    const float fx = x - xi, fy = y - yi;
    const QRgb *a = reinterpret_cast<const QRgb *>(im.constScanLine(yi)) + xi;
    const QRgb *b = reinterpret_cast<const QRgb *>(im.constScanLine(std::min(yi + 1, im.height() - 1))) + xi;
    const float w0 = (1 - fx) * (1 - fy), w1 = fx * (1 - fy), w2 = (1 - fx) * fy, w3 = fx * fy;
    return {qRed(a[0]) * w0 + qRed(a[1]) * w1 + qRed(b[0]) * w2 + qRed(b[1]) * w3,
            qGreen(a[0]) * w0 + qGreen(a[1]) * w1 + qGreen(b[0]) * w2 + qGreen(b[1]) * w3,
            qBlue(a[0]) * w0 + qBlue(a[1]) * w1 + qBlue(b[0]) * w2 + qBlue(b[1]) * w3};
}

float ease(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

float mix(float a, float b, float t) { return a + (b - a) * t; }

} // namespace

Photos::Photos(QObject *parent) : QObject(parent) { instance = this; }
Photos *Photos::one() { return instance; }

void Photos::develop(Picture &p, const QImage &image)
{
    p.sharp = image.convertToFormat(QImage::Format_RGB32);
    p.half = p.sharp.scaled(p.sharp.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                 .convertToFormat(QImage::Format_RGB32);
    QImage q = p.half.scaled(p.half.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_RGB32);
    // Three boxes make a bell, near enough.
    for (int i = 0; i < 3; ++i)
        q = smear(smear(q, 3), 3);
    p.soft = q;
    p.serial = ++m_turn;
    emit changed();
}

void Photos::setDesk(const QVariant &image)
{
    const QImage im = image.value<QImage>();
    if (im.width() > 8 && im.height() > 8)
        develop(m_desk, im);
}

void Photos::take(const QString &output)
{
    auto *p = new QProcess(this);
    const int shot = ++m_shot;
    QElapsedTimer clock;
    clock.start();
    p->setProcessChannelMode(QProcess::SeparateChannels);
    connect(p, &QProcess::finished, this, [this, p, clock, shot](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        if (shot != m_shot)
            return;
        QImage im;
        if (how == QProcess::NormalExit && code == 0)
            im.loadFromData(p->readAllStandardOutput(), "PPM");
        if (im.width() > 8 && im.height() > 8)
            develop(m_screen, im);
        else
            dropScreen();
        if (qEnvironmentVariableIsSet("SYMBIOTE_LENS_TIME"))
            qInfo("photo %lld ms", clock.elapsed());
        emit taken();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        dropScreen();
        p->deleteLater();
        emit taken();
    });
    QTimer::singleShot(1500, p, &QProcess::kill);
    p->start(QStringLiteral("grim"), {QStringLiteral("-s"), QStringLiteral("1"), QStringLiteral("-t"),
                                      QStringLiteral("ppm"), QStringLiteral("-o"), output,
                                      QStringLiteral("-")});
}

void Photos::dropScreen()
{
    ++m_shot;
    if (!m_screen.serial)
        return;
    m_screen = {};
    emit changed();
}

// ── glass ──────────────────────────────────────────────────────

Lens::Lens(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    connect(this, &Lens::changed, this, [this] { update(); });
}

void Lens::paint(QPainter *painter)
{
    static const bool timed = qEnvironmentVariableIsSet("SYMBIOTE_LENS_TIME");
    QElapsedTimer clock;
    clock.start();
    const Photos::Picture &pic = Photos::one()->picture(m_screen);
    const int W = std::ceil(width()), H = std::ceil(height());
    if (pic.sharp.isNull() || W < 8 || H < 8 || W > 8000 || H > 8000)
        return;

    const float bleed = m_bleed, w = m_box.width(), h = m_box.height();
    const float bend = m_bend, radius = std::min({float(m_radius), w / 2, h / 2});
    const float midX = w / 2, midY = h / 2, pull = 0.035f * bend;
    const QPointF at = m_box.topLeft();

    /* What each level of the picture comes out as under the words. Faint things
       are left nearly as they are and strong ones held back, so that the
       spider, or somebody's black window, is plainly there and still never
       dark enough to lose a word on. Towards the rim there are no words. */
    const QImage &base = m_screen || m_clarity < 0.5 ? pic.soft : pic.sharp;
    const float scale = float(base.width()) / pic.sharp.width();
    const float paper = m_dark ? 18 : 255;
    const float fade = m_screen ? 0.85f : std::min(1.0f, mix(0.16f, 1.05f, m_clarity));
    const float most = m_screen ? 0.24f : 0.4f;
    float flat[256], open[256];
    for (int i = 0; i < 256; ++i) {
        const float v = std::abs(i - paper) / 255;
        const float held = most * (1 - std::exp(-v / most)) * fade * 255;
        const float free = 0.8f * (1 - std::exp(-v / 0.8f)) * 255;
        flat[i] = i > paper ? paper + held : paper - held;
        open[i] = std::clamp(i > paper ? paper + free : paper - free, 0.0f, 255.0f);
    }

    // As many pixels as the display has: the rim is a line one of them wide.
    const float ratio = window() ? std::clamp(float(window()->effectiveDevicePixelRatio()), 1.0f, 3.0f) : 1.0f;
    QImage out(std::ceil(W * ratio), std::ceil(H * ratio), QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(ratio);
    out.fill(Qt::transparent);

    // The middle, which is flat: the picture laid under a coat of paper.
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF inside(bleed, bleed, w, h);
        p.fillRect(inside, QColor(paper, paper, paper));
        const QRectF from(at.x() + midX * pull, at.y() + midY * pull, w * (1 - pull), h * (1 - pull));
        const QRectF had = from & QRectF(0, 0, pic.sharp.width(), pic.sharp.height());
        const QRectF to(bleed + (had.x() - from.x()) / (1 - pull), bleed + (had.y() - from.y()) / (1 - pull),
                        had.width() / (1 - pull), had.height() / (1 - pull));
        const QRectF part(had.topLeft() * scale, had.size() * scale);
        const QRect whole = part.toAlignedRect().adjusted(-1, -1, 1, 1) & base.rect();
        QImage held = base.copy(whole);
        for (int y = 0; y < held.height(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(held.scanLine(y));
            for (int x = 0; x < held.width(); ++x)
                row[x] = qRgb(int(flat[qRed(row[x])]), int(flat[qGreen(row[x])]), int(flat[qBlue(row[x])]));
        }
        p.drawImage(to, held, part.translated(-whole.topLeft()));
    }

    // And the rim, where it curves, with the shadow outside it.
    const auto sd = [&](float x, float y) {
        const float qx = std::abs(x - midX) - midX + radius, qy = std::abs(y - midY) - midY + radius;
        const float ax = std::max(qx, 0.0f), ay = std::max(qy, 0.0f);
        return std::sqrt(ax * ax + ay * ay) + std::min(std::max(qx, qy), 0.0f) - radius;
    };
    const float deep = 20;
    uchar *const bits = out.bits();
    const qsizetype stride = out.bytesPerLine();
    const int wide = out.width(), down = out.height();
    const auto rows = [&](int first, int last) {
    for (int py = first; py < last; ++py) {
        QRgb *row = reinterpret_cast<QRgb *>(bits + py * stride);
        const float y = (py + 0.5f) / ratio - bleed;
        const bool across = y > radius + deep && y < h - radius - deep;
        for (int px = 0; px < wide; ++px) {
            const float x = (px + 0.5f) / ratio - bleed;
            if (across && x > deep && x < w - deep) {       // on to the other side
                px = std::max(px, int((w - deep + bleed) * ratio) - 1);
                continue;
            }
            const float D = sd(x, y);
            if (D < -deep)
                continue;
            const float body = std::clamp(0.5f - D * ratio, 0.0f, 1.0f);
            float shade = 0;
            if (body < 1)
                shade = 0.085f * std::exp(-std::max(sd(x, y - 5), 0.0f) / 9)
                      * ease(0, 1, (bleed - std::max(D, 0.0f)) / bleed);
            Colour c{0, 0, 0};
            if (body > 0) {
                float nx = sd(x + 0.6f, y) - sd(x - 0.6f, y), ny = sd(x, y + 0.6f) - sd(x, y - 0.6f);
                const float nl = std::sqrt(nx * nx + ny * ny) + 1e-5f;
                nx /= nl, ny /= nl;
                const float E = 1 - std::clamp(-D / deep, 0.0f, 1.0f), E3 = E * E * E;
                const float k = (1 - std::sqrt(std::max(0.0f, 1 - E * E))) * bend * 105;
                const float qx = at.x() + x - nx * k - (x - midX) * pull;
                const float qy = at.y() + y - ny * k - (y - midY) * pull;
                const Colour a = look(base, scale, qx, qy);
                const Colour s = look(m_screen ? pic.half : pic.sharp, m_screen ? 0.5f : 1.0f, qx, qy);
                const float e = ease(0.1f, 0.8f, E), f = ease(0, 0.6f, E);
                const float L = nx * -0.6f + ny * -0.8f;
                const float edge = ease(1.3f, 0.1f, std::abs(D + 0.6f));
                const float hi = ease(1.6f, 0.2f, std::abs(D + 2)) * (0.25f + 0.75f * std::abs(L * L * L));
                const float ink = std::min(1.0f, E3 * 0.07f * (1 - L * 0.5f) * (1 - hi)
                                                 + edge * mix(0.34f, 0.13f, L * L));
                const auto lit = [&](float base, float sharp) {
                    float v = mix(flat[int(base)], open[int(mix(base, sharp, e))], f);
                    v = m_dark ? v * (1 - 0.5f * hi) : v + (255 - v) * hi;
                    return m_dark ? v + (255 - v) * ink : v * (1 - ink);
                };
                c = {lit(a.r, s.r), lit(a.g, s.g), lit(a.b, s.b)};
            }
            row[px] = qRgba(int(c.r * body), int(c.g * body), int(c.b * body),
                            int(255 * (body + shade * (1 - body)) + 0.5f));
        }
    }
    };
    // Each row stands alone, so every core takes some. This one does too, and
    // waits for the rest: nothing of it outlives this function.
    const int parts = std::clamp(QThread::idealThreadCount(), 1, 4);
    QSemaphore done;
    int lent = 0;
    for (int i = 1; i < parts; ++i)
        if (QThreadPool::globalInstance()->tryStart([&, i] {
                rows(down * i / parts, down * (i + 1) / parts);
                done.release();
            }))
            ++lent;
        else
            rows(down * i / parts, down * (i + 1) / parts);
    rows(0, down / parts);
    done.acquire(lent);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter->drawImage(0, 0, out);
    if (timed)
        qInfo("lens %dx%d %.1f ms", W, H, clock.nsecsElapsed() / 1e6);
}
