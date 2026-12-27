#pragma once

#include "SheetCore.h"

#include <QByteArray>

/* .csv and .tsv: nothing in them says how they are written, so it is guessed. */
struct TextKind { QString encoding = QStringLiteral("UTF-8"); QChar between = u','; bool mark = false; };

QString readText(const QByteArray &bytes, const QString &name, SheetCore &book, TextKind *kind, QStringList *losses);
QByteArray writeText(const SheetCore &book, const SheetData &s, const TextKind &kind, QString *why);
/** Rows of fields, for a file and for what was copied elsewhere. */
QList<QStringList> splitText(const QString &text, QChar between, qint64 most = 5000000);
QString joinText(const QStringList &fields, QChar between);
/** The table in a piece of a web page, if there is one. */
QList<QStringList> tableOf(const QString &html);
