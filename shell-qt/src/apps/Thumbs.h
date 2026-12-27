#pragma once

#include <QFileInfo>
#include <QImageReader>
#include <QQuickImageProvider>
#include <QUrl>

/* Small pictures of pictures, made off the window's thread and never kept on
 * the disk: what somebody looked at is nobody else's business. */
class ThumbProvider : public QQuickImageProvider
{
public:
    ThumbProvider() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &want) override
    {
        // "changed/path": the time is there so that a new picture is a new address.
        const QString path = QUrl::fromPercentEncoding(id.section(QLatin1Char('/'), 1).toLatin1());
        const QSize box = want.isValid() ? want : QSize(96, 96);
        QImage im;
        if (QFileInfo(path).size() < 60 << 20) {
            QImageReader r(path);
            r.setDecideFormatFromContent(true);
            r.setAutoTransform(true);
            const QSize full = r.size();
            if (full.isValid() && qint64(full.width()) * full.height() < 120000000) {
                if (full.width() > box.width() * 2 || full.height() > box.height() * 2)
                    r.setScaledSize(full.scaled(box * 2, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
                im = r.read();
            }
        }
        if (!im.isNull())
            im = im.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        else
            im = QImage(1, 1, QImage::Format_ARGB32), im.fill(Qt::transparent);
        *size = im.size();
        return im;
    }
};
