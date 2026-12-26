#pragma once

#include <QObject>
#include <QVariantMap>

/* The calculator's arithmetic. Two kinds: decimal, as on any calculator, and
 * whole numbers of 8 to 64 bits, as in a register, with hexadecimal, octal,
 * binary, addresses and the operators of C. */
class Sums : public QObject
{
    Q_OBJECT
public:
    explicit Sums(QObject *parent = nullptr) : QObject(parent) {}

    /** { ok, text, error, unfinished }; and for bits also dec, signed, hex, oct, bin, ip, text. */
    Q_INVOKABLE QVariantMap decimal(const QString &expression, const QString &ans, bool degrees) const;
    Q_INVOKABLE QVariantMap bits(const QString &expression, const QString &ans, int width) const;
};
