#pragma once

#include <QCache>
#include <QMutex>
#include <QProcess>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QUrl>

#include <atomic>

/* Small pictures of films, covers of songs and first pages of PDFs. They are
 * read by symbiote-look, in a place of its own, a few at a time; like those in
 * Thumbs.h they are never kept on the disk. "kind/changed/path". */
class LookProvider : public QQuickAsyncImageProvider
{
public:
    LookProvider() { m_hands.setMaxThreadCount(2); m_kept.setMaxCost(24 << 10); }
    ~LookProvider() override { m_over = true; m_hands.clear(); m_hands.waitForDone(); }

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &want) override
    {
        auto *r = new Response(this, id, want.isValid() ? want : QSize(96, 96));
        m_hands.start(r);
        return r;
    }

private:
    class Response : public QQuickImageResponse, public QRunnable
    {
    public:
        Response(LookProvider *of, const QString &id, const QSize &box) : m_of(of), m_id(id), m_box(box) { setAutoDelete(false); }

        QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
        void cancel() override { m_over = true; }
        void run() override
        {
            const QString key = QStringLiteral("%1x%2/%3").arg(m_box.width()).arg(m_box.height()).arg(m_id);
            if (!m_over && !m_of->had(key, &m_image)) {
                m_image = look();
                if (!m_over) m_of->keep(key, m_image);
            }
            if (m_image.isNull()) m_image = QImage(1, 1, QImage::Format_ARGB32), m_image.fill(Qt::transparent);
            emit finished();
        }

    private:
        QImage look() const
        {
            const QString path = QUrl::fromPercentEncoding(m_id.section(QLatin1Char('/'), 2).toLatin1());
            // What is on a phone or another computer would have to be fetched for it.
            if (path.startsWith(QLatin1String("/run/user/"))) return {};
            QProcess p;
            p.setStandardErrorFile(QProcess::nullDevice());
            p.start(qEnvironmentVariable("SYMBIOTE_LOOK", QStringLiteral("symbiote-look")),
                    {m_id.section(QLatin1Char('/'), 0, 0), path, QString::number(m_box.width()), QString::number(m_box.height())},
                    QIODevice::ReadOnly);
            if (!p.waitForStarted(3000)) return {};
            QByteArray out;
            for (int i = 0; i < 300 && !m_over && !m_of->m_over && out.size() < (32 << 20); ++i) {
                const bool done = p.waitForFinished(50);
                out += p.readAllStandardOutput();
                if (done || p.state() == QProcess::NotRunning) return QImage::fromData(out, "PNG");
            }
            p.kill();
            p.waitForFinished(1000);
            return {};
        }

        LookProvider *m_of;
        const QString m_id;
        const QSize m_box;
        QImage m_image;
        std::atomic_bool m_over{false};
    };

    bool had(const QString &key, QImage *to) { QMutexLocker l(&m_lock); const QImage *i = m_kept.object(key); if (i) *to = *i; return i; }
    void keep(const QString &key, const QImage &i) { QMutexLocker l(&m_lock); m_kept.insert(key, new QImage(i), 1 + int(i.sizeInBytes() >> 10)); }

    std::atomic_bool m_over{false};
    QThreadPool m_hands;
    QMutex m_lock;
    QCache<QString, QImage> m_kept;
};
