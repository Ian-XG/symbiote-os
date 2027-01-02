#pragma once

#include "../apps/FileJob.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>

/* What somebody had in Windows or on a Mac, brought into this home.
 *
 * It is looked for on the drives that are open: a folder Users, and in it the
 * people. From each of them their own folders, also when OneDrive or iCloud has
 * taken them to itself, and the bookmarks of their browsers, which become one file
 * that any browser reads. Nothing over there is changed, and nothing that is
 * here is replaced: see FileJob's Gather. */
class MoveIn : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    /** [{ name, path, place, mac, parts: [{ id, t, glyph, to, files, bytes, on }], marks, browsers }]
     *  `files` is -1 until they have been counted. */
    Q_PROPERTY(QVariantList people MEMBER m_people NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY changed)
    Q_PROPERTY(qreal portion MEMBER m_portion NOTIFY changed)
    Q_PROPERTY(QString doing MEMBER m_doing NOTIFY changed)
    /** { files, bytes, same, renamed, online, failed, marks, list, stopped }, or nothing yet */
    Q_PROPERTY(QVariantMap result MEMBER m_result NOTIFY changed)
    /** The system runs from a stick, and forgets. */
    Q_PROPERTY(bool passing READ passing CONSTANT)

public:
    explicit MoveIn(QObject *parent = nullptr);
    ~MoveIn() override;

    struct Mark { QString title, url; qint64 added = 0; QList<Mark> inside; };
    struct Part { QString id, title, glyph, to; QStringList from; bool on = true; };

    bool looking() const { return m_looking > 0; }
    static bool passing();

    /** In these folders, which are where drives are open. */
    Q_INVOKABLE void look(const QStringList &places);
    /** The parts with these ids of the person whose folder it is. */
    Q_INVOKABLE void begin(const QString &person, const QStringList &ids);
    Q_INVOKABLE void stop();

    static bool isMac(const QString &person);
    static QStringList peopleIn(const QString &place);
    static QList<Part> partsOf(const QString &person);
    /** One folder for each browser; `names` is which. */
    static QList<Mark> marksOf(const QString &person, QStringList *names);
    static QByteArray page(const QList<Mark> &marks);
    static int count(const QList<Mark> &marks);

signals:
    void changed();
    void finished();

private:
    void later(const std::function<void()> &what);
    static Mark chromium(const QJsonObject &node);
    static QList<Mark> firefox(const QString &file);
    static QList<Mark> safari(const QByteArray &file);

    QThreadPool m_pool;
    QTimer m_tick;
    QVariantList m_people;
    QVariantMap m_result;
    QString m_doing;
    qreal m_portion = 0;
    bool m_busy = false;
    int m_looking = 0, m_round = 0;
    std::shared_ptr<std::atomic<bool>> m_stop = std::make_shared<std::atomic<bool>>(false);
    struct Going { QMutex lock; std::shared_ptr<FileJob> job; qint64 before = 0, total = 0; };
    std::shared_ptr<Going> m_going = std::make_shared<Going>();
};
