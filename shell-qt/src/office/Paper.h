#pragma once

#include <QPointer>
#include <QTextCursor>
#include <QTimer>
#include <QVariantMap>

#include "OfficeFile.h"
#include "PaperModel.h"

class QMimeData;

/* The document behind the window: what is in it, where the caret is, and
 * everything that can be done to it. What it looks like is PaperView's. */
class Paper : public OfficeFile
{
    Q_OBJECT
    /** How it is where the caret is; see lookHere(). */
    Q_PROPERTY(QVariantMap here READ here NOTIFY hereChanged)
    Q_PROPERTY(QVariantList outline READ outline NOTIFY countsChanged)
    Q_PROPERTY(QVariantList styles READ styles NOTIFY stylesChanged)
    /** { words, letters, selected, pages, page } */
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)
    /** The sheet at the caret: { paper, wide, width, height, l, t, r, b, … } in millimetres. */
    Q_PROPERTY(QVariantMap sheet READ sheet NOTIFY hereChanged)
    Q_PROPERTY(QVariantList remarks READ remarks NOTIFY countsChanged)
    Q_PROPERTY(int changes READ changes NOTIFY countsChanged)
    /** Nothing has been written yet. */
    Q_PROPERTY(bool blank READ blank NOTIFY hereChanged)
    /** Quotes, dashes and the marks at the start of a line turn into what they stand for. */
    Q_PROPERTY(bool smart MEMBER m_smart NOTIFY smartChanged)
    Q_PROPERTY(bool sheets READ sheets WRITE setSheets NOTIFY sheetsChanged)
    Q_PROPERTY(int hits READ hits NOTIFY foundChanged)
    Q_PROPERTY(int hit READ hit NOTIFY foundChanged)

public:
    explicit Paper(QObject *parent = nullptr);
    ~Paper() override;
    QString ending() const override { return QStringLiteral(".docx"); }

    QVariantMap here() const { return m_here; }
    QVariantList outline() const { return m_outline; }
    QVariantList styles() const;
    QVariantMap counts() const { return m_counts; }
    QVariantMap sheet() const;
    QVariantList remarks() const { return m_remarks; }
    int changes() const { return m_changes; }
    bool blank() const;
    bool sheets() const { return m_sheets; }
    void setSheets(bool on);
    int hits() const { return int(m_found.size()); }
    int hit() const { return m_hit; }

    /** Do something by its name, to what is selected or where the caret is. */
    Q_INVOKABLE void act(const QString &what, const QVariant &v = {});
    /** A new one: "blank", "letter", "report", "notes". */
    Q_INVOKABLE void fill(const QString &which);
    Q_INVOKABLE QString insertPicture(const QString &path);
    Q_INVOKABLE void resizePicture(qreal width, qreal height) { sizePicture(m_cursor.selectionStart(), width, height); }
    Q_INVOKABLE void insertTable(int rows, int cols);
    Q_INVOKABLE void find(const QString &what, bool matchCase, bool words);
    Q_INVOKABLE void seek(bool back);
    Q_INVOKABLE void replaceOne(const QString &with);
    Q_INVOKABLE int replaceAll(const QString &with);
    Q_INVOKABLE void go(int pos);
    /** Where a link inside the document leads. */
    Q_INVOKABLE void goMark(const QString &name);
    Q_INVOKABLE int position() const { return m_area ? m_back.position() : m_cursor.position(); }
    Q_INVOKABLE QString selectedText() const;
    Q_INVOKABLE QString titleOf() const { return m_model->s.title; }
    Q_INVOKABLE QStringList fonts() const;
    /** A style's own look: { font, size, weight, italic, color, before, after, line, align }. */
    Q_INVOKABLE QVariantMap styleLook(const QString &id) const;
    Q_INVOKABLE void changeStyle(const QString &id, const QVariantMap &look);
    Q_INVOKABLE bool canPrint() const;
    /** "" if it went to the printer, or why not. */
    Q_INVOKABLE QString print();

    // ── for the view, the files and the tests
    PaperModel *model() const { return m_model; }
    QTextDocument *doc() const { return m_model->doc(); }
    /** 0 for the text, or the number of the text beside it being written in. */
    int area() const { return m_area; }
    QTextDocument *areaDoc() const;
    PaperLayout *areaLayout() const { return PaperModel::layoutOf(areaDoc()); }
    void enter(int area, int page);
    int areaPage() const { return m_areaPage; }
    QTextCursor cursor() const { return m_cursor; }
    void setCursor(const QTextCursor &c);
    Q_INVOKABLE void type(const QString &text);
    Q_INVOKABLE void newLine(bool soft);
    Q_INVOKABLE void erase(bool back, bool word);
    Q_INVOKABLE bool tab(bool back);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void copy(bool cut);
    Q_INVOKABLE void paste(bool plain);
    Q_INVOKABLE bool canPaste() const;
    bool insertMime(const QMimeData *m, bool plain);
    QMimeData *selectionMime() const;
    const QVector<QPair<int, int>> &found() const { return m_found; }
    void sizePicture(int pos, qreal width, qreal height);
    void setColumn(QTextTable *t, int edge, qreal points);
    /** Everything of `other` put in where the caret is. */
    void take(PaperModel &other);
    void lookHere();
    int remarkHere() const;

signals:
    void hereChanged();
    void countsChanged();
    void stylesChanged();
    void smartChanged();
    void sheetsChanged();
    void foundChanged();
    /** Another document altogether. */
    void adopted();
    /** It moved, or was put somewhere: bring it into sight. */
    void caretMoved(bool follow);
    void repaint();

protected:
    QString read(const QString &path, QStringList *losses) override;
    QByteArray bytes(const QString &path, QString *why) override;

private:
    using BlockEdit = std::function<void(QTextBlockFormat &, const QTextBlock &)>;
    using LetterEdit = std::function<void(QTextCharFormat &)>;
    void eachBlock(const BlockEdit &f);
    void eachLetter(const LetterEdit &f);
    void applyStyle(const QString &id);
    void setList(const QString &kind);
    void shiftLevel(int by);
    void marks();                               // "# " and the like
    void tableDo(const QString &what, const QVariant &v);
    void sheetDo(const QString &what, const QVariant &v);
    void insertNote();
    void insertToc(bool update);
    void strip(bool foot);
    void settle(bool changed);
    void count();
    void adopt(PaperModel *m);
    QList<int> chosen() const;                  // where the selected paragraphs begin
    QTextTable *table() const;
    void link(const QString &to);
    void remark(const QString &text);
    void resolve(bool accept, bool all);
    int sectionHere() const;

    PaperModel *m_model = nullptr;
    QTextCursor m_cursor, m_back;
    int m_area = 0, m_areaPage = 0;
    bool m_smart = true, m_sheets = true, m_working = false;
    QVariantMap m_here, m_counts;
    QVariantList m_outline, m_remarks;
    int m_changes = 0;
    QTimer m_soon;
    QVector<QPair<int, int>> m_found;
    QString m_what;
    bool m_case = false, m_wholeWords = false;
    int m_hit = -1;
};

// PaperDocx.cpp
QString readDocx(PaperModel *m, const QString &path, QStringList *losses);
QByteArray writeDocx(PaperModel *m, QString *why);
QString readText(PaperModel *m, const QString &path, const QString &ending, QStringList *losses);
QString readOdt(PaperModel *m, const QString &path, QStringList *losses);
QString readRtf(PaperModel *m, const QByteArray &raw, QStringList *losses);
void takeHtml(PaperModel *m, const QString &html);
void takePlain(PaperModel *m, const QString &text);
QString toMarkdown(PaperModel *m);
QString toHtml(PaperModel *m, bool whole);
QString toPlain(PaperModel *m);
QByteArray writePdf(PaperModel *m);
/** Letter, report, notes, or nothing but an empty sheet. */
void fillTemplate(PaperModel *m, const QString &which);
/** Lines and fills of a table: "grid", "lines" or "plain". */
void dressTable(QTextTable *t, const QString &look);
QTextTable *putTable(PaperModel *m, QTextCursor &c, int rows, int cols, const QVector<qreal> &shares, bool whole);

/** Writes a document from its beginning to its end. */
struct PaperPen {
    explicit PaperPen(PaperModel *model);
    void para(const QString &style, const std::function<void(QTextBlockFormat &)> &how = {});
    void item(int list, int level = 0);
    void text(const QString &t, const std::function<void(QTextCharFormat &)> &how = {});
    QTextTable *table(int rows, int cols, const QVector<qreal> &shares);
    void cell(QTextTable *t, int row, int col);
    void after(QTextTable *t);

    PaperModel *m;
    QTextCursor c;
    QTextCharFormat letters;
    bool fresh = true;                          // the paragraph it is in is not used yet
};
