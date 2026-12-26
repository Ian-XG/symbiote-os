#include "Capture.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStandardPaths>

#include <cmath>

void Capture::setDots(qreal d)
{
    m_dots = qBound(0.25, d, 8.0);
    emit loaded();
    update();
}

void Capture::setMarks(const QVariantList &m)
{
    m_marks = m;
    emit marksChanged();
    update();
}

QString Capture::grab(const QString &screen)
{
    QProcess p;
    QStringList args{QStringLiteral("-t"), QStringLiteral("ppm")};
    if (!screen.isEmpty())
        args << QStringLiteral("-o") << screen;
    p.start(QStringLiteral("grim"), args << QStringLiteral("-"));
    if (!p.waitForFinished(8000) || p.exitCode() != 0 || !m_image.loadFromData(p.readAllStandardOutput(), "ppm"))
        return QStringLiteral("The screen could not be captured");
    m_image = m_image.convertToFormat(QImage::Format_RGB32);
    emit loaded();
    update();
    return {};
}

QString Capture::open(const QString &path)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    const QImage i = r.read();
    if (i.isNull())
        return r.errorString();
    m_image = i.convertToFormat(i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    emit loaded();
    update();
    return {};
}

void Capture::paint(QPainter *p)
{
    if (m_image.isNull() || width() < 1)
        return;
    p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p->drawImage(boundingRect(), m_image);
    const qreal s = width() / m_image.width();
    p->scale(s, s);
    for (const QVariant &m : std::as_const(m_marks))
        drawMark(*p, m.toMap(), m_dots, QStringLiteral("Inter"));
}

/* Black with white round it, so that it can be seen on anything. */
void Capture::drawMark(QPainter &p, const QVariantMap &mark, qreal dots, const QString &family)
{
    const QString kind = mark.value(QStringLiteral("kind")).toString();
    const QVariantList raw = mark.value(QStringLiteral("points")).toList();
    QPolygonF at;
    for (int i = 0; i + 1 < raw.size(); i += 2)
        at << QPointF(raw[i].toReal(), raw[i + 1].toReal());
    if (at.isEmpty())
        return;
    const qreal thick = 3 * dots;
    const auto twice = [&](const QPainterPath &path, bool filled = false) {
        for (const bool halo : {true, false}) {
            QPen pen(halo ? Qt::white : Qt::black, thick + (halo ? 3 * dots : 0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(filled && !halo ? Qt::black : Qt::transparent);
            p.drawPath(path);
        }
    };
    const QRectF box = at.size() > 1 ? QRectF(at.first(), at.last()).normalized() : QRectF();
    if (kind == QLatin1String("box")) {
        QPainterPath path;
        path.addRoundedRect(box, 5 * dots, 5 * dots);
        twice(path);
    } else if (kind == QLatin1String("hide")) {
        // Solid. What is only blurred can be read back.
        p.fillRect(box, Qt::black);
    } else if (kind == QLatin1String("arrow") && at.size() > 1) {
        const QPointF a = at.first(), b = at.last();
        const qreal long_ = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (long_ < 1)
            return;
        const QPointF u = (b - a) / long_, n(-u.y(), u.x());
        const qreal head = qMin(long_, 15 * dots);
        const QPointF neck = b - u * head;
        QPainterPath path(a);
        path.lineTo(neck);
        path.moveTo(b);
        path.lineTo(neck + n * head * 0.5);
        path.lineTo(neck - n * head * 0.5);
        path.closeSubpath();
        twice(path, true);
    } else if (kind == QLatin1String("pen")) {
        QPainterPath path(at.first());
        for (int i = 1; i < at.size(); ++i)
            path.quadTo(at[i - 1], (at[i - 1] + at[i]) / 2);
        path.lineTo(at.last());
        twice(path);
    } else if (kind == QLatin1String("text") || kind == QLatin1String("step")) {
        const QString text = mark.value(QStringLiteral("text")).toString();
        if (text.isEmpty())
            return;
        QFont f(family);
        f.setPixelSize(qMax(4, qRound((kind == QLatin1String("step") ? 13 : 16) * dots)));
        f.setWeight(QFont::Medium);
        p.setFont(f);
        const QRectF t = QFontMetricsF(f).boundingRect(QRectF(0, 0, 4000 * dots, 4000 * dots), Qt::AlignLeft | Qt::AlignTop, text);
        QRectF plate;
        if (kind == QLatin1String("step")) {
            const qreal r = 13 * dots;
            plate = QRectF(at.first().x() - r, at.first().y() - r, 2 * r, 2 * r);
        } else {
            plate = QRectF(at.first(), QSizeF(t.width() + 18 * dots, t.height() + 9 * dots));
        }
        const bool step = kind == QLatin1String("step");
        p.setPen(QPen(step ? Qt::white : Qt::black, 1.5 * dots));
        p.setBrush(step ? Qt::black : Qt::white);
        p.drawRoundedRect(plate, step ? plate.width() / 2 : 7 * dots, step ? plate.width() / 2 : 7 * dots);
        p.setPen(step ? Qt::white : Qt::black);
        p.drawText(plate, Qt::AlignCenter, text);
    }
}

QImage Capture::cut(const QRectF &box) const
{
    QRect r = box.isEmpty() ? m_image.rect() : box.toRect().intersected(m_image.rect());
    if (r.isEmpty())
        r = m_image.rect();
    QImage out = m_image.copy(r);
    QPainter p(&out);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.translate(-r.topLeft());
    for (const QVariant &m : m_marks)
        drawMark(p, m.toMap(), m_dots, QStringLiteral("Inter"));
    return out;
}

QVariantMap Capture::save(const QRectF &box) const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty())
        dir = QDir::homePath() + QStringLiteral("/Pictures");
    QDir().mkpath(dir);
    const QString stem = dir + QStringLiteral("/symbiote-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString path = stem + QStringLiteral(".png");
    for (int i = 2; QFile::exists(path); ++i)
        path = stem + QStringLiteral("-%1.png").arg(i);
    if (!cut(box).save(path, "png"))
        return {{"error", QStringLiteral("It could not be saved in %1").arg(dir)}};
    return {{"path", path}};
}

QString Capture::copy(const QRectF &box) const
{
    // wl-copy stays behind to give it out. This program is about to close.
    QByteArray png;
    QBuffer b(&png);
    b.open(QIODevice::WriteOnly);
    cut(box).save(&b, "png");
    QProcess p;
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(QStringLiteral("wl-copy"), {QStringLiteral("--type"), QStringLiteral("image/png")});
    if (!p.waitForStarted(3000))
        return QStringLiteral("It could not be copied");
    p.write(png);
    p.closeWriteChannel();
    p.waitForFinished(5000);
    return p.exitCode() == 0 ? QString() : QStringLiteral("It could not be copied");
}
