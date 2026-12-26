#include "Book.h"

QString Book::read(const QString &, QStringList *) { return QStringLiteral("Not yet"); }
QByteArray Book::bytes(const QString &, QString *why) { *why = QStringLiteral("Not yet"); return {}; }
