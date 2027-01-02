#pragma once

#include <QImage>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQuickImageProvider>
#include <QRectF>
#include <QThreadPool>
#include <QVariantMap>
#include <QVector>

#include <memory>

class QThread;

/* A sheet: the picture as it came, which is never changed, and what was done to it. */
struct Sheet {
    QString file;
    int dpi = 300, turn = 0;            // quarters, as a clock goes
    double tilt = 0;                    // degrees, as a clock goes
    QRectF cut{0, 0, 1, 1};             // of it, before it is turned
    QString look = QStringLiteral("as");   // or "clean", "black"
    bool operator==(const Sheet &o) const { return file == o.file && turn == o.turn && tilt == o.tilt && cut == o.cut && look == o.look; }
};

/** What a scanner can do, out of what scanimage says of it. */
struct ScannerCan {
    QString colour, grey, glass, feeder, both;      // as the scanner calls them
    QString twoOption, twoOn, twoOff;               // both sides, when that is asked apart
    QString modeOption, sourceOption;
    QVector<int> fine;
    double wide = 0, high = 0;                      // mm; 0 is not known
    static ScannerCan read(const QString &said);
};

/** One that answered on the network. */
struct FarScanner { QString name, url; };

/* Paper to pictures and PDF, with a scanner on a cable or on the network. */
class Scanner : public QObject
{
    Q_OBJECT
    /** [{ v, t, far }] */
    Q_PROPERTY(QVariantList scanners READ scanners NOTIFY scannersChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY scannersChanged)
    Q_PROPERTY(QString device READ device WRITE setDevice NOTIFY scannersChanged)
    /** { inks, fines, from, papers }, each [{ v, t }]; empty until the scanner has said. */
    Q_PROPERTY(QVariantMap can READ can NOTIFY canChanged)
    /** { ink, fine, from, paper } */
    Q_PROPERTY(QVariantMap how READ how NOTIFY canChanged)
    Q_PROPERTY(QString why READ why NOTIFY canChanged)
    /** One on a cable that speaks only as a printer does, which printing knows how to reach. */
    Q_PROPERTY(QString closed READ closed NOTIFY scannersChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double part READ part NOTIFY busyChanged)
    /** [{ key, wide, turn, look, cut, shape }]: `key` is what image://sheet/ shows. */
    Q_PROPERTY(QVariantList pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY pagesChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY pagesChanged)
    /** There are sheets that are nowhere else. */
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY pagesChanged)

public:
    explicit Scanner(QObject *parent = nullptr);
    ~Scanner() override;

    QVariantList scanners() const { return m_list; }
    bool looking() const { return m_looking > 0; }
    QString device() const { return m_device; }
    void setDevice(const QString &d);
    QVariantMap can() const { return m_can; }
    QVariantMap how() const { return m_how; }
    QString why() const { return m_why; }
    QString closed() const { return m_closed; }
    bool busy() const { return m_open; }
    double part() const { return m_part; }
    QVariantList pages() const;
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool unsaved() const { return !m_pages.isEmpty() && m_pages != m_saved; }

    Q_INVOKABLE void look();
    /** One that does not say it is there: its address. */
    Q_INVOKABLE void add(const QString &address);
    Q_INVOKABLE void forget(const QString &device);
    Q_INVOKABLE void set(const QString &what, const QString &v);
    Q_INVOKABLE void scan();
    Q_INVOKABLE void stop();

    Q_INVOKABLE void turn(int page, int quarters);
    Q_INVOKABLE void straighten(int page);
    /** Of what is seen, from 0 to 1. */
    Q_INVOKABLE void cut(int page, double x, double y, double w, double h);
    Q_INVOKABLE void uncut(int page);
    /** -1 is all of them. */
    Q_INVOKABLE void wear(int page, const QString &look);
    Q_INVOKABLE void move(int from, int to);
    Q_INVOKABLE void remove(int page);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    /** Take pictures in as sheets. How many were. */
    Q_INVOKABLE int bring(const QStringList &files);

    /** In a PDF they all go; as pictures each in its file. Says saved() when it is. */
    Q_INVOKABLE void save(const QString &path, bool small = false);
    /** "" if it will be: what goes wrong after is said by failed(). */
    Q_INVOKABLE QString print(const QVariantMap &how);
    static QString write(const QVector<Sheet> &pages, const QString &folder, const QString &path, bool small);

    static QImage render(const Sheet &s, const QString &folder, const QSize &into = {});
    /** How much it leans, in degrees. 0 if that cannot be told. */
    static double leaning(const QImage &im);
    static QImage cleaned(const QImage &im, bool black);
    static QByteArray pdf(const QVector<Sheet> &pages, const QString &folder, bool small, QString *why);
    /** What is in an answer of the network to "which scanners are there". */
    static QVector<FarScanner> heard(const QByteArray &packet, const QString &from);
    /** Who is asked to look is gone before the answer, sometimes. */
    static QVector<FarScanner> seek(int ms);
    /** The ones on a cable that are reached through this computer, from this port on. */
    static QVector<FarScanner> onCable(int port);
    /** What is on the cable and speaks that way: its name. */
    static QString speaksAsPrinter(const QString &sys);
    static QString plainly(const QString &error, bool feeder);

signals:
    void scannersChanged();
    void canChanged();
    void busyChanged();
    void pagesChanged();
    /** One more sheet, and which it is. */
    void came(int page);
    void ended(int sheets);
    /** `why` is empty if it went well. */
    void saved(const QString &path, const QString &why);
    void failed(const QString &why);

private:
    QProcess *run(const QStringList &args);
    void list(bool last);
    void ask();
    void settle();
    void writePlaces();
    bool know(const FarScanner &f);
    void listen();
    void take(const QString &file);
    void got(const Sheet &p);
    void change(const std::function<void()> &f);
    void keep();

    QString m_folder, m_places;
    std::unique_ptr<QLockFile> m_lock;
    QVariantList m_list;
    QVector<FarScanner> m_far;
    QString m_device, m_why, m_hope, m_closed;
    ScannerCan m_is;
    QVariantMap m_can, m_how;
    int m_looking = 0, m_asked = 0, m_next = 1, m_came = 0;
    QPointer<QProcess> m_scan;
    QThread *m_seeking = nullptr;
    QString m_said, m_in;
    bool m_stopped = false, m_open = false;
    QThreadPool m_hands;             // one pair: the sheets stay in order
    double m_part = 0;
    QVector<Sheet> m_pages, m_saved;
    QVector<QVector<Sheet>> m_undo, m_redo;
};

/* image://sheet/KEY: a sheet as it is after what was done to it. */
class SheetProvider : public QQuickImageProvider
{
public:
    SheetProvider() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override;
    static QString key(const Sheet &s);
    static Sheet sheet(const QString &key);
    static QString folder;
};
