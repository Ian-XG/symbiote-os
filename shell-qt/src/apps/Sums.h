#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

/* The calculator's arithmetic. Two kinds: decimal, as on any calculator, and
 * whole numbers of 8 to 64 bits, as in a register, with hexadecimal, octal,
 * binary, addresses and the operators of C. */
class Sums : public QObject
{
    Q_OBJECT
public:
    explicit Sums(QObject *parent = nullptr) : QObject(parent) {}

    /** { ok, text, grouped, exact, error, unfinished }; for bits also signed, hex, oct, bin, ip, chars. */
    Q_INVOKABLE QVariantMap decimal(const QString &expression, const QString &ans, bool degrees, int digits = 20) const;
    Q_INVOKABLE QVariantMap bits(const QString &expression, const QString &ans, int width, int base = 10) const;
    /** A whole number, given in decimal, as it is written in `base`; and with one bit turned over. */
    Q_INVOKABLE QString inBase(const QString &value, int base) const;
    Q_INVOKABLE QString flipped(const QString &value, int bit, int base) const;

    /** [{ v, t }] for a list to choose from. */
    Q_INVOKABLE QVariantList kinds() const;
    Q_INVOKABLE QVariantList units(const QString &kind) const;
    Q_INVOKABLE QVariantMap convert(const QString &value, const QString &kind, const QString &from, const QString &to, int digits = 20) const;
};
