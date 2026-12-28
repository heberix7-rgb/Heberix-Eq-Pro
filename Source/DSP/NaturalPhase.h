#pragma once
// Fase Natural: un FIR corto corrige la diferencia de fase (y el residuo de magnitud) entre
// la cadena de filtros digitales y el modelo analógico. Sin JUCE.
//
// Para cada canal se calcula, en frecuencia,
//     C(ω) = H_analógico(ω) / H_digital(ω) · e^(-jωD)
// se pasa a tiempo y se recorta a N muestras con ventana. D es la latencia añadida.

#include "Filters.h"
#include <vector>

namespace heberix
{
/** FFT radix-2 con tablas precalculadas; no asigna memoria al transformar. */
class Fft
{
public:
    explicit Fft (int size) : n (size), twiddle (size_t (size / 2))
    {
        for (int i = 0; i < n / 2; ++i)
            twiddle[size_t (i)] = std::polar (1.0, -2.0 * pi * i / n);
    }

    void transform (std::complex<double>* data) const
    {
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (data[i], data[j]);
        }

        for (int len = 2; len <= n; len <<= 1)
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < len / 2; ++k)
                {
                    const auto w = twiddle[size_t (k * (n / len))];
                    const auto u = data[i + k], t = data[i + k + len / 2];
                    const std::complex<double> v (t.real() * w.real() - t.imag() * w.imag(),
                                                  t.real() * w.imag() + t.imag() * w.real());
                    data[i + k] = u + v;
                    data[i + k + len / 2] = u - v;
                }
    }

    int size() const { return n; }

private:
    int n;
    std::vector<std::complex<double>> twiddle;
};

constexpr int firTaps = 256;            // a 44.1/48 kHz

/** Longitud del FIR y latencia según la frecuencia de muestreo (la duración se mantiene). */
inline int firLength (double fs) { return fs > 100000.0 ? firTaps * 4 : fs > 50000.0 ? firTaps * 2 : firTaps; }
inline int naturalLatency (double fs) { return firLength (fs) / 4; }
inline int firFftSize (double fs) { return firLength (fs) * 4; }

/** Producto complejo sin las comprobaciones de infinitos de std::complex (mucho más rápido). */
inline std::complex<double> mul (std::complex<double> a, std::complex<double> b)
{
    return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() };
}

/**
    Diseña la corrección. `ratio(k)` devuelve H_analógico/H_digital en el punto k (w = 2πk/N).
    `work` debe tener fft.size() elementos y `out` firLength(fs) elementos.
*/
template <typename Ratio>
void designCorrection (const Fft& fft, std::complex<double>* work, double* out, int length, int latency, Ratio&& ratio)
{
    const int n = fft.size(), half = n / 2;

    for (int k = 0; k <= half; ++k)
    {
        const double w = 2.0 * pi * k / n;
        std::complex<double> c = ratio (k);

        // Cerca de un cero la razón no está definida: se limita.
        const double mag = std::abs (c);
        if (! std::isfinite (mag)) c = 1.0;
        else if (mag > 4.0) c *= 4.0 / mag;

        c *= std::polar (1.0, -w * latency);

        // Una respuesta real necesita valor real en Nyquist y en continua.
        if (k == 0 || k == half) c = c.real();

        // Transformada inversa como conjugada de la directa.
        work[k] = std::conj (c);
        if (k > 0 && k < half) work[n - k] = c;
    }

    fft.transform (work);

    const int fade = length / 8;
    for (int i = 0; i < length; ++i)
    {
        double window = 1.0;
        if (i < latency / 2)        window = 0.5 - 0.5 * std::cos (pi * (i + 0.5) / (latency / 2));
        else if (i >= length - fade) window = 0.5 - 0.5 * std::cos (pi * (length - i - 0.5) / fade);
        out[i] = work[i].real() / n * window;
    }
}
} // namespace heberix
