#pragma once

#include "Tiles.h"

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QRectF>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <atomic>

/* The maps of this computer: which there are, bringing others, and finding
 * places in them.
 *
 * They are cut out of the map of the world that Protomaps makes every day from
 * OpenStreetMap: only the pieces of an area are asked for. One that is stopped
 * goes on from where it was. */
class Maps : public QObject
{
    Q_OBJECT
    /** [{ file, title, size, to, date, west, south, east, north }], and only their files */
    Q_PROPERTY(QVariantList mine MEMBER m_mine NOTIFY changed)
    Q_PROPERTY(QStringList files MEMBER m_files NOTIFY changed)
    /** What an area takes: { asking, error, date, sizes: [{ to, size }] } */
    Q_PROPERTY(QVariantMap plan MEMBER m_told NOTIFY planChanged)
    /** { state: "coming" | "checking" | "stopped" | "failed", title, had, size, speed, left, error }, or nothing */
    Q_PROPERTY(QVariantMap job MEMBER m_job NOTIFY jobChanged)
    /** Where what is looked at without having it is kept, or "" when it is not. */
    Q_PROPERTY(QString live READ live NOTIFY liveChanged)
    Q_PROPERTY(QString liveError MEMBER m_liveError NOTIFY liveChanged)
    /** [{ name, kind, lon, lat, away }] */
    Q_PROPERTY(QVariantList found MEMBER m_found NOTIFY foundChanged)
    Q_PROPERTY(bool looking MEMBER m_looking NOTIFY foundChanged)
    /** [{ id, name, lon, lat }] */
    Q_PROPERTY(QVariantList pins MEMBER m_pins NOTIFY pinsChanged)

public:
    explicit Maps(QObject *parent = nullptr);
    ~Maps() override;

    static QString folder();
    static QString pinsFile();
    QString live() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE double room() const;
    /** Asks how much an area takes, for each detail. */
    Q_INVOKABLE void ask(double west, double south, double east, double north);
    Q_INVOKABLE void forgetPlan();
    /** Brings the area that was asked about. Nothing, or why not. */
    Q_INVOKABLE QString get(const QString &title, int to);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void goOn();
    Q_INVOKABLE void throwAway();
    Q_INVOKABLE QString remove(const QString &file);
    Q_INVOKABLE QString rename(const QString &file, const QString &title);
    /** One that came another way. */
    Q_INVOKABLE QString take(const QString &file);

    Q_INVOKABLE void look(bool on);
    /** Brings those tiles: [{ z, x, y }]. */
    Q_INVOKABLE void want(const QVariantList &tiles);

    Q_INVOKABLE void find(const QString &words, double lon, double lat);
    /** The closest of a kind: "hospital", "water"… */
    Q_INVOKABLE void near(const QString &what, double lon, double lat);
    /** { lon, lat } when that is what was written: 20.67, -103.35 or 20°40'N 103°21'W */
    Q_INVOKABLE static QVariantMap coordinates(const QString &t);
    Q_INVOKABLE static double metres(double lon1, double lat1, double lon2, double lat2) { return Tiles::metres(lon1, lat1, lon2, lat2); }
    Q_INVOKABLE static double bearing(double lon1, double lat1, double lon2, double lat2) { return Tiles::bearing(lon1, lat1, lon2, lat2); }

    Q_INVOKABLE void pin(const QString &name, double lon, double lat);
    Q_INVOKABLE void namePin(const QString &id, const QString &name);
    Q_INVOKABLE void unpin(const QString &id);
    Q_INVOKABLE QString writeGpx(const QString &file) const;
    Q_INVOKABLE QString readGpx(const QString &file);

    static QString fold(const QString &t);
    /** What there is to find in a map, a line each; false when it is broken. */
    static bool index(Tiles::File &f, const QString &to, const std::atomic<bool> &stop, std::atomic<int> &part);
    static QVariantList search(const QStringList &indexes, const QString &words, const QSet<QByteArray> &kinds, double lon, double lat);
    /** Those pieces, next ones put together when little is between them. */
    static QList<Tiles::Span> pieces(const QList<Tiles::Entry> &e, quint64 gap);

signals:
    void changed();
    void planChanged();
    void jobChanged();
    void liveChanged();
    void foundChanged();
    void pinsChanged();
    void came();
    /** Another map is here, by its file. */
    void added(const QString &file);
    void said(const QString &what);

private:
    using Then = std::function<void(bool good, const QByteArray &d)>;
    using Ready = std::function<void(const QString &error)>;
    static QByteArray config(const QString &url, const QList<Tiles::Span> &l, const QStringList &files = {});
    /** Those bytes of the world's map, one after another. */
    QProcess *bring(const QList<Tiles::Span> &l, Then then);
    void planet(Ready then);
    /** The directories needed for those tiles. */
    void leaves(const QList<Tiles::Entry> &which, std::function<void(bool)> then);
    void askArea();
    void planned(int to);
    void begin();
    void ended(int code);
    void check();
    void failed(const QString &why);
    void tell(const QString &state, const QString &error = {});
    void serve();
    void savePins();
    QString part() const { return folder() + QStringLiteral("/.coming.pmtiles"); }
    QString note() const { return folder() + QStringLiteral("/.coming.json"); }

    QVariantList m_mine, m_found, m_pins;
    QStringList m_files;
    QVariantMap m_told, m_job;
    QString m_liveError;
    bool m_looking = false, m_live = false;

    // the world's
    QString m_url, m_build;
    Tiles::Header m_head;
    QList<Tiles::Entry> m_root;
    QHash<quint64, QList<Tiles::Entry>> m_leaves;
    QList<Ready> m_waiting;
    bool m_opening = false;

    // the one asked about
    QRectF m_area;
    QList<Tiles::Entry> m_tiles;
    int m_turn = 0;

    // the one that comes
    QProcess m_curl;
    QTimer m_tick;
    QElapsedTimer m_since;
    QList<Tiles::Span> m_pieces;
    QString m_from, m_title;
    qint64 m_start = 0, m_size = 0, m_first = 0;
    int m_again = 0;
    bool m_stopped = false;
    std::atomic<bool> m_quit{false};
    std::atomic<int> m_part{0};

    // what is looked at
    QVariantList m_want;
    bool m_serving = false;
    int m_search = 0;
    QThreadPool m_pool;
};
