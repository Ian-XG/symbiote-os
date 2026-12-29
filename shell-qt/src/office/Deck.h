#pragma once

#include "DeckPaint.h"
#include "OfficeFile.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QVariant>

/** The slides one below the other, for the strip at the side. */
class DeckStrip : public QAbstractListModel
{
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void follow(const deck::State &s, const QVector<int> &picks);

private:
    struct Row { quint64 uid; bool hidden, picked, notes, moves; bool operator==(const Row &o) const { return uid == o.uid && hidden == o.hidden && picked == o.picked && notes == o.notes && moves == o.moves; } };
    QVector<Row> m_rows;
};

/* A deck being worked on: which slide, what is selected on it, where the
 * caret is, and every step back. The canvas and the inspector both only ask
 * it to do things. */
class Deck : public OfficeFile
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(double ratio READ ratio NOTIFY changed)
    Q_PROPERTY(double slideWidth READ slideWidth NOTIFY changed)
    Q_PROPERTY(double slideHeight READ slideHeight NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    /** All that a panel at the side has to know about what is selected. */
    Q_PROPERTY(QVariantMap sel READ sel NOTIFY selChanged)
    Q_PROPERTY(QVariantMap slide READ slideInfo NOTIFY selChanged)
    Q_PROPERTY(QString notes READ notes NOTIFY selChanged)
    Q_PROPERTY(bool writing READ writing NOTIFY selChanged)
    Q_PROPERTY(QAbstractItemModel *strip READ strip CONSTANT)
    Q_PROPERTY(bool untouched READ untouched NOTIFY changed)

public:
    explicit Deck(QObject *parent = nullptr);
    QString ending() const override { return QStringLiteral(".pptx"); }

    // ── slides ──
    int count() const { return m_state.slides.size(); }
    int current() const { return m_now; }
    void setCurrent(int i);
    double ratio() const { return m_state.size.width() / m_state.size.height(); }
    double slideWidth() const { return m_state.size.width(); }
    double slideHeight() const { return m_state.size.height(); }
    QAbstractItemModel *strip() { return &m_strip; }
    bool untouched() const { return m_undo.isEmpty() && path().isEmpty() && !hasDraft(); }
    /** `how`: 0 only this one, 1 this one too, 2 all up to it. */
    Q_INVOKABLE void pick(int i, int how);
    Q_INVOKABLE void start(const QString &theme);
    Q_INVOKABLE void addSlide(int layout = -1);
    Q_INVOKABLE void duplicateSlides();
    Q_INVOKABLE void removeSlides();
    Q_INVOKABLE void moveSlides(int to);
    Q_INVOKABLE void hideSlides(bool on);
    Q_INVOKABLE void setLayout(int layout);
    Q_INVOKABLE void setTheme(const QString &key);
    /** The letters of the whole deck; an empty one stays as it is. */
    Q_INVOKABLE void setFonts(const QString &head, const QString &body);
    Q_INVOKABLE void setSlideSize(double w, double h);
    Q_INVOKABLE void setNotes(const QString &t);
    Q_INVOKABLE void setSlide(const QString &what, const QVariant &v, bool all = false);
    Q_INVOKABLE void groundPicture(const QString &path);
    Q_INVOKABLE QVariantList themeList() const;
    Q_INVOKABLE QVariantList layoutList() const;
    Q_INVOKABLE QString notesOf(int i) const;
    Q_INVOKABLE QString titleOf(int i) const;
    /** The next one that is not hidden, or -1. */
    Q_INVOKABLE int beyond(int i, int by) const;
    Q_INVOKABLE QVariantMap passing(int i) const;       // the transition into it
    /** What a click there leads to in the show: "", a link, or "slide:<number>". */
    Q_INVOKABLE QString linkAt(int slide, double x, double y) const;

    // ── things on it ──
    QVariantMap sel() const;
    QVariantMap slideInfo() const;
    QString notes() const { return count() ? m_state.slides.at(m_now)->notes : QString(); }
    bool writing() const { return m_spot.id != 0; }
    Q_INVOKABLE void set(const QString &what, const QVariant &v);
    Q_INVOKABLE void addText();
    Q_INVOKABLE void addShape(const QString &geom);
    Q_INVOKABLE QString addPicture(const QString &path, double x = -1, double y = -1);
    Q_INVOKABLE void addTable(int rows, int cols);
    Q_INVOKABLE void addChart(const QString &kind);
    Q_INVOKABLE void dropText(const QString &text, double x, double y) { putText(text, {x, y}); }
    Q_INVOKABLE void stopWriting() { stop(); }
    Q_INVOKABLE QString slideLink(int i) const { return i >= 0 && i < count() ? QStringLiteral("slide:%1").arg(m_state.slides.at(i)->uid) : QString(); }
    Q_INVOKABLE void removeSelected();
    Q_INVOKABLE void duplicate();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void order(int how);                    // -2 back, -1, 1, 2 front
    Q_INVOKABLE void align(const QString &how);         // left centre right top middle bottom across down
    Q_INVOKABLE void group();
    Q_INVOKABLE void ungroup();
    Q_INVOKABLE void lock(bool on);
    Q_INVOKABLE void nudge(double dx, double dy);
    Q_INVOKABLE void copy();
    Q_INVOKABLE void cut();
    Q_INVOKABLE QString paste();
    Q_INVOKABLE void copySlides();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }

    // Tables: "rowAbove", "rowBelow", "colLeft", "colRight", "dropRow", "dropCol", "merge", "split", "head", and "look:<which>".
    Q_INVOKABLE void table(const QString &what);
    Q_INVOKABLE QVariantList chartRows() const;
    Q_INVOKABLE void setChartCell(int r, int c, const QString &text);
    Q_INVOKABLE void chart(const QString &what, const QVariant &v = {});

    Q_INVOKABLE QString exportPictures(const QString &folder, int width);
    Q_INVOKABLE int findNext(const QString &text, bool back);
    Q_INVOKABLE int replaceAll(const QString &text, const QString &with);

    // ── for the canvas ──
    const deck::State &state() const { return m_state; }
    deck::Scene scene() const { return deck::Scene(m_state, m_now); }
    const deck::Slide &slide() const { return *m_state.slides.at(m_now); }
    const QVector<int> &selection() const { return m_sel; }
    void select(const QVector<int> &ids);
    /** Change this slide. Steps in a row with the same key are one to undo. */
    void edit(const QString &key, const std::function<void(deck::Slide &)> &f);
    /** The same, but from what it was before the last with this key: dragging. */
    void drag(const QString &key, const std::function<void(deck::Slide &)> &f);
    void rest() { m_key.clear(); }
    void fitText(deck::Slide &s, int id) const;
    deck::Element baked(const deck::Element &e) const;
    /** An element, and how to get from its coordinates to those of the slide. */
    const deck::Element *find(int id, QTransform *outer = nullptr) const;
    void put(deck::Element e, bool write = false);
    void putStroke(const QVector<QPointF> &points);
    QString putPicture(const QByteArray &bytes, const QPointF &at, const QString &name, int into = 0);
    void putText(const QString &text, const QPointF &at);
    void dress(deck::Element &e) const;

    struct Spot { int id = 0, r = -1, c = -1; };        // where text is being written
    const Spot &spot() const { return m_spot; }
    int caret() const { return m_caret; }
    int anchor() const { return m_anchor; }
    void write(int id, int r = -1, int c = -1, int caret = -1);
    void stop();
    void setCaret(int at, bool keep);
    const deck::Words *words() const;
    deck::LaidP laid() const;                           // of the words being written
    void type(const QString &t);
    void erase(bool back, bool word);
    void newline(bool soft);
    void indent(int by);
    QString marked() const;
    QRect cells() const;                                // the ones selected: x column, y row
    void reach(int r, int c) { m_far = QPoint(c, r); emit selChanged(); }

signals:
    void changed();                                     // anything at all
    void currentChanged();
    void selChanged();

protected:
    QString read(const QString &path, QStringList *losses) override;
    QByteArray bytes(const QString &path, QString *why) override;

private:
    struct Step { deck::State state; int now; QVector<int> sel; };
    void mark(const QString &key);                      // remember how it is now
    void changedAll(bool reset = false);
    void go(QVector<Step> &from, QVector<Step> &to);
    void adopt(const deck::State &s);
    deck::Slide &here() { return *m_state.slides[m_now]; }
    deck::Words *wordsIn(deck::Slide &s) const;
    void editWords(const QString &key, const std::function<void(deck::Words &)> &f);
    /** Each text the inspector is about, with the part of it that is meant. */
    void eachWords(deck::Slide &s, const std::function<void(deck::Words &, int, int)> &f) const;
    deck::Level lookOf(const deck::Element &e, const deck::Words &w, int at, int row, int *level = nullptr) const;
    QVector<int> picks() const;
    QMimeData *pack(const deck::State &s, bool slides) const;
    int freeHolder(bool picture) const;

    deck::State m_state;
    int m_now = 0;
    QVector<int> m_sel;
    QVector<quint64> m_picks;
    QVector<Step> m_undo, m_redo;
    QString m_key;
    QElapsedTimer m_since;
    Spot m_spot;
    int m_caret = 0, m_anchor = 0;
    QPoint m_far{-1, -1};
    deck::Look m_next;                                  // what is typed next looks like this
    DeckStrip m_strip;
    QString m_themeKey;
};

deck::Ink inkFrom(const QString &t);
QString inkText(const deck::Ink &i);
