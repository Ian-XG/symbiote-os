#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QMap>
#include <QObject>
#include <QVariantMap>

/*
 * What is playing, whichever program plays it, for the sound panel.
 *
 * Players say so themselves on the session's bus (MPRIS 2): ours, browsers,
 * music programs. Nothing is asked again and again; they tell when it changes.
 * One is shown at a time: what plays, or else what played last. The picture of
 * an album is not fetched, because that would tell whoever serves it.
 */
class Playing : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_PROPERTY(bool there READ there NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    /** Who it is by, or else the program. */
    Q_PROPERTY(QString by READ by NOTIFY changed)
    Q_PROPERTY(bool canNext READ canNext NOTIFY changed)
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed)
    Q_PROPERTY(bool canRaise READ canRaise NOTIFY changed)

public:
    explicit Playing(QObject *parent = nullptr);

    bool there() const { return !m_now.isEmpty(); }
    bool playing() const { return now().status == QLatin1String("Playing"); }
    QString title() const { return now().title.isEmpty() ? now().program : now().title; }
    QString by() const { return now().title.isEmpty() ? QString() : now().artist.isEmpty() ? now().program : now().artist; }
    bool canNext() const { return now().next; }
    bool canBack() const { return now().back; }
    bool canRaise() const { return now().raise; }

    Q_INVOKABLE void toggle() { tell(QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("PlayPause")); }
    Q_INVOKABLE void next() { tell(QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Next")); }
    Q_INVOKABLE void back() { tell(QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Previous")); }
    /** Its window, in front. */
    Q_INVOKABLE void raise() { tell(QStringLiteral("org.mpris.MediaPlayer2"), QStringLiteral("Raise")); }

signals:
    void changed();

private slots:
    void owned(const QString &name, const QString &before, const QString &after);
    void news(const QString &face, const QVariantMap &what, const QStringList &gone);

private:
    struct One {
        QString status, title, artist, program;
        bool next = false, back = false, raise = false;
        qint64 since = 0;       // when it last began, the latest the largest
    };
    One now() const { return m_all.value(m_now); }
    void add(const QString &owner);
    void ask(const QString &owner, const QString &face);
    void take(const QString &owner, const QVariantMap &what);
    void choose();
    void tell(const QString &face, const QString &what);

    QMap<QString, One> m_all;   // by who is on the bus, :1.42
    QString m_now;
    qint64 m_count = 0;
};
