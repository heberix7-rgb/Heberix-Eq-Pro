// Mide el coste del motor: porcentaje de un núcleo respecto al tiempo real (estéreo, 8 bandas).
#include "DSP/EqEngine.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace heberix;

int main()
{
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> noise (-0.3f, 0.3f);
    constexpr int block = 256;

    for (double fs : { 48000.0, 96000.0 })
        for (int scenario = 0; scenario < 4; ++scenario)
        {
            const bool natural = scenario == 1 || scenario == 3, moving = scenario >= 2;
            EngineSettings s;
            for (int i = 0; i < numBands; ++i)
                s.bands[size_t (i)] = { true, FilterType::Bell, 60.0 * std::pow (2.1, i), 4.0, 1.2 };
            s.naturalPhase = natural;

            EqEngine e;
            e.prepare (fs, s);
            std::vector<float> l (block), r (block);
            const int blocks = int (fs * 20 / block);
            double seconds = 0.0, worst = 0.0;

            for (int n = 0; n < blocks; ++n)
            {
                for (int i = 0; i < block; ++i) l[size_t (i)] = r[size_t (i)] = noise (rng);
                if (moving)
                    for (int i = 0; i < numBands; ++i)
                        s.bands[size_t (i)].gainDb = 6.0 * std::sin (n * 0.05 + i);

                float* data[] { l.data(), r.data() };
                const auto t0 = std::chrono::steady_clock::now();
                e.process (data, 2, block, s);
                const double dt = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                seconds += dt;
                worst = std::max (worst, dt);
            }

            std::printf ("%6.0f Hz  %-13s %-22s media %6.2f %%   peor bloque %6.1f %%\n", fs,
                         natural ? "Fase Natural" : "sin latencia", moving ? "8 bandas automatizadas" : "8 bandas estáticas",
                         100.0 * seconds / (blocks * block / fs), 100.0 * worst / (block / fs));
        }
}
