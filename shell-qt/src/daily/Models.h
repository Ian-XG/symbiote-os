#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <functional>

/* Language models to have on this computer. They are brought, kept and run by
 * Ollama, whose server symbiote-models starts, and talked to in the terminal.
 *
 * What it offers by itself is a short list with the sizes each really has. The
 * rest is found in Hugging Face, where every model is in many sizes. */
class Models : public QObject
{
    Q_OBJECT
    /** "" | "starting" | "ready" | "failed" */
    Q_PROPERTY(QString state MEMBER m_state NOTIFY changed)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    /** What is here: [{ name, title, size, params, quant, running, speed }] */
    Q_PROPERTY(QVariantList mine MEMBER m_mine NOTIFY changed)
    /** The chosen few: [{ group, title, about, params, licence, sizes: [{ name, quant, size }] }] */
    Q_PROPERTY(QVariantList chosen READ chosen CONSTANT)
    /** What was found: [{ repo, title, by, downloads, licence, closed }] */
    Q_PROPERTY(QVariantList found MEMBER m_found NOTIFY foundChanged)
    /** Of a repository, what sizes there are: { repo: [{ name, quant, size }] }, or a word on why not. */
    Q_PROPERTY(QVariantMap sizes MEMBER m_sizes NOTIFY foundChanged)
    Q_PROPERTY(bool asking MEMBER m_asking NOTIFY foundChanged)
    Q_PROPERTY(QString noFound MEMBER m_noFound NOTIFY foundChanged)
    /** By name: { state: "waiting" | "coming" | "checking" | "stopped" | "failed", had, size, speed, left, error } */
    Q_PROPERTY(QVariantMap jobs MEMBER m_jobs NOTIFY jobsChanged)
    /** The one being measured, or taken from a file, or "" */
    Q_PROPERTY(QString busy MEMBER m_busy NOTIFY changed)
    /** { memory, room, kept: whether what is brought stays when it is turned off, half: of downloads that did not end } */
    Q_PROPERTY(QVariantMap machine READ machine NOTIFY changed)

public:
    explicit Models(QObject *parent = nullptr);
    ~Models() override;

    static QVariantList chosen();
    QVariantMap machine() const;

    Q_INVOKABLE void start();
    /** Whether one of that size works here: { v: "yes" | "tight" | "no", t } */
    Q_INVOKABLE static QVariantMap fits(double size, double memory);
    /** Nothing when it is taken on, and else why not. */
    Q_INVOKABLE QString get(const QString &name, double size);
    Q_INVOKABLE void stop(const QString &name);
    Q_INVOKABLE void remove(const QString &name);
    Q_INVOKABLE void find(const QString &words);
    Q_INVOKABLE void look(const QString &repo);
    /** How fast it writes here: it is asked for a sentence. */
    Q_INVOKABLE void measure(const QString &name);
    Q_INVOKABLE QString talk(const QString &name);
    /** One that came another way: a .gguf file. */
    Q_INVOKABLE QString take(const QString &file);
    /** What is left of downloads that did not end. */
    Q_INVOKABLE void sweep();

    static QVariantList sizesOf(const QString &repo, const QByteArray &list);
    /** What a file would be called: lower case, and only what may be in a name. */
    static QString nameFor(const QString &file);
    static QString folder();

signals:
    void changed();
    void foundChanged();
    void jobsChanged();
    void said(const QString &what);

private:
    using Then = std::function<void(int code, const QByteArray &out)>;
    void ask(const QStringList &args, Then then, int seconds = 30);
    void tell(const QString &name, const QVariantMap &what);
    void refresh();
    void next();
    void read();
    void ended();
    qint64 came();
    static QString base();

    struct Want { QString name; qint64 size; };
    QString m_state, m_error, m_noFound, m_busy, m_at;
    QVariantList m_mine, m_found;
    QVariantMap m_jobs, m_sizes, m_speeds;
    QList<Want> m_queue;
    qint64 m_size = 0, m_began = -1;
    QHash<QString, std::pair<qint64, qint64>> m_layers;
    bool m_asking = false, m_stopped = false, m_good = false;
    QString m_why;
    int m_turn = 0;
    QProcess m_pull;
    QByteArray m_line;
    QElapsedTimer m_since, m_told;
};
