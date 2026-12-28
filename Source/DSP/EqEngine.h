#pragma once
// Cadena de 8 bandas + Fase Natural + bypass + trim.
// Apta para el hilo de audio: process() no asigna memoria ni bloquea.

#include "NaturalPhase.h"
#include <array>
#include <memory>

namespace heberix
{
constexpr int numBands = 8;
constexpr int maxChannels = 2;

enum class ChannelMode { Stereo = 0, Mid, Side, Left, Right };
constexpr int numChannelModes = 5;

struct BandSettings
{
    bool enabled = true;
    FilterType type = FilterType::Bell;
    double freq = 1000.0, gainDb = 0.0, q = 1.0;
    ChannelMode mode = ChannelMode::Stereo;
    double cutDb = 0.0;                        // solo Boost/Cut

    Analog analog() const { return Analog::make (type, freq, gainDb, q, cutDb); }
};

struct EngineSettings
{
    std::array<BandSettings, numBands> bands;
    double outputGainDb = 0.0;
    bool bypass = false;
    bool naturalPhase = false;
};

/** Rampa lineal hacia un objetivo. */
class Ramp
{
public:
    void prepare (double sampleRate, double seconds) { length = std::max (1, int (sampleRate * seconds)); }
    void snap (double v) { current = target = v; remaining = 0; }

    void setTarget (double v)
    {
        if (std::abs (v - target) < 1.0e-12) return;
        target = v;
        remaining = length;
        step = (target - current) / double (length);
    }

    double advance (int samples)
    {
        if (remaining > 0)
        {
            const int n = std::min (samples, remaining);
            current += step * n;
            remaining -= n;
            if (remaining == 0) current = target;
        }
        return current;
    }

    double next() { return advance (1); }
    double value() const { return current; }
    double goal() const { return target; }
    bool moving() const { return remaining > 0; }

private:
    double current = 0.0, target = 0.0, step = 0.0;
    int remaining = 0, length = 1;
};

class EqEngine
{
public:
    static constexpr int controlInterval = 32;      // muestras entre rediseños durante una rampa
    static constexpr int firInterval = 512;         // muestras entre rediseños del FIR (a 48 kHz)

    EqEngine()
    {
        for (auto& c : channels)
        {
            c.history.assign (size_t (firTaps * 4 * 2), 0.0);
            c.taps.assign (size_t (firTaps * 4), 0.0);
            c.nextTaps = c.taps;
        }
        dryHistory.assign (size_t (maxChannels * (firTaps + 1)), 0.0);
    }

    void prepare (double newSampleRate, const EngineSettings& s)
    {
        sampleRate = (std::isfinite (newSampleRate) && newSampleRate > 0.0) ? newSampleRate : 44100.0;
        length = firLength (sampleRate);
        latency = naturalLatency (sampleRate);

        // Tablas del diseño del FIR (solo aquí se asigna memoria).
        const int size = firFftSize (sampleRate);
        if (fft == nullptr || fft->size() != size)
        {
            fft = std::make_unique<Fft> (size);
            work.assign (size_t (size), {});
            tangent.resize (size_t (size / 2 + 1));
            for (int k = 0; k <= size / 2; ++k)
                tangent[size_t (k)] = std::tan (std::min (pi * k / size, pi * 0.49995));
        }

        for (auto& b : bands)
        {
            b.logFreq.prepare (sampleRate, 0.03);
            b.gain.prepare (sampleRate, 0.03);
            b.logQ.prepare (sampleRate, 0.03);
            b.cut.prepare (sampleRate, 0.03);
            b.mix.prepare (sampleRate, 0.01);
        }

        outputGain.prepare (sampleRate, 0.02);
        wet.prepare (sampleRate, 0.02);
        phaseFade.prepare (sampleRate, 0.015);
        snapTo (s);
    }

    /** Aplica los ajustes sin rampas y limpia la memoria de los filtros. */
    void snapTo (const EngineSettings& s)
    {
        for (int i = 0; i < numBands; ++i)
        {
            auto& b = bands[size_t (i)];
            const auto& in = s.bands[size_t (i)];
            b.type = b.wantedType = in.type;
            b.mode = b.wantedMode = in.mode;
            b.wantedEnabled = in.enabled;
            b.logFreq.snap (std::log (safeClamp (in.freq, minFreq, maxFreq, 1000.0)));
            b.gain.snap (safeClamp (in.gainDb, minGainDb, maxGainDb, 0.0));
            b.logQ.snap (std::log (safeClamp (in.q, minQ, maxQ, 0.707)));
            b.cut.snap (safeClamp (in.cutDb, 0.0, maxCutDb, 0.0));
            b.mix.snap (in.enabled ? 1.0 : 0.0);
            b.update (sampleRate);
        }

        outputGain.snap (dbToGain (s.outputGainDb));
        wet.snap (s.bypass ? 0.0 : 1.0);
        natural = wantedNatural = s.naturalPhase;
        warmUp = 0;
        phaseFade.snap (1.0);
        reset();

        if (natural)
            for (int ch = 0; ch < maxChannels; ++ch)
            {
                designFir (ch, channels[size_t (ch)].taps);
                channels[size_t (ch)].nextTaps = channels[size_t (ch)].taps;
            }
        firDirty = false;
    }

    void reset()
    {
        for (auto& b : bands)
            for (auto& st : b.state)
                st.reset();

        for (auto& c : channels)
        {
            std::fill (c.history.begin(), c.history.end(), 0.0);
            c.position = 0;
            c.fade = 0;
        }

        std::fill (dryHistory.begin(), dryHistory.end(), 0.0);
        dryPosition = 0;
        sinceFir = 0;
        pendingRight = false;
    }

    int getLatency (bool naturalPhaseEnabled) const { return naturalPhaseEnabled ? latency : 0; }

    template <typename Sample>
    void process (Sample* const* data, int numChannels, int numSamples, const EngineSettings& s)
    {
        numChannels = std::min (numChannels, maxChannels);
        if (numChannels <= 0 || numSamples <= 0) return;

        setTargets (s);

        for (int start = 0; start < numSamples; start += controlInterval)
            processChunk (data, numChannels, start, std::min (controlInterval, numSamples - start));
    }

private:
    struct Band
    {
        Ramp logFreq, gain, logQ, cut, mix;
        FilterType type = FilterType::Bell, wantedType = FilterType::Bell;
        ChannelMode mode = ChannelMode::Stereo, wantedMode = ChannelMode::Stereo;
        bool wantedEnabled = true;
        Analog prototype;
        Coeffs coeffs;
        std::array<State, maxChannels> state;

        void update (double fs)
        {
            prototype = Analog::make (type, std::exp (logFreq.value()), gain.value(), std::exp (logQ.value()), cut.value());
            coeffs = design (prototype, fs);
        }
    };

    struct FirChannel
    {
        std::vector<double> history, taps, nextTaps;
        int position = 0, fade = 0;
    };

    static double dbToGain (double db) { return std::pow (10.0, safeClamp (db, -24.0, 12.0, 0.0) / 20.0); }

    void setTargets (const EngineSettings& s)
    {
        for (int i = 0; i < numBands; ++i)
        {
            auto& b = bands[size_t (i)];
            const auto& in = s.bands[size_t (i)];
            b.logFreq.setTarget (std::log (safeClamp (in.freq, minFreq, maxFreq, 1000.0)));
            b.gain.setTarget (safeClamp (in.gainDb, minGainDb, maxGainDb, 0.0));
            b.logQ.setTarget (std::log (safeClamp (in.q, minQ, maxQ, 0.707)));
            b.cut.setTarget (safeClamp (in.cutDb, 0.0, maxCutDb, 0.0));
            b.wantedType = in.type;
            b.wantedMode = in.mode;
            b.wantedEnabled = in.enabled;
        }

        outputGain.setTarget (dbToGain (s.outputGainDb));
        wet.setTarget (s.bypass ? 0.0 : 1.0);
        wantedNatural = s.naturalPhase;
    }

    /** ¿La banda afecta al canal ch? En mono, Mid equivale a la señal y Side/Right no actúan. */
    static bool affects (ChannelMode mode, int ch)
    {
        switch (mode)
        {
            case ChannelMode::Stereo: return true;
            case ChannelMode::Mid:
            case ChannelMode::Left:   return ch == 0;
            case ChannelMode::Side:
            case ChannelMode::Right:  return ch == 1;
        }
        return true;
    }

    /**
        Corrección de un canal físico. Las bandas Mid/Side mezclan canales: para ellas se usa la
        media de la corrección Mid y Side en ambos lados (aproximación documentada).
    */
    void designFir (int ch, std::vector<double>& out)
    {
        struct Active { const Band* band; bool midSide; };
        std::array<Active, numBands> active {};
        int count = 0;

        for (const auto& b : bands)
        {
            const bool midSide = b.mode == ChannelMode::Mid || b.mode == ChannelMode::Side;
            if (b.mix.goal() > 0.0 && (midSide || affects (b.mode, ch)))
                active[size_t (count++)] = { &b, midSide };
        }

        const double binHz = sampleRate / fft->size();

        designCorrection (*fft, work.data(), out.data(), length, latency, [&] (int k)
        {
            std::complex<double> num (1.0, 0.0), den (1.0, 0.0);
            const double f = k * binHz, t = tangent[size_t (k)];

            for (int i = 0; i < count; ++i)
            {
                const auto& b = *active[size_t (i)].band;
                const auto& h = b.prototype;
                const auto& c = b.coeffs;

                const double x = f / h.f0, x2 = x * x;
                const std::complex<double> an (h.n0 - h.n2 * x2, h.n1 * x), ad (h.d0 - h.d2 * x2, h.d1 * x);
                const double u = t / c.g;
                const std::complex<double> dd (1.0 - u * u, c.k * u),
                                           dn (c.m0 * dd.real() + c.m2, c.m0 * dd.imag() + c.m1 * u);

                auto bandNum = mul (an, dd), bandDen = mul (ad, dn);
                if (std::norm (bandDen) < 1.0e-18) continue;
                if (active[size_t (i)].midSide) { bandNum += bandDen; bandDen *= 2.0; }

                num = mul (num, bandNum);
                den = mul (den, bandDen);
            }

            const double d = std::norm (den);
            return d > 0.0 ? mul (num, std::conj (den)) / d : std::complex<double> (1.0, 0.0);
        });
    }

    /** Si ninguna banda es solo Izquierda o Derecha, ambos canales usan el mismo FIR. */
    bool channelsShareFir() const
    {
        for (const auto& b : bands)
            if (b.mix.goal() > 0.0 && (b.mode == ChannelMode::Left || b.mode == ChannelMode::Right))
                return false;
        return true;
    }

    template <typename Sample>
    void processChunk (Sample* const* data, int numChannels, int start, int n)
    {
        double dry[maxChannels][controlInterval];
        double sig[maxChannels][controlInterval];

        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < n; ++i)
            {
                const double x = double (data[ch][start + i]);
                dry[ch][i] = sig[ch][i] = std::isfinite (x) ? x : 0.0;
            }

        // Cambio de modo de fase: fundido a silencio, cambio de latencia y vuelta.
        if (wantedNatural != natural)
        {
            phaseFade.setTarget (0.0);

            if (phaseFade.value() <= 0.0)
            {
                natural = wantedNatural;
                for (auto& c : channels) { std::fill (c.history.begin(), c.history.end(), 0.0); c.fade = 0; }
                std::fill (dryHistory.begin(), dryHistory.end(), 0.0);
                if (natural)
                    for (int ch = 0; ch < maxChannels; ++ch)
                        designFir (ch, channels[size_t (ch)].taps);
                warmUp = length;   // silencio mientras se llenan el FIR y el retardo
            }
        }
        else if (warmUp > 0)
            warmUp = std::max (0, warmUp - n);
        else
            phaseFade.setTarget (1.0);

        for (auto& b : bands)
            processBand (b, sig, numChannels, n);

        if (natural)
        {
            sinceFir += n;
            const int interval = firInterval * (length / firTaps);

            // Un solo diseño por tramo, para repartir el coste entre bloques.
            if (pendingRight && channels[1].fade == 0)
            {
                designFir (1, channels[1].nextTaps);
                channels[1].fade = length;
                pendingRight = false;
            }
            else if (firDirty && sinceFir >= interval && channels[0].fade == 0 && channels[1].fade == 0)
            {
                designFir (0, channels[0].nextTaps);
                channels[0].fade = length;

                if (numChannels == 2)
                {
                    if (channelsShareFir())
                    {
                        std::copy (channels[0].nextTaps.begin(), channels[0].nextTaps.end(), channels[1].nextTaps.begin());
                        channels[1].fade = length;
                    }
                    else
                        pendingRight = true;
                }
                firDirty = false;
                sinceFir = 0;
            }

            for (int ch = 0; ch < numChannels; ++ch)
                convolve (channels[size_t (ch)], sig[ch], n);

            delayDry (dry, numChannels, n);
        }

        for (int i = 0; i < n; ++i)
        {
            const double g = outputGain.next();
            const double w = wet.next();
            const double p = phaseFade.next();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                // Con bypass completo la salida es la entrada (retrasada en Fase Natural).
                const double y = w <= 0.0 ? dry[ch][i] : dry[ch][i] + w * (sig[ch][i] * g - dry[ch][i]);
                data[ch][start + i] = Sample (y * p);
            }
        }
    }

    void convolve (FirChannel& c, double* io, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            // Historia duplicada para leer siempre un tramo contiguo.
            c.position = c.position == 0 ? length - 1 : c.position - 1;
            c.history[size_t (c.position)] = c.history[size_t (c.position + length)] = io[i];
            const double* x = c.history.data() + c.position;

            double y = dot (c.taps.data(), x);

            if (c.fade > 0)
            {
                const double t = 1.0 - double (c.fade) / length;
                y += t * (dot (c.nextTaps.data(), x) - y);
                if (--c.fade == 0) std::copy (c.nextTaps.begin(), c.nextTaps.begin() + length, c.taps.begin());
            }

            io[i] = y;
        }
    }

    double dot (const double* h, const double* x) const
    {
        double a = 0.0, b = 0.0, c = 0.0, d = 0.0;
        for (int k = 0; k < length; k += 4)
        {
            a += h[k] * x[k];
            b += h[k + 1] * x[k + 1];
            c += h[k + 2] * x[k + 2];
            d += h[k + 3] * x[k + 3];
        }
        return (a + b) + (c + d);
    }

    void delayDry (double (&dry)[maxChannels][controlInterval], int numChannels, int n)
    {
        const int size = latency + 1;

        for (int i = 0; i < n; ++i)
        {
            const int read = (dryPosition + 1) % size;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                double* line = dryHistory.data() + ch * (firTaps + 1);
                line[dryPosition] = dry[ch][i];
                dry[ch][i] = line[read];
            }
            dryPosition = read;
        }
    }

    void processBand (Band& b, double (&sig)[maxChannels][controlInterval], int numChannels, int n)
    {
        // Cambios de tipo o de canal: fundido a seco, cambio y fundido de vuelta.
        const bool switching = b.type != b.wantedType || b.mode != b.wantedMode;
        bool redesign = false;

        if (switching && b.mix.value() <= 0.0)
        {
            b.type = b.wantedType;
            b.mode = b.wantedMode;
            for (auto& st : b.state) st.reset();
            redesign = true;
        }

        const double wantedMix = b.wantedEnabled && b.type == b.wantedType && b.mode == b.wantedMode ? 1.0 : 0.0;
        if (std::abs (wantedMix - b.mix.goal()) > 0.5) firDirty = true;
        b.mix.setTarget (wantedMix);

        redesign = redesign || b.logFreq.moving() || b.gain.moving() || b.logQ.moving() || b.cut.moving();
        b.logFreq.advance (n);
        b.gain.advance (n);
        b.logQ.advance (n);
        b.cut.advance (n);

        if (redesign)
        {
            b.update (sampleRate);
            firDirty = true;
        }

        if (b.mix.value() <= 0.0 && ! b.mix.moving())
        {
            for (auto& st : b.state) st.reset();
            return;
        }

        const bool midSide = numChannels == 2 && (b.mode == ChannelMode::Mid || b.mode == ChannelMode::Side);

        for (int i = 0; i < n; ++i)
        {
            const double m = b.mix.next();

            if (midSide)
            {
                const int which = b.mode == ChannelMode::Mid ? 0 : 1;
                const double mid = 0.5 * (sig[0][i] + sig[1][i]), side = 0.5 * (sig[0][i] - sig[1][i]);
                const double x = which == 0 ? mid : side;
                auto& st = b.state[size_t (which)];
                double y = st.process (b.coeffs, x);
                if (! std::isfinite (y)) { st.reset(); y = x; }
                const double delta = m * (y - x);
                sig[0][i] += delta;
                sig[1][i] += which == 0 ? delta : -delta;
                continue;
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                if (! affects (b.mode, ch)) continue;

                const double x = sig[ch][i];
                auto& st = b.state[size_t (ch)];
                double y = st.process (b.coeffs, x);
                if (! std::isfinite (y)) { st.reset(); y = x; }
                sig[ch][i] = x + m * (y - x);
            }
        }
    }

    double sampleRate = 44100.0;
    int length = firTaps, latency = firTaps / 4;
    std::array<Band, numBands> bands;
    Ramp outputGain, wet, phaseFade;

    std::unique_ptr<Fft> fft;
    std::vector<std::complex<double>> work;
    std::vector<double> tangent;
    std::array<FirChannel, maxChannels> channels;
    std::vector<double> dryHistory;
    int dryPosition = 0, sinceFir = 0;
    bool natural = false, wantedNatural = false, firDirty = false, pendingRight = false;
    int warmUp = 0;
};
} // namespace heberix
