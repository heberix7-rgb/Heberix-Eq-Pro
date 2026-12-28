#pragma once
// Prototipos analógicos y filtros digitales ajustados a ellos, sin sobremuestreo. Sin JUCE.
//
// Cada filtro se define como H(s) analógico de segundo orden. El biquad digital se obtiene
// ajustando por mínimos cuadrados su respuesta de potencia a |H(j2πf)|² entre 0 y Nyquist
// (dominio "phi": sen²(ω/2)), y se ejecuta como filtro de estado variable TPT para que la
// modulación sea estable.

#include <algorithm>
#include <cmath>
#include <complex>

namespace heberix
{
enum class FilterType { LowShelf = 0, Bell, HighShelf, HighPass, LowPass, BoostCut };
constexpr int numFilterTypes = 6;

constexpr double minFreq = 20.0, maxFreq = 30000.0;
constexpr double boostCutMaxFreq = 200.0;      // el shelf Boost/Cut trabaja solo en graves
constexpr double minGainDb = -12.0, maxGainDb = 12.0;
constexpr double maxCutDb = 16.0;
constexpr double minQ = 0.1, maxQ = 18.0;
constexpr double pi = 3.14159265358979323846;

inline bool hasGain (FilterType t) { return t != FilterType::HighPass && t != FilterType::LowPass; }

inline double safeClamp (double v, double lo, double hi, double fallback)
{
    return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
}

/** H(s) = (n2 s² + n1 s + n0) / (d2 s² + d1 s + d0), con s normalizada a f0. */
struct Analog
{
    double f0 = 1000.0;
    double n2 = 1, n1 = 1, n0 = 1, d2 = 1, d1 = 1, d0 = 1;

    static Analog make (FilterType type, double freq, double gainDb, double q, double cutDb)
    {
        freq   = safeClamp (freq, minFreq, type == FilterType::BoostCut ? boostCutMaxFreq : maxFreq,
                            type == FilterType::BoostCut ? 60.0 : 1000.0);
        gainDb = safeClamp (gainDb, minGainDb, maxGainDb, 0.0);
        q      = safeClamp (q, minQ, maxQ, 0.707);
        cutDb  = safeClamp (cutDb, 0.0, maxCutDb, 0.0);

        const double A = std::pow (10.0, gainDb / 40.0), r = std::sqrt (A) / q;

        switch (type)
        {
            case FilterType::LowShelf:  return { freq, A, A * r, A * A, A, r, 1.0 };
            case FilterType::Bell:      return { freq, 1.0, A / q, 1.0, 1.0, 1.0 / (A * q), 1.0 };
            case FilterType::HighShelf: return { freq, A * A, A * r, A, 1.0, r, A };
            case FilterType::HighPass:  return { freq, 1.0, 0.0, 0.0, 1.0, 1.0 / q, 1.0 };
            case FilterType::LowPass:   return { freq, 0.0, 0.0, 1.0, 1.0, 1.0 / q, 1.0 };
            case FilterType::BoostCut:
            {
                // Inspirado en la sección de graves de un EQ pasivo: dos shelves de primer orden
                // simultáneos, con el de atenuación dos octavas por encima del de realce.
                // Interacción: al combinar ambos, el realce recupera parte de lo atenuado en los
                // subgraves y queda el hueco por encima.
                const double up = std::max (0.0, gainDb);
                const double boost = std::pow (10.0, up * (1.0 + cutDb / maxGainDb) / 40.0);   // sqrt(ganancia)
                const double cut = std::pow (10.0, -cutDb / 40.0), wc = 4.0;
                const double z1 = boost, p1 = 1.0 / boost, z2 = wc * cut, p2 = wc / cut;
                return { freq, 1.0, z1 + z2, z1 * z2, 1.0, p1 + p2, p1 * p2 };
            }
        }
        return {};
    }

    std::complex<double> response (double freq) const
    {
        const std::complex<double> s (0.0, freq / f0);
        return (n2 * s * s + n1 * s + n0) / (d2 * s * s + d1 * s + d0);
    }

    double power (double freq) const
    {
        const double w = freq / f0, w2 = w * w;
        const double nr = n0 - n2 * w2, ni = n1 * w, dr = d0 - d2 * w2, di = d1 * w;
        return (nr * nr + ni * ni) / (dr * dr + di * di);
    }
};

/** Coeficientes en forma de filtro de estado variable. */
struct Coeffs
{
    double g = 0.1, k = 1.0, a1 = 1.0 / 1.11, a2 = 0.1 / 1.11, a3 = 0.01 / 1.11;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;

    /** Respuesta compleja digital; w en radianes por muestra (0..π). */
    std::complex<double> response (double w) const
    {
        const std::complex<double> s (0.0, std::tan (std::min (w, pi * 0.9999) * 0.5) / g);
        return m0 + (m1 * s + m2) / (s * s + k * s + 1.0);
    }
};

struct State
{
    double ic1 = 0.0, ic2 = 0.0;
    void reset() { ic1 = ic2 = 0.0; }

    double process (const Coeffs& c, double v0)
    {
        const double v3 = v0 - ic2;
        const double v1 = c.a1 * ic1 + c.a2 * v3;
        const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return c.m0 * v0 + c.m1 * v1 + c.m2 * v2;
    }
};

namespace detail
{
    /** Resuelve un sistema n x n (n <= 5) con pivoteo parcial. */
    inline bool solve (double (&m)[5][6], int n)
    {
        for (int col = 0; col < n; ++col)
        {
            int best = col;
            for (int r = col + 1; r < n; ++r)
                if (std::abs (m[r][col]) > std::abs (m[best][col])) best = r;

            if (! (std::abs (m[best][col]) > 1.0e-14)) return false;
            if (best != col) std::swap_ranges (m[best], m[best] + 6, m[col]);

            for (int r = 0; r < n; ++r)
            {
                if (r == col) continue;
                const double factor = m[r][col] / m[col][col];
                for (int c = col; c <= n; ++c) m[r][c] -= factor * m[col][c];
            }
        }
        for (int r = 0; r < n; ++r) m[r][n] /= m[r][r];
        return true;
    }
}

/** Ajusta el filtro digital al prototipo. No asigna memoria. */
inline Coeffs design (const Analog& h, double fs)
{
    // Con x = (tan(πf/fs) / gRef)², la potencia del filtro digital es un cociente exacto
    // (β0 + β1 x + β2 x²) / (1 + α1 x + α2 x²). A baja frecuencia x ≈ (f / fRef)².
    constexpr int maxPoints = 48;
    double x[maxPoints], target[maxPoints];
    int count = 0;
    const double nyquist = 0.5 * fs;
    const double fRef = std::min (h.f0, 0.45 * fs);
    const double gRef = std::tan (pi * fRef / fs);

    auto addPoint = [&] (double f)
    {
        if (f <= 0.0 || f >= nyquist * 0.996 || count >= maxPoints) return;
        const double u = std::tan (pi * f / fs) / gRef;
        x[count] = u * u;
        target[count] = std::max (h.power (f), 1.0e-30);
        ++count;
    };

    const double low = std::min (10.0, h.f0 * 0.25);
    for (int i = 0; i < 28; ++i) addPoint (low * std::pow (nyquist * 0.99 / low, i / 27.0));
    for (double m : { 0.25, 0.5, 0.7, 0.84, 0.92, 1.0, 1.09, 1.19, 1.41, 2.0, 4.0 }) addPoint (h.f0 * m);
    for (double m : { 0.7, 0.8, 0.9, 0.995 }) addPoint (nyquist * m);

    // Punto de partida: el propio prototipo (transformación bilineal con prewarp).
    const double r2 = (fRef / h.f0) * (fRef / h.f0), a00 = std::max (h.d0 * h.d0, 1.0e-12);
    double v[5] { h.n0 * h.n0 / a00,
                  (h.n1 * h.n1 - 2.0 * h.n0 * h.n2) * r2 / a00,
                  h.n2 * h.n2 * r2 * r2 / a00,
                  (h.d1 * h.d1 - 2.0 * h.d0 * h.d2) * r2 / a00,
                  h.d2 * h.d2 * r2 * r2 / a00 };

    auto error = [&] (const double (&q)[5])
    {
        double total = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const double num = q[0] + x[i] * (q[1] + x[i] * q[2]), den = 1.0 + x[i] * (q[3] + x[i] * q[4]);
            if (! (num > 0.0) || ! (den > 0.0)) return 1.0e300;   // solución degenerada
            const double e = std::log (num / (den * target[i]));
            total += e * e;
        }
        return total;
    };

    double best[5] { v[0], v[1], v[2], v[3], v[4] };
    double bestError = error (best);

    for (int iteration = 0; iteration < 4 && bestError > 1.0e-4; ++iteration)
    {
        double m[5][6] {}, scale[5] {};
        double rows[maxPoints][6];

        for (int i = 0; i < count; ++i)
        {
            const double den = 1.0 + x[i] * (v[3] + x[i] * v[4]);
            const double w = den > 0.0 ? 1.0 / (target[i] * den) : 0.0;
            const double row[6] { w, w * x[i], w * x[i] * x[i], -target[i] * w * x[i], -target[i] * w * x[i] * x[i], target[i] * w };
            std::copy (row, row + 6, rows[i]);
            for (int c = 0; c < 5; ++c) scale[c] += row[c] * row[c];
        }

        for (auto& sc : scale) sc = sc > 0.0 ? 1.0 / std::sqrt (sc) : 1.0;

        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 5; ++c) rows[i][c] *= scale[c];

        // Si β0 o β2 salen negativos se fijan a cero y se vuelve a resolver.
        const bool highPass = ! (h.n0 > 0.0) && ! (h.n1 > 0.0);   // ceros dobles en 0 Hz
        bool fixed[5] { highPass, highPass, false, false, false }, solved = false;

        for (int attempt = 0; attempt < 3; ++attempt)
        {
            int index[5], n = 0;
            for (int c = 0; c < 5; ++c)
                if (! fixed[c]) index[n++] = c;

            for (auto& line : m) std::fill (line, line + 6, 0.0);

            for (int i = 0; i < count; ++i)
                for (int r = 0; r < n; ++r)
                {
                    for (int c = 0; c < n; ++c) m[r][c] += rows[i][index[r]] * rows[i][index[c]];
                    m[r][n] += rows[i][index[r]] * rows[i][5];
                }

            for (int r = 0; r < n; ++r) m[r][r] += 1.0e-12;
            if (! detail::solve (m, n)) break;

            std::fill (v, v + 5, 0.0);
            for (int r = 0; r < n; ++r) v[index[r]] = m[r][n] * scale[index[r]];

            if (v[0] >= 0.0 && v[2] >= 0.0) { solved = true; break; }
            if (v[0] < 0.0) fixed[0] = true;
            if (v[2] < 0.0) fixed[2] = true;
        }

        if (! solved) break;

        // Límites para que numerador y denominador sean realizables.
        v[4] = std::max (v[4], 1.0e-14);
        v[1] = std::max (v[1], -2.0 * std::sqrt (v[0] * v[2]));
        v[3] = std::max (v[3], -2.0 * std::sqrt (v[4]) * 0.9999);

        if (const double e = error (v); e < bestError)
        {
            bestError = e;
            std::copy (v, v + 5, best);
        }
    }

    // Factorización de fase mínima: N(s) = c2 s² + c1 s + c0, D(s) = e2 s² + e1 s + 1.
    const double c0 = std::sqrt (best[0]), c2 = std::sqrt (best[2]);
    const double c1 = std::sqrt (std::max (0.0, best[1] + 2.0 * c0 * c2));
    const double e2 = std::sqrt (best[4]), e1 = std::sqrt (std::max (0.0, best[3] + 2.0 * e2));

    Coeffs c;
    c.g = gRef / std::sqrt (e2);
    c.k = std::max (e1 / std::sqrt (e2), 1.0e-6);
    c.m0 = c2 / e2;
    c.m1 = c1 / std::sqrt (e2) - c.m0 * c.k;
    c.m2 = c0 - c.m0;
    c.a1 = 1.0 / (1.0 + c.g * (c.g + c.k));
    c.a2 = c.g * c.a1;
    c.a3 = c.g * c.a2;
    return c;
}
} // namespace heberix
