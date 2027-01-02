#pragma once

#include <QByteArray>
#include <QCache>
#include <QFile>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>
#include <utility>

/* Maps in one file (PMTiles, version 3) and what its tiles hold (Mapbox Vector
 * Tile, version 2). They come from others: nothing in them is believed before
 * it is looked at. */
namespace Tiles {

struct Entry { quint64 id = 0; quint32 run = 0, length = 0; quint64 offset = 0; };
using Span = std::pair<quint64, quint64>;       // from, and one after the last

struct Header {
    quint64 root = 127, rootLength = 0, meta = 0, metaLength = 0, leaves = 0, leavesLength = 0, data = 0, dataLength = 0, addressed = 0, entries = 0, contents = 0;
    int inner = 2, outer = 2, type = 1, from = 0, to = 0;
    double west = -180, south = -85, east = 180, north = 85;
    bool read(const QByteArray &d);
    QByteArray write() const;
};

/** The number of a tile: its zoom's, along Hilbert's curve. */
quint64 idOf(int z, quint32 x, quint32 y);
void ofId(quint64 id, int &z, quint32 &x, quint32 &y);
/** Nothing when it is not what it says, or larger than `most`. 1 is as it is and 2 gzip. */
QByteArray open(const QByteArray &d, int how, qsizetype most = 48 << 20);
QByteArray close(const QByteArray &d);
bool directory(const QByteArray &d, int how, QList<Entry> &out);
QByteArray directory(const QList<Entry> &e);
/** The one with that tile, or the directory where to look on (`run` is 0), or null. */
const Entry *find(const QList<Entry> &e, quint64 id);
/** A whole file's: the root, and the others when it does not fit there. */
void directories(const QList<Entry> &all, QByteArray &root, QByteArray &leaves);
/** The tiles of an area, in the file's order, for one zoom. */
QList<Span> inside(const QRectF &area, int z);
QList<Span> joined(QList<Span> l);

/** Where that is, with the whole world from 0 to 1 and the north up. */
QPointF toWorld(double lon, double lat);
QPointF fromWorld(const QPointF &p);
/** Metres between two places, along the ground. */
double metres(double lon1, double lat1, double lon2, double lat2);
/** Where the second is from the first, in degrees from the north. */
double bearing(double lon1, double lat1, double lon2, double lat2);

enum Layer : quint8 { Earth, Cover, Use, Water, Buildings, Roads, Bounds, Places, Pois, Other };
struct Feature {
    Layer layer = Other;
    quint8 type = 0;            // 1 points, 2 lines, 3 areas
    qint8 from = 0;             // the zoom it is worth showing from
    bool tunnel = false, bridge = false;
    int rank = 0, width = 0;
    QByteArray kind, detail;
    QString name, english, ref;
    QList<QPointF> points;      // in the tile, from 0 to 1
    QList<int> starts;
    QRectF box;
};
struct Tile { QList<Feature> all; };
/** What somebody looks for even when it has no name. */
bool wanted(const QByteArray &kind);
/** With `words`, only what has a name or a kind somebody looks for. */
bool decode(const QByteArray &d, Tile &out, bool words = false);

class File
{
public:
    explicit File(const QString &path);
    bool good() const { return m_good; }
    const Header &header() const { return m_h; }
    QString path() const { return m_file.fileName(); }
    QByteArray meta();
    /** As it is in the file. `has` says whether there is one, which may be empty. */
    QByteArray raw(quint64 id, bool *has = nullptr);
    /** Every one with something in it, for as long as `each` says so. */
    bool walk(const std::function<bool(const Entry &)> &each);
    QByteArray at(const Entry &e);

private:
    QByteArray bytes(quint64 from, quint64 length);
    std::shared_ptr<QList<Entry>> leaf(const Entry &e);
    QMutex m_lock;
    QFile m_file;
    Header m_h;
    QList<Entry> m_root;
    QCache<quint64, std::shared_ptr<QList<Entry>>> m_leaves{32};
    bool m_good = false;
};

/** All the maps there are, as if they were one. */
class Atlas
{
public:
    Atlas(const QStringList &files, const QString &live);
    /** That one, or what there is of it in one further out; `z` says which. */
    std::shared_ptr<const Tile> get(int &z, quint32 &x, quint32 &y, bool *exact);
    static QString liveName(int z, quint32 x, quint32 y) { return QStringLiteral("/%1-%2-%3").arg(z).arg(x).arg(y); }
    const QList<std::shared_ptr<File>> &files() const { return m_files; }

private:
    QList<std::shared_ptr<File>> m_files;
    QString m_live;
    QMutex m_lock;
    QCache<quint64, std::shared_ptr<const Tile>> m_cache{160};
};

}
