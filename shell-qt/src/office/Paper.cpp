#include "Paper.h"

QString Paper::read(const QString &, QStringList *) { return QStringLiteral("Not yet"); }
QByteArray Paper::bytes(const QString &, QString *why) { *why = QStringLiteral("Not yet"); return {}; }
