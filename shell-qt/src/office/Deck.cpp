#include "Deck.h"

QString Deck::read(const QString &, QStringList *) { return QStringLiteral("Not yet"); }
QByteArray Deck::bytes(const QString &, QString *why) { *why = QStringLiteral("Not yet"); return {}; }
