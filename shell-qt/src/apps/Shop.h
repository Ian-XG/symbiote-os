#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQueue>
#include <QStringList>
#include <QVariantList>
#include <QVector>

#include <functional>

/* Programs that do not come with the system: found, put in, kept up to date and
 * taken out again.
 *
 * They come from Flathub through flatpak, into the home of whoever asks. That
 * needs no right over the machine, and each of them is shut in a box of its own
 * that says what it may reach; the window repeats that in words.
 *
 * The list of everything there is comes down once and is read from the disk, so
 * that nothing typed in the search goes over the network. */
class Shop : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool here READ here CONSTANT)
    /** Started from a stick with nowhere to keep things: gone at the next start. */
    Q_PROPERTY(bool forgets READ forgets CONSTANT)
    /** "none" no list yet, "fetching", "reading", "ready" */
    Q_PROPERTY(QString state MEMBER m_state NOTIFY changed)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    /** How many there are to choose from. */
    Q_PROPERTY(int count READ count NOTIFY changed)
    /** What the last search found: [{ id, name, summary, icon }] */
    Q_PROPERTY(QVariantList found MEMBER m_found NOTIFY foundChanged)
    /** What is installed: [{ id, name, summary, icon, version, size, newer }] */
    Q_PROPERTY(QVariantList mine MEMBER m_mine NOTIFY mineChanged)
    Q_PROPERTY(int newer READ newer NOTIFY mineChanged)
    /** What is going on, by id: { what, portion, words } */
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY jobsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY jobsChanged)
    /** About the one being looked at: { id, download, disk, shared, room, may: [..], known } */
    Q_PROPERTY(QVariantMap weight MEMBER m_weight NOTIFY weightChanged)

public:
    explicit Shop(QObject *parent = nullptr);
    ~Shop() override;

    struct Item {
        QString id, ref, name, summary, about, maker, licence, version, icon, runtime, also;
        QStringList shots;
        QStringList opens;      // kinds of files
        bool verified = false;
    };

    bool here() const;
    static bool forgets();
    int count() const { return int(m_items.size()); }
    int newer() const;
    bool busy() const { return !m_queue.isEmpty() || !m_now.id.isEmpty(); }
    QVariantMap jobs() const;

    /** Asks for the list, or reads the one that is here. */
    Q_INVOKABLE void open(bool fresh = false);
    Q_INVOKABLE void search(const QString &words);
    /** All there is to say about one, or nothing when it is not in the list. */
    Q_INVOKABLE QVariantMap item(const QString &id) const;
    Q_INVOKABLE bool has(const QString &id) const { return m_have.contains(id); }
    Q_INVOKABLE void weigh(const QString &id);

    Q_INVOKABLE void install(const QString &id);
    Q_INVOKABLE void remove(const QString &id, bool withData);
    Q_INVOKABLE void update(const QString &id);
    Q_INVOKABLE void updateAll();
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void stopAll();
    /** It put an entry among the programs, for the desktop to start it by. */
    Q_INVOKABLE bool listed(const QString &id) const;
    /** With a file, that file is handed into its box and nothing else. */
    Q_INVOKABLE void run(const QString &id, const QString &file = {});
    /** A package of Debian, into the system itself. In a terminal, because it
     *  takes the password and because what it does should be seen. */
    Q_INVOKABLE static void system(const QString &file);

    /** What to look for when somebody opens an installer meant for another
     *  system: "DiscordSetup-1.2.exe" is Discord. */
    Q_INVOKABLE static QString meant(const QString &file);

    /** What opens this file, into `found`: the ones known to do it well first. */
    Q_INVOKABLE void forFile(const QString &file);
    /** "RAR archive", "PDF document" */
    Q_INVOKABLE static QString kindOf(const QString &file);

    static QVector<Item> read(const QString &folder);
    /** What the box of a program lets it reach, out of its metadata. */
    static QStringList may(const QString &metadata);
    /** How far along, from what flatpak draws; less than 0 when it does not say. */
    static double portion(const QString &drawn, QString *speed = nullptr);
    static QString inWords(const QString &said);

signals:
    void changed();
    void foundChanged();
    void mineChanged();
    void jobsChanged();
    void weightChanged();
    /** The programs of this person are others now. */
    void altered();
    void done(const QString &id, const QString &name, const QString &what);
    void failed(const QString &id, const QString &name, const QString &why);

private:
    struct Job { QString id, what; bool data = false; double portion = 0; QString words = {}; };
    using Then = std::function<void(int code, const QString &out, const QString &err)>;

    void flatpak(const QStringList &args, const Then &then);
    void load();
    void look();
    void add(const Job &job);
    void next();
    void ended(int code);
    QString nameOf(const QString &id) const;
    static QString root();
    static QString lists();

    void show(const QVector<int> &which);
    QString m_state = QStringLiteral("none"), m_error, m_words, m_file, m_last;
    QVector<Item> m_items;
    QHash<QString, int> m_at;
    QHash<QString, QString> m_have;      // id, version
    QVariantList m_found, m_mine;
    QVariantMap m_weight;
    QQueue<Job> m_queue;
    Job m_now;
    QPointer<QProcess> m_run;
    bool m_stopped = false;
    int m_reading = 0;
};
