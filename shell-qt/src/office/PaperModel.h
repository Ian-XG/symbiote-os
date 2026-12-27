#pragma once

#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QObject>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextOption>
#include <QVector>

#include <functional>

class PaperLayout;

/* What a document is, apart from its letters: styles, sheets of paper, lists,
 * notes, remarks and pictures.
 *
 * Lengths in formats are in points. Every paragraph and every letter carries
 * its complete format, the style's and its own put together; a paragraph also
 * knows the name of its style. What is its own is then simply what differs. */

namespace Prop {
enum {
    // paragraphs
    Style = QTextFormat::UserProperty + 1,      // id
    List, Level,                                // which list, 0 for none; 0..8
    KeepNext, KeepLines, Loose, Snug,           // Loose: single lines may be left over. Snug: no space between equals
    BoxTop, BoxRight, BoxBottom, BoxLeft,       // "width space RRGGBB kind", in points
    SectionStart,                               // the first paragraph of section number n
    Toc,                                        // made by the table of contents
    Marks,                                      // names a link can go to
    Hidden,                                     // before a table that has nothing before it
    // letters
    Note = QTextFormat::UserProperty + 40,      // number of the text under it
    Field, FieldId,                             // what it is worked out from
    Comment, Added, Removed,                    // numbers of remarks and changes
    // cells
    RowHeight = QTextFormat::UserProperty + 60, // points; negative: exactly that
    RowWhole,
    // tables
    Indent,
};
enum { NoteObject = QTextFormat::UserObject + 1, FieldObject };
}

struct ParaStyle {
    QString id, name, based, next;
    QTextBlockFormat block;                     // only what it says itself
    QTextCharFormat letters;
    int outline = -1;                           // 0..8 for headings
};

struct ListLevel {
    QString kind = QStringLiteral("decimal");   // decimal, lowerLetter, upperLetter, lowerRoman, upperRoman, bullet, none
    QString text = QStringLiteral("%1.");
    qreal left = 18, hang = 18;
    int start = 1;
};
struct ListDef {
    int family = 0;                             // those of one family go on counting
    bool restart = true;
    QVector<ListLevel> levels = QVector<ListLevel>(9);
    bool bullets() const { return levels[0].kind == QLatin1String("bullet"); }
};

struct Section {
    QSizeF paper{595.3, 841.9};
    QMarginsF margins{72, 72, 72, 72};
    qreal headerAt = 36, footerAt = 36;         // from the edge
    int header[3] = {0, 0, 0}, footer[3] = {0, 0, 0};   // usual, first page, even pages
    bool firstDiffers = false;
    int startAt = -1;                           // number of its first page, or go on
    QString numbers = QStringLiteral("decimal");
    bool flows = false;                         // begins on the page the last one ended on
    QSizeF body() const { return {paper.width() - margins.left() - margins.right(), paper.height() - margins.top() - margins.bottom()}; }
};

struct Remark { QString author, text; QDateTime when; };
struct Change { QString author; QDateTime when; };

struct PaperState {
    QList<ParaStyle> styles;
    QList<Section> sections{Section()};         // by number; the text says where each begins
    QMap<int, ListDef> lists;
    QMap<int, Remark> remarks;
    QMap<int, Change> changes;
    QString title, author, subject;
    bool evenDiffers = false;
    bool adds = false;                          // space after and space before are added up
};

struct Media {
    QByteArray bytes;
    QSize size;                                 // in dots; empty if it cannot be shown
    QImage image, fitted;                       // made when first shown
};

struct BoxLine { qreal width = 0, space = 0; QColor color; QString kind; bool on() const { return width > 0; } };
BoxLine boxLine(const QTextFormat &f, int prop);
QString boxText(const BoxLine &b);

class PaperModel : public QObject
{
    Q_OBJECT
public:
    explicit PaperModel(QObject *parent = nullptr);
    ~PaperModel() override;

    QTextDocument *doc() const { return m_doc; }
    PaperLayout *layout() const;
    static PaperLayout *layoutOf(const QTextDocument *d);
    PaperState s;

    // Styles
    void plainStyles();
    const ParaStyle *style(const QString &id) const;
    ParaStyle *style(const QString &id);
    QTextBlockFormat blockOf(const QString &id) const;      // complete
    QTextCharFormat lettersOf(const QString &id) const;
    static QString styleOf(const QTextBlock &b);
    int outlineOf(const QTextBlock &b) const;
    static QTextBlockFormat baseBlock();
    static QTextCharFormat baseLetters();
    /** `f`, which was written over `from`, written over `to`. */
    static QTextCharFormat rebase(const QTextCharFormat &f, const QTextCharFormat &from, const QTextCharFormat &to);
    static QTextBlockFormat rebase(const QTextBlockFormat &f, const QTextBlockFormat &from, const QTextBlockFormat &to);
    /** The properties of `f` that `base` does not have like that. */
    static QTextFormat difference(const QTextFormat &f, const QTextFormat &base);

    /** The first paragraph of a cell keeps the look of the cell where others
        keep how an empty line is written. These tell the two apart. */
    static QTextCharFormat markOf(const QTextBlock &b);
    static void setMark(QTextCursor &c, const QTextCharFormat &f);
    static QTextCharFormat lettersAt(const QTextCursor &c);

    /** Texts beside the text: under a page, and at its head and foot. */
    QTextDocument *sub(int id) const { return m_subs.value(id); }
    int addSub(int id = 0);
    QList<int> subs() const { return m_subs.keys(); }

    int newList(const ListDef &d);
    static ListDef bulletList();
    static ListDef numberList();
    static QString numeral(int n, const QString &kind);

    QString addMedia(const QByteArray &bytes, QString name = {});
    const Media *media(const QString &name) const;
    /** Of the size it is painted in, made once. */
    QImage pictured(const QString &name, const QSize &dots);
    QImage picture(const QString &name) const;

    /** Change the state so that undo brings it back. */
    void change(const std::function<void(PaperState &)> &how);
    void clear();

signals:
    void stateChanged();
    /** Something was typed in one of the texts beside the text. */
    void subChanged();

private:
    friend class StateUndo;
    void prepare(QTextDocument *d);
    QTextDocument *m_doc;
    QHash<int, QTextDocument *> m_subs;
    QHash<QString, Media> m_media;
    int m_nextSub = 1, m_nextMedia = 1;
    bool m_undoing = false;
};

/** The formats of letters in one paragraph: f(from, length, format). */
void eachRun(const QTextBlock &b, const std::function<void(int, int, const QTextCharFormat &)> &f);
