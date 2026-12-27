#pragma once

#include "OfficeFile.h"
#include "SheetCore.h"
#include "SheetText.h"

#include <QVariant>

#include <functional>

/* The document of Sheet: a book of sheets, and the file it is kept in. */
class Book : public OfficeFile
{
    Q_OBJECT
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY edited)
    Q_PROPERTY(int sheet READ sheet WRITE setSheet NOTIFY sheetChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY edited)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY edited)
    Q_PROPERTY(QString undoWords READ undoWords NOTIFY edited)
    Q_PROPERTY(QString redoWords READ redoWords NOTIFY edited)
    /** A file that holds nothing but values has less room than a book. */
    Q_PROPERTY(bool plain READ plain NOTIFY fileChanged)
    Q_PROPERTY(bool untouched READ untouched NOTIFY edited)
public:
    explicit Book(QObject *parent = nullptr);
    QString ending() const override { return QStringLiteral(".xlsx"); }

    SheetCore core;
    SheetData *now() const { return core.sheets.empty() ? nullptr : core.sheets[size_t(qBound(0, m_sheet, int(core.sheets.size()) - 1))].get(); }
    /** Do something that can be undone. `keep`: nothing a file would remember. */
    bool run(const QString &what, const std::function<void()> &f);

    QVariantList tabs() const;
    int sheet() const { return m_sheet; }
    void setSheet(int i);
    bool canUndo() const { return core.canUndo(); }
    bool canRedo() const { return core.canRedo(); }
    QString undoWords() const { return core.undoWords(); }
    QString redoWords() const { return core.redoWords(); }
    bool plain() const;
    bool untouched() const { return path().isEmpty() && !modified() && !core.canUndo(); }

    /** An empty book with one sheet. */
    Q_INVOKABLE void start();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void addSheet();
    Q_INVOKABLE void copySheet(int i);
    Q_INVOKABLE void removeSheet(int i);
    Q_INVOKABLE void moveSheet(int from, int to);
    /** Why not, or nothing. */
    Q_INVOKABLE QString renameSheet(int i, const QString &name);
    Q_INVOKABLE void hideSheet(int i, bool hide);
    Q_INVOKABLE void shadeTab(int i, const QColor &c);
    /** What a file of values would not keep. */
    Q_INVOKABLE QStringList lostAsText() const;
    /** Names that stand for cells. */
    Q_INVOKABLE QVariantList names() const;
    Q_INVOKABLE QString setName(const QString &name, const QString &means);

signals:
    void edited();
    void sheetChanged();
    /** A step was undone or done again there. */
    void went(int r1, int c1, int r2, int c2);
    /** Another book is in here now. */
    void replaced();

protected:
    QString read(const QString &path, QStringList *losses) override;
    QByteArray bytes(const QString &path, QString *why) override;

private:
    void step(bool back);
    int m_sheet = 0;
    TextKind m_text;
};
