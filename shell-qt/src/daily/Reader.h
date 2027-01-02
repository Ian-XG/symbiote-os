#pragma once

#include "Pdf.h"

#include <QCache>
#include <QFileSystemWatcher>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

#include <functional>
#include <memory>

/* The reader: PDF, and what can be made into one on the way in, which is what
 * is scanned (DjVu), drawn (comics) or sent to a printer (PostScript).
 *
 * The file is open twice. One is asked about words, links and forms, and is what
 * gets saved; the other belongs to a thread that draws and searches, so that a
 * page that takes a second to draw is not a second in which nothing answers.
 * Every change is made to both. */
class PdfWork;

/** The first page of a PDF, no larger than that, to the standard output: for symbiote-look. */
int pdfLook(const QString &path, const QSize &box);

class Reader : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path MEMBER m_path NOTIFY stateChanged)
    Q_PROPERTY(QString name READ name NOTIFY stateChanged)
    /** "", "opening", "password", "open" or "failed", and then `why` */
    Q_PROPERTY(QString state MEMBER m_state NOTIFY stateChanged)
    Q_PROPERTY(QString why MEMBER m_why NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY stateChanged)
    /** [{ title, level, page, top }] */
    Q_PROPERTY(QVariantList outline MEMBER m_outline NOTIFY stateChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY modifiedChanged)
    Q_PROPERTY(QString draft MEMBER m_draft NOTIFY modifiedChanged)
    Q_PROPERTY(QString wanted READ wanted WRITE setWanted NOTIFY foundChanged)
    Q_PROPERTY(bool searching MEMBER m_searching NOTIFY foundChanged)
    Q_PROPERTY(int found READ found NOTIFY foundChanged)
    /** Which of them one is at, from 0; -1 for none. */
    Q_PROPERTY(int hit MEMBER m_hit NOTIFY foundChanged)

public:
    explicit Reader(QObject *parent = nullptr);
    ~Reader() override;

    QString name() const;
    int count() const { return int(m_sizes.size()); }
    bool modified() const { return m_changes != m_saved; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    QString wanted() const { return m_wanted; }
    void setWanted(const QString &w);
    int found() const { return int(m_hits.size()); }

    Q_INVOKABLE static QStringList endings();
    Q_INVOKABLE void open(const QString &path);
    Q_INVOKABLE void unlock(const QString &password);
    /** "" if it is on the disk, or why not. Nothing for where it came from. */
    Q_INVOKABLE QString save(const QString &to = {});
    /** It came as something else, so what is saved is another file. */
    /** Is it a PDF that was made from something else, and so not to be written over it? */
    Q_INVOKABLE bool made() const { return m_file != m_path && !m_plain; }
    Q_INVOKABLE QString print(const QVariantMap &how);
    Q_INVOKABLE bool may(const QString &what) const { return m_doc && m_doc->may(what); }
    /** [[what, which]] */
    Q_INVOKABLE QVariantList about();
    Q_INVOKABLE QString label(int page) const;
    Q_INVOKABLE void step(int by);
    /** Search as if from this page on. */
    Q_INVOKABLE void from(int page) { m_from = page; }

    /** Made to both. */
    Q_INVOKABLE bool fill(int page, int id, const QString &value);
    bool mark(int page, Pdf::Mark m);
    Q_INVOKABLE void unmark(int page, const QString &name);
    Q_INVOKABLE int undo();                 // the page it was on, or -1

    /** What was open when it ended badly. */
    Q_INVOKABLE void takeDraft(const QString &file);
    Q_INVOKABLE void dropDraft();
    /** Not wanted any more: what was changed is not kept aside. */
    Q_INVOKABLE void forget();

    /** Where somebody was: { page, top, zoom, fit, spread }. */
    Q_INVOKABLE void stay(const QVariantMap &place);
    Q_INVOKABLE QVariantMap place() const;

    struct Hit { int page; QList<QRectF> boxes; };
    const QList<Hit> &hits() const { return m_hits; }
    QSizeF size(int page) const { return m_sizes.value(page, QSizeF(595, 842)); }
    const QList<Pdf::Letter> &letters(int page);
    const QList<Pdf::Spot> &links(int page);
    const QList<Pdf::Field> &fields(int page);
    const QList<Pdf::Mark> &marks(int page);
    /** What of a page is in these letters, a box for each line. */
    static QList<QRectF> lines(const QList<Pdf::Letter> &l, int from, int to);
    /** Where `what` is in them, whatever the case and the accents. */
    static QList<QPair<int, int>> seek(const QList<Pdf::Letter> &l, const QString &what);
    static QString plain(const QString &s);

    struct Ask { int page = 0; double scale = 1; QRect part; bool dark = false; int turn = 0; };
    using Drawn = std::function<void(const QImage &, const Ask &)>;
    /** Draw it when there is time. One who asks again for the same `slot` no longer
     *  wants what was asked before. Called back in this thread. */
    void draw(QObject *who, int slot, const Ask &a, int rank, const Drawn &then);
    void forgetWho(QObject *who);

    /** A PDF with one picture on each page, which is how a comic is read. */
    static bool bind(const QStringList &pictures, const QString &to);

signals:
    void stateChanged();
    void modifiedChanged();
    void foundChanged();
    /** Draw again what there is of this page. */
    void pageChanged(int page);
    void said(const QString &text);

private:
    void load(const QString &file, const QString &password);
    void reload();
    void make(const QString &ending);
    void fail(const QString &why);
    void changed(int page);
    bool keepDraft();
    void run(const QString &program, const QStringList &args, const std::function<void(bool)> &then);

    bool m_plain = false;               // what was kept aside came from a PDF
    QString m_path, m_file, m_state, m_why, m_password, m_draft, m_wanted;
    std::unique_ptr<Pdf::Document> m_doc;
    std::unique_ptr<PdfWork> m_work;
    std::unique_ptr<QTemporaryDir> m_folder;
    QList<QSizeF> m_sizes;
    QVariantList m_outline;
    QHash<int, int> m_turns;                    // how often a page has changed
    struct Undo { int page; std::function<void()> back; };
    QList<Undo> m_undo;
    int m_changes = 0, m_saved = 0;
    QHash<QString, Pdf::Mark> m_ours;           // marks made here, to put back
    QCache<int, QList<Pdf::Letter>> m_letters{60};
    QCache<int, QList<Pdf::Spot>> m_links{60};
    QCache<int, QList<Pdf::Field>> m_fields{200};
    QCache<int, QList<Pdf::Mark>> m_marks{200};
    QCache<QString, QImage> m_drawn{180 * 1024};
    QList<Hit> m_hits;
    int m_hit = -1, m_from = 0, m_round = 0;
    bool m_searching = false;
    QFileSystemWatcher m_watch;
    QTimer m_soon, m_aside;
};

/** The pages, as they are laid out and seen. It fills what is seen; where one is
 *  comes from the Flickable over it. */
class PageView : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Reader *reader READ reader WRITE setReader NOTIFY laid)
    Q_PROPERTY(qreal across MEMBER m_left NOTIFY moved)
    Q_PROPERTY(qreal above MEMBER m_above NOTIFY moved)
    /** What is kept free at the top and the foot of it all. */
    Q_PROPERTY(qreal head MEMBER m_head NOTIFY asked)
    Q_PROPERTY(qreal foot MEMBER m_foot NOTIFY asked)
    Q_PROPERTY(qreal wide READ wide NOTIFY laid)
    Q_PROPERTY(qreal tall READ tall NOTIFY laid)
    /** 1 is the size it has on paper. Set by `zoomTo`, or by `fit`. */
    Q_PROPERTY(qreal zoom READ zoom NOTIFY laid)
    /** "width", "page" or "" */
    Q_PROPERTY(QString fit MEMBER m_fit NOTIFY asked)
    Q_PROPERTY(bool spread MEMBER m_spread NOTIFY asked)
    Q_PROPERTY(int turn MEMBER m_turn NOTIFY asked)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY tinted)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY tinted)
    /** The one that is being read. */
    Q_PROPERTY(int page READ page NOTIFY pageChanged)
    Q_PROPERTY(bool selected READ selected NOTIFY selectionChanged)

public:
    explicit PageView(QQuickItem *parent = nullptr);
    ~PageView() override;

    Reader *reader() const { return m_reader; }
    void setReader(Reader *r);
    qreal wide() const { return m_wide; }
    qreal tall() const { return m_tall; }
    qreal zoom() const { return m_zoom; }
    int page() const { return m_page; }
    bool selected() const { return m_from != m_to; }

    /** Zoom about a place on the screen; what comes back is where to be then. */
    Q_INVOKABLE QPointF zoomTo(qreal zoom, qreal x, qreal y);
    /** Where a page is, `top` being how far down it, from 0 to 1. */
    Q_INVOKABLE QPointF place(int page, qreal top = 0) const;
    /** How far down the page the top of the window is. */
    Q_INVOKABLE qreal down() const;
    /** Where to be for a place on a page to be seen: a mark, a field, what was found. */
    Q_INVOKABLE QPointF show(int page, const QRectF &box) const;
    Q_INVOKABLE QPointF showHit() const;

    /** What is there: { page, kind: "link" | "field" | "mark" | "text" | "", … } */
    Q_INVOKABLE QVariantMap at(qreal x, qreal y) const;
    /** The field after this one, or before it. */
    Q_INVOKABLE QVariantMap field(int page, int id, int by) const;
    Q_INVOKABLE QRectF boxOf(int page, const QRectF &box) const { return toView(page, box); }

    Q_INVOKABLE void selectFrom(qreal x, qreal y);
    Q_INVOKABLE void selectTo(qreal x, qreal y);
    /** 2 for the word, 3 for the line. */
    Q_INVOKABLE void selectHere(qreal x, qreal y, int clicks);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void selectNone();
    Q_INVOKABLE QString text() const;
    /** "highlight", "underline" or "strike" what is selected. */
    Q_INVOKABLE bool markSelected(const QString &kind, const QColor &colour);
    /** A line of the pen, from places on the screen. */
    Q_INVOKABLE bool draw(const QVariantList &points, const QColor &colour, qreal width);
    Q_INVOKABLE bool write(qreal x, qreal y, const QString &kind, const QString &text, const QColor &colour, qreal size);

signals:
    void laid();
    void asked();
    void moved();
    void tinted();
    void pageChanged();
    void selectionChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void updatePolish() override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    void itemChange(ItemChange c, const ItemChangeData &d) override;

private:
    struct Place { int page = -1, letter = 0; bool operator!=(const Place &o) const { return page != o.page || letter != o.letter; } bool operator<(const Place &o) const { return page != o.page ? page < o.page : letter < o.letter; } };
    struct Sheet { QImage whole, sharp; double wholeScale = 0, sharpScale = 0; QRectF sharpAt; bool stale = false; int count = 0; QString asked, askedSharp; };
    void layOut();
    void want();
    QRectF frame(int page) const;               // on the screen
    QPair<int, int> seen() const;
    int under(const QPointF &p, bool nearest) const;
    QPointF toPage(int page, const QPointF &p) const;
    QRectF toView(int page, const QRectF &r) const;
    QRectF turned(int page, const QRectF &r, bool back) const;
    Place nearest(const QPointF &p) const;
    void select(const Place &a, const Place &b);

    QPointer<Reader> m_reader;
    qreal m_left = 0, m_above = 0, m_head = 0, m_foot = 0, m_wide = 0, m_tall = 0, m_zoom = 1;
    QString m_fit = QStringLiteral("width");
    bool m_spread = false, m_dark = false;
    int m_turn = 0, m_page = 0;
    QColor m_ink = Qt::black;
    QList<QRectF> m_frames;                     // within it all
    QHash<int, Sheet> m_sheets;
    Place m_from, m_to, m_press;
};

/** One page, small. */
class PageThumb : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Reader *reader MEMBER m_reader NOTIFY changed)
    Q_PROPERTY(int page MEMBER m_page NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
public:
    explicit PageThumb(QQuickItem *parent = nullptr);
    ~PageThumb() override;
    /** Height for a width. */
    Q_INVOKABLE static qreal shape(Reader *r, int page) { const QSizeF s = r ? r->size(page) : QSizeF(1, 1.4); return s.height() / s.width(); }
signals:
    void changed();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void updatePolish() override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
private:
    Reader *m_reader = nullptr;
    int m_page = -1;
    bool m_dark = false, m_new = false;
    QImage m_image;
    QMetaObject::Connection m_on;
};
