#include "Real.h"

QString Real::text(int digits) const
{
    if (zero())
        return QStringLiteral("0");
    bool isWhole = false;
    const Real n = whole(&isWhole);
    // Whole numbers are given in full, for as long as that is of use.
    const bool full = isWhole && mpfr_get_exp(n.v) <= 212;      // 64 digits
    mpfr_exp_t point = 0;
    char *raw = mpfr_get_str(nullptr, &point, 10, full ? 80 : size_t(digits), n.v, MPFR_RNDN);
    QString d = QString::fromLatin1(raw);
    mpfr_free_str(raw);
    const QString sign = d.startsWith('-') ? QStringLiteral("-") : QString();
    d.remove(0, sign.size());
    while (d.size() > 1 && d.endsWith('0'))
        d.chop(1);
    const long power = long(point) - 1;
    if (power >= (full ? 80 : digits) || power < -7) {
        if (d.size() > 1)
            d.insert(1, '.');
        return sign + d + 'e' + QString::number(power);
    }
    if (point <= 0)
        return sign + QStringLiteral("0.") + QString(-point, '0') + d;
    if (point >= d.size())
        return sign + d + QString(point - d.size(), '0');
    d.insert(point, '.');
    return sign + d;
}
