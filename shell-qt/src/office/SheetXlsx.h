#pragma once

#include "SheetCore.h"

#include <QByteArray>
#include <QStringList>

/* .xlsx as in ECMA-376. What a file has and a book here cannot hold is named
 * in `losses`, once each and in plain words. */

/** Why not, or nothing. */
QString readXlsx(const QString &path, SheetCore &book, QStringList *losses);
/** The same of the two others, which are only read. */
QString readOds(const QString &path, SheetCore &book, QStringList *losses);
/** One of Numbers. Only read, like those before. */
QString readNumbers(const QString &path, SheetCore &book, QStringList *losses);
QString readXls(const QString &path, SheetCore &book, QStringList *losses);
QByteArray writeXlsx(SheetCore &book, QString *why);

/** Functions newer than the first edition of the format carry a mark in files. */
QString functionInFile(const QString &name);
/** The numbers for formats every program knows without being told. */
const QMap<int, QString> &knownFormats();
