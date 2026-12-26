#pragma once

#include <QFileInfo>
#include <QImageReader>
#include <QObject>
#include <QVariantMap>

/* What Pictures needs to know before it shows one. */
class Pictures : public QObject
{
    Q_OBJECT
public:
    explicit Pictures(QObject *parent = nullptr) : QObject(parent) {}

    /** { ok, error, width, height, format, frames, load } */
    Q_INVOKABLE QVariantMap look(const QString &path) const
    {
        QImageReader r(path);
        r.setDecideFormatFromContent(true);
        r.setAutoTransform(true);
        if (!QFileInfo(path).isReadable())
            return {{"ok", false}, {"error", "It is not there, or you may not look at it"}};
        if (!r.canRead())
            return {{"ok", false}, {"error", "This is not a picture, or not of a kind known here"}};
        QSize s = r.size();
        const bool turned = r.transformation() & QImageIOHandler::TransformationRotate90;
        // One of a billion pixels is a way to fill the memory with a small file.
        if (s.isValid() && qint64(s.width()) * s.height() > 400000000)
            return {{"ok", false}, {"error", "It is too large to show"}};
        QSize load = s;
        if (s.isValid() && qMax(s.width(), s.height()) > 6000)
            load = s.scaled(6000, 6000, Qt::KeepAspectRatio);
        if (turned) {
            s.transpose();
            load.transpose();
        }
        return {{"ok", true}, {"error", ""}, {"width", s.width()}, {"height", s.height()},
                {"loadWidth", load.width()}, {"loadHeight", load.height()},
                {"format", QString::fromLatin1(r.format()).toUpper()},
                {"moves", r.supportsAnimation() && r.imageCount() != 1}};
    }
    /** Endings of every kind that can be read. */
    Q_INVOKABLE QStringList endings() const
    {
        QStringList out;
        for (const QByteArray &f : QImageReader::supportedImageFormats())
            out.append(QString::fromLatin1(f).toLower());
        return out;
    }
};
