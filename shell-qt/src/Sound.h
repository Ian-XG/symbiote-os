#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>

/*
 * What plays and what listens, for Settings and the tray.
 *
 * Asked of PipeWire with its own tool, which answers in JSON, and only while a
 * page shows it. Media (MediaService.h) keeps the volume of whatever is in use;
 * this is for choosing what is in use, and for finding out why nothing is heard.
 */
class Sound : public QObject
{
    Q_OBJECT
    /** Ask again and again: a page is being looked at. */
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    /** False when the sound system itself does not answer. */
    Q_PROPERTY(bool alive MEMBER m_alive NOTIFY changed)
    /** [{ id, name, title, first, volume, muted, card, ways }], speakers and microphones.
     *  `ways`: [{ index, title, on, plugged }], as speakers or headphones of one card. */
    Q_PROPERTY(QVariantList outputs MEMBER m_outputs NOTIFY changed)
    Q_PROPERTY(QVariantList inputs MEMBER m_inputs NOTIFY changed)
    /** [{ id, title, what, volume, muted }]: programs that are playing. */
    Q_PROPERTY(QVariantList programs MEMBER m_programs NOTIFY changed)
    /** [{ id, title, now, modes: [{ index, title }] }] */
    Q_PROPERTY(QVariantList cards MEMBER m_cards NOTIFY changed)
    /** How loud it is at the microphone, 0 to 1. Only while `listening`. */
    Q_PROPERTY(qreal level MEMBER m_level NOTIFY levelChanged)
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged)
    /** "", "left", "right", "recording" or "playing" */
    Q_PROPERTY(QString trying MEMBER m_trying NOTIFY tryingChanged)

public:
    explicit Sound(QObject *parent = nullptr);
    ~Sound() override;

    bool watching() const { return m_watching; }
    void setWatching(bool on);
    bool listening() const { return m_listening; }
    void setListening(bool on);

    Q_INVOKABLE void look();
    Q_INVOKABLE void use(int id);
    Q_INVOKABLE void setVolume(int id, int percent);
    Q_INVOKABLE void mute(int id, bool on);
    Q_INVOKABLE void setMode(int card, int index);
    /** Speakers or headphones, when one card has both. */
    Q_INVOKABLE void setWay(int card, int index);
    /** A note from one side: "left" or "right". */
    Q_INVOKABLE void tryOut(const QString &side);
    /** Three seconds of the microphone, and then hear them. */
    Q_INVOKABLE void tryIn();

    /** What pw-dump said, as { outputs, inputs, programs, cards }. */
    static QVariantMap read(const QByteArray &json);

signals:
    void changed();
    void watchingChanged();
    void listeningChanged();
    void levelChanged();
    void tryingChanged();

private:
    void act(const QString &tool, const QStringList &args);
    void setTrying(const QString &what);
    void hear();

    bool m_watching = false, m_listening = false, m_alive = true;
    qreal m_level = 0;
    QString m_trying;
    QVariantList m_outputs, m_inputs, m_programs, m_cards;
    QTimer m_again;
    QProcess m_ask, m_mic, m_test;
};
