#pragma once

#include <mpfr.h>

#include <QByteArray>
#include <QString>

/* A number with some three hundred digits, of which at most fifty are ever
 * shown: what is lost on the way is lost far behind the last of them. */
class Real
{
public:
    static constexpr mpfr_prec_t BITS = 1024;

    Real() { mpfr_init2(v, BITS); mpfr_set_zero(v, 1); }
    Real(int n) { mpfr_init2(v, BITS); mpfr_set_si(v, n, MPFR_RNDN); }
    Real(const Real &o) { mpfr_init2(v, BITS); mpfr_set(v, o.v, MPFR_RNDN); }
    ~Real() { mpfr_clear(v); }
    Real &operator=(const Real &o) { mpfr_set(v, o.v, MPFR_RNDN); return *this; }

    static Real pi() { Real r; mpfr_const_pi(r.v, MPFR_RNDN); return r; }
    static Real read(const QString &t, bool *ok = nullptr)
    {
        Real r;
        const QByteArray b = t.toLatin1();
        // Not everything MPFR would take: no "nan", and no hexadecimal.
        bool plain = !b.isEmpty();
        for (const char c : b)
            plain = plain && ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E');
        const bool good = plain && mpfr_set_str(r.v, b.constData(), 10, MPFR_RNDN) == 0;
        if (ok)
            *ok = good;
        if (!good)
            mpfr_set_zero(r.v, 1);
        return r;
    }

    bool nan() const { return mpfr_nan_p(v); }
    bool inf() const { return mpfr_inf_p(v); }
    bool zero() const { return mpfr_zero_p(v); }
    bool negative() const { return mpfr_signbit(v); }
    /** So many bits before the point, or behind it, that working on would take for ever. */
    bool vast(long bits) const { return mpfr_regular_p(v) && (mpfr_get_exp(v) > bits || mpfr_get_exp(v) < -bits); }
    /** What is a hair off a whole number got there by rounding. */
    Real whole(bool *is = nullptr) const
    {
        Real r;
        mpfr_rint(r.v, v, MPFR_RNDN);
        const bool near = (*this - r).under(*this, 64);
        if (is)
            *is = near;
        return near ? r : *this;
    }
    /** Nothing, next to `of`: only the last `spare` bits could tell. */
    bool under(const Real &of, int spare) const
    {
        if (zero())
            return true;
        return mpfr_regular_p(v) && mpfr_regular_p(of.v) && mpfr_get_exp(v) < mpfr_get_exp(of.v) - (BITS - spare);
    }

    Real operator-() const { Real r; mpfr_neg(r.v, v, MPFR_RNDN); return r; }
#define SYMBIOTE_OP(o, f) Real operator o(const Real &b) const { Real r; f(r.v, v, b.v, MPFR_RNDN); return r; }
    SYMBIOTE_OP(+, mpfr_add)
    SYMBIOTE_OP(-, mpfr_sub)
    SYMBIOTE_OP(*, mpfr_mul)
    SYMBIOTE_OP(/, mpfr_div)
#undef SYMBIOTE_OP
    bool operator<(const Real &b) const { return mpfr_less_p(v, b.v); }
    bool operator>(const Real &b) const { return mpfr_greater_p(v, b.v); }
    bool operator<=(const Real &b) const { return mpfr_lessequal_p(v, b.v); }
    bool operator==(const Real &b) const { return mpfr_equal_p(v, b.v); }

    template <typename F> Real with(F f) const { Real r; f(r.v, v, MPFR_RNDN); return r; }
    template <typename F> Real with(F f, const Real &b) const { Real r; f(r.v, v, b.v, MPFR_RNDN); return r; }
    template <typename F> Real turn(F f) const { Real r; f(r.v, v, 360, MPFR_RNDN); return r; }
    Real abs() const { return negative() ? -*this : *this; }

    /** Rounded to so many digits, without noughts at the end. */
    QString text(int digits) const;

    mpfr_t v;
};
