// Pruebas del motor de audio (sin JUCE).
#include "DSP/EqEngine.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <random>
#include <vector>

using namespace heberix;

static std::atomic<long> allocations { 0 };
void* operator new (std::size_t n) { ++allocations; if (void* p = std::malloc (n)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK   " : "FALLO", what);
    if (! ok) ++failures;
}

static EngineSettings flat()
{
    EngineSettings s;
    for (int i = 0; i < numBands; ++i)
        s.bands[size_t (i)].freq = 50.0 * std::pow (2.0, i);
    return s;
}

static void run (EqEngine& e, std::vector<float>& l, std::vector<float>& r, const EngineSettings& s, int block)
{
    for (size_t pos = 0; pos < l.size(); pos += size_t (block))
    {
        float* data[] { l.data() + pos, r.data() + pos };
        e.process (data, 2, int (std::min (size_t (block), l.size() - pos)), s);
    }
}

struct Measurement { double db, phase; };

static Measurement measure (const EngineSettings& s, double freq, double fs)
{
    EqEngine e;
    e.prepare (fs, s);
    std::vector<float> l (size_t (fs), 0.0f);
    for (size_t i = 0; i < l.size(); ++i) l[i] = float (0.1 * std::sin (2.0 * pi * freq * double (i) / fs));
    auto r = l;
    run (e, l, r, s, 480);

    // Proyección sobre seno y coseno (medio segundo estable), descontando la latencia declarada.
    const int latency = e.getLatency (s.naturalPhase);
    double re = 0.0, im = 0.0;
    for (size_t i = l.size() / 2; i < l.size(); ++i)
    {
        const double a = 2.0 * pi * freq * (double (i) - latency) / fs;
        re += double (l[i]) * std::sin (a);
        im += double (l[i]) * std::cos (a);
    }
    const double scale = 2.0 / double (l.size() / 2) / 0.1;
    return { 20.0 * std::log10 (std::hypot (re, im) * scale), std::atan2 (im, re) };
}

int main()
{
    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::uniform_real_distribution<double> unit (0.0, 1.0);

    auto makeNoise = [&] (size_t n) { std::vector<float> v (n); for (auto& x : v) x = noise (rng); return v; };

    // 1. Plano = identidad.
    {
        EqEngine e; const auto s = flat(); e.prepare (48000, s);
        auto l = makeNoise (48000), r = l; const auto ref = l;
        run (e, l, r, s, 512);
        float err = 0; for (size_t i = 0; i < l.size(); ++i) err = std::max (err, std::abs (l[i] - ref[i]));
        check (err < 1.0e-6f, "EQ plano no altera la señal");
    }

    // 2. El audio coincide con la respuesta calculada de los coeficientes.
    {
        double worst = 0.0;
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int t = 0; t < numFilterTypes; ++t)
                for (double f : { 100.0, 1000.0, 6000.0 })
                {
                    auto s = flat();
                    s.bands[3] = { true, FilterType (t), t == int (FilterType::BoostCut) ? 100.0 : 1000.0, 9.0, 1.3 };
                    const auto c = design (s.bands[3].analog(), fs);
                    const double expected = 20.0 * std::log10 (std::abs (c.response (2.0 * pi * f / fs)));
                    if (expected > -50.0) worst = std::max (worst, std::abs (measure (s, f, fs).db - expected));
                }
        std::printf ("      error máximo: %.4f dB\n", worst);
        check (worst < 0.05, "audio y curva coinciden (6 tipos, 44.1-192 kHz)");
    }

    // 3. Ajuste al modelo analógico, sin sobremuestreo, hasta 20 kHz.
    {
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            double worst = 0.0;
            for (int t : { int (FilterType::LowShelf), int (FilterType::Bell), int (FilterType::HighShelf) })
                for (double f : { 40.0, 200.0, 1000.0, 5000.0, 10000.0, 16000.0 })
                    for (double g : { -12.0, 6.0, 12.0 })
                        for (double q : { 0.707, 2.0 })
                        {
                            const auto h = Analog::make (FilterType (t), f, g, q, 0);
                            const auto c = design (h, fs);
                            for (int i = 0; i <= 300; ++i)
                            {
                                const double fr = 20.0 * std::pow (1000.0, i / 300.0);
                                worst = std::max (worst, std::abs (20.0 * std::log10 (std::abs (c.response (2 * pi * fr / fs)))
                                                                   - 10.0 * std::log10 (h.power (fr))));
                            }
                        }
            std::printf ("      %.0f Hz: error máximo campana/shelves %.3f dB\n", fs, worst);
            check (worst < 0.7, "magnitud cercana al modelo analógico");
        }
    }

    // 4. Ganancias de referencia, Boost/Cut, 30 kHz y canales.
    {
        auto s = flat();
        s.bands[2] = { true, FilterType::Bell, 1000.0, 6.0, 1.0 };
        check (std::abs (measure (s, 1000.0, 48000).db - 6.0) < 0.05, "campana +6 dB en su centro");
        s.bands[2] = { false, FilterType::Bell, 1000.0, 12.0, 1.0 };
        check (std::abs (measure (s, 1000.0, 48000).db) < 0.01, "banda apagada no actúa");
        s.bands[2] = { true, FilterType::Bell, 30000.0, 9.0, 2.0 };
        check (std::abs (measure (s, 30000.0, 96000).db - 9.0) < 0.3, "campana a 30 kHz (96 kHz)");

        s.bands[2] = { true, FilterType::BoostCut, 60.0, 8.0, 1.0, ChannelMode::Stereo, 0.0 };
        const double boosted = measure (s, 20.0, 48000).db;
        s.bands[2].cutDb = 10.0;
        const double both = measure (s, 20.0, 48000).db, dip = measure (s, 250.0, 48000).db;
        std::printf ("      Boost/Cut: 20 Hz %.2f -> %.2f dB, 250 Hz %.2f dB\n", boosted, both, dip);
        check (boosted > 6.0 && both > 2.0 && dip < -2.0, "Boost y Cut a la vez: realce grave y hueco por encima");

        auto channels = [&] (ChannelMode mode, double inL, double inR)
        {
            auto c = flat();
            c.bands[2] = { true, FilterType::Bell, 1000.0, 12.0, 1.0, mode };
            EqEngine e; e.prepare (48000, c);
            std::vector<float> l (48000), r (48000);
            for (size_t i = 0; i < l.size(); ++i)
            {
                const double x = 0.1 * std::sin (2.0 * pi * 1000.0 * double (i) / 48000.0);
                l[i] = float (inL * x); r[i] = float (inR * x);
            }
            run (e, l, r, c, 333);
            float pl = 0, pr = 0;
            for (size_t i = 24000; i < l.size(); ++i) { pl = std::max (pl, std::abs (l[i])); pr = std::max (pr, std::abs (r[i])); }
            return std::pair<double, double> { pl / 0.1, pr / 0.1 };
        };
        const double up = std::pow (10.0, 12.0 / 20.0);
        auto near = [] (std::pair<double, double> p, double a, double b) { return std::abs (p.first - a) < 0.03 && std::abs (p.second - b) < 0.03; };
        check (near (channels (ChannelMode::Left, 1, 1), up, 1), "modo Izquierda");
        check (near (channels (ChannelMode::Right, 1, 1), 1, up), "modo Derecha");
        check (near (channels (ChannelMode::Mid, 1, 1), up, up) && near (channels (ChannelMode::Mid, 1, -1), 1, 1), "modo Mid");
        check (near (channels (ChannelMode::Side, 1, -1), up, up) && near (channels (ChannelMode::Side, 1, 1), 1, 1), "modo Side");
    }

    // 5. Fase Natural: fase y magnitud frente al modelo analógico.
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        double phaseOn = 0, phaseOff = 0, magOn = 0;
        for (double centre : { 500.0, 5000.0, 10000.0, 14000.0 })
            for (double g : { -9.0, 9.0 })
            {
                auto s = flat();
                s.bands[5] = { true, FilterType::Bell, centre, g, 1.5 };
                const auto h = s.bands[5].analog();
                for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 14000.0, 18000.0 })
                {
                    const double target = std::arg (h.response (f));
                    for (bool natural : { false, true })
                    {
                        s.naturalPhase = natural;
                        const auto m = measure (s, f, fs);
                        const double diff = std::abs (std::arg (std::polar (1.0, m.phase - target))) * 180.0 / pi;
                        if (natural) { phaseOn = std::max (phaseOn, diff); magOn = std::max (magOn, std::abs (m.db - 10 * std::log10 (h.power (f)))); }
                        else           phaseOff = std::max (phaseOff, diff);
                    }
                }
            }
        std::printf ("      %.0f Hz: error de fase %.2f° (sin Fase Natural %.2f°), magnitud %.3f dB, latencia %d\n",
                     fs, phaseOn, phaseOff, magOn, naturalLatency (fs));
        check (phaseOn < 3.0 && phaseOn < phaseOff && magOn < 0.3, "Fase Natural acerca la fase al analógico");
    }

    // 6. Ruta de 64 bits.
    {
        auto s = flat(); s.bands[4].gainDb = 7.0;
        EqEngine a, b; a.prepare (48000, s); b.prepare (48000, s);
        std::vector<double> l (4800), r (4800); std::vector<float> fl (4800), fr (4800);
        for (size_t i = 0; i < l.size(); ++i) { fl[i] = fr[i] = noise (rng); l[i] = r[i] = double (fl[i]); }
        double* dd[] { l.data(), r.data() }; float* ff[] { fl.data(), fr.data() };
        a.process (dd, 2, 4800, s); b.process (ff, 2, 4800, s);
        double diff = 0; for (size_t i = 0; i < l.size(); ++i) diff = std::max (diff, std::abs (l[i] - double (fl[i])));
        check (diff < 1.0e-6, "rutas de 32 y 64 bits coinciden");
    }

    // 4. Automatización agresiva, bloques variables y entradas no finitas.
    {
        EqEngine e; auto s = flat(); e.prepare (44100, s);
        bool finite = true; float peak = 0; long before = 0, after = 0;
        std::vector<float> l (2048), r (2048);

        for (int block = 0; block < 4000; ++block)
        {
            for (auto& b : s.bands)
                if (unit (rng) < 0.1)
                    b = { unit (rng) < 0.8, FilterType (int (unit (rng) * 5.999)),
                          20.0 * std::pow (1500.0, unit (rng)), unit (rng) * 24.0 - 12.0, 0.1 * std::pow (180.0, unit (rng)),
                          ChannelMode (int (unit (rng) * 4.999)), unit (rng) * 16.0 };
            if (unit (rng) < 0.02) s.naturalPhase = ! s.naturalPhase;
            s.bypass = unit (rng) < 0.05;

            const int n = 1 + int (unit (rng) * 2047);
            for (int i = 0; i < n; ++i) { l[size_t (i)] = noise (rng) * 0.1f; r[size_t (i)] = l[size_t (i)]; }
            if (block == 100) { l[0] = std::numeric_limits<float>::quiet_NaN(); r[0] = std::numeric_limits<float>::infinity(); }
            if (block == 200) { s.bands[0].freq = std::nan (""); s.bands[1].q = -5.0; s.bands[2].gainDb = 1.0e9; }

            float* data[] { l.data(), r.data() };
            before = allocations.load();
            e.process (data, 2, n, s);
            after += allocations.load() - before;

            for (int i = 0; i < n; ++i)
            {
                finite = finite && std::isfinite (l[size_t (i)]) && std::isfinite (r[size_t (i)]);
                peak = std::max (peak, std::abs (l[size_t (i)]));
            }
        }
        std::printf ("      pico máximo: %.2f\n", double (peak));
        check (finite, "sin NaN/Inf con automatización aleatoria");
        check (peak < 2000.0f, "salida acotada con automatización aleatoria");
        check (after == 0, "process() no asigna memoria");
    }

    // 5. Estéreo: canales idénticos producen salidas idénticas.
    {
        EqEngine e; auto s = flat(); s.bands[1].gainDb = 8.0; e.prepare (48000, s);
        auto l = makeNoise (9000), r = l;
        run (e, l, r, s, 97);
        check (l == r, "procesamiento estéreo consistente");
    }

    // 6. Sin clics: el mayor salto entre muestras no crece mucho al conmutar.
    {
        auto maxStep = [] (const std::vector<float>& v, size_t from)
        {
            float m = 0; for (size_t i = from; i < v.size(); ++i) m = std::max (m, std::abs (v[i] - v[i - 1])); return m;
        };
        auto switching = [&] (const char* what, EngineSettings a, EngineSettings b)
        {
            EqEngine e; e.prepare (48000, a);
            std::vector<float> l (24000);
            for (size_t i = 0; i < l.size(); ++i) l[i] = float (0.2 * std::sin (2.0 * pi * 220.0 * double (i) / 48000.0));
            auto r = l;
            std::vector<float> l1 (l.begin(), l.begin() + 12000), r1 = l1, l2 (l.begin() + 12000, l.end()), r2 = l2;
            run (e, l1, r1, a, 256);
            run (e, l2, r2, b, 256);
            l1.insert (l1.end(), l2.begin(), l2.end());
            const float steady = std::max (maxStep (std::vector<float> (l1.begin() + 6000, l1.begin() + 12000), 1),
                                           maxStep (l1, 20000));
            const float change = maxStep (std::vector<float> (l1.begin() + 11999, l1.begin() + 16000), 1);
            std::printf ("      %s: salto %.4f (estable %.4f)\n", what, double (change), double (steady));
            check (change < steady * 1.5f, what);
        };

        auto a = flat(); a.bands[2] = { true, FilterType::Bell, 220.0, 12.0, 2.0 };
        auto b = a; b.bypass = true;                        switching ("bypass sin clic", a, b);
        b = a; b.bands[2].enabled = false;                  switching ("apagar banda sin clic", a, b);
        b = a; b.bands[2].type = FilterType::HighPass;      switching ("cambio de tipo sin clic", a, b);
        b = a; b.bands[2].gainDb = -12.0;                   switching ("salto de ganancia sin clic", a, b);
        b = a; b.bands[2].freq = 5000.0;                    switching ("salto de frecuencia sin clic", a, b);
        b = a; b.bands[2].mode = ChannelMode::Side;         switching ("cambio de canal sin clic", a, b);
        b = a; b.naturalPhase = true;                       switching ("activar Fase Natural sin clic", a, b);
    }

    std::printf ("\n%d fallo(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
