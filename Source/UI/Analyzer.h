#pragma once
#include "../PluginProcessor.h"
#include "Theme.h"
#include "../DSP/NaturalPhase.h"

namespace heberix::ui
{
/** Espectro de entrada y salida. Todo el cálculo ocurre en el hilo de la interfaz. */
class Analyzer
{
public:
    static constexpr int size = 8192;

    explicit Analyzer (HeberixEqProcessor& p) : processor (p), fft (size), work (size) {}

    /** Devuelve true si hay algo nuevo que dibujar. */
    bool update()
    {
        const bool on = processor.analyzer.enabled;
        processor.analyzerActive = on;

        const bool a = traces[0].update (*this, processor.inputFifo, on && processor.analyzer.showInput);
        const bool b = traces[1].update (*this, processor.outputFifo, on && processor.analyzer.showOutput);
        return a || b;
    }

    void paint (juce::Graphics& g, juce::Rectangle<float> area, double maxFrequency) const
    {
        const auto& settings = processor.analyzer;
        if (! settings.enabled) return;

        if (settings.showInput)
            draw (g, area, maxFrequency, traces[0], juce::Colour (0x66a9b0b3), juce::Colour (0x14a9b0b3));
        if (settings.showOutput)
            draw (g, area, maxFrequency, traces[1], juce::Colour (0x99ffb454), juce::Colour (0x22ffb454));
    }

private:
    struct Trace
    {
        std::vector<float> ring = std::vector<float> (size, 0.0f);
        std::vector<float> power = std::vector<float> (size / 2 + 1, 0.0f);
        int position = 0, idle = 0;
        bool silent = true;

        bool update (Analyzer& owner, SpectrumFifo& fifo, bool wanted)
        {
            float chunk[2048];
            int received = 0;

            for (int n; (n = fifo.pull (chunk, 2048)) > 0; received += n)
                for (int i = 0; i < n; ++i)
                {
                    ring[size_t (position)] = chunk[i];
                    position = (position + 1) % size;
                }

            idle = received > 0 ? 0 : idle + 1;
            if (! wanted || (silent && received == 0)) return false;
            if (idle > 6) std::fill (ring.begin(), ring.end(), 0.0f);    // el host se ha detenido

            for (int i = 0; i < size; ++i)
            {
                const double window = 0.5 - 0.5 * std::cos (2.0 * pi * i / size);
                owner.work[size_t (i)] = double (ring[size_t ((position + i) % size)]) * window;
            }
            owner.fft.transform (owner.work.data());

            static constexpr float release[] { 0.55f, 0.80f, 0.93f };
            const float keep = release[juce::jlimit (0, 2, owner.processor.analyzer.speed)];
            float highest = 0.0f;

            for (size_t k = 0; k < power.size(); ++k)
            {
                const float now = float (std::norm (owner.work[k]) * (16.0 / (double (size) * size)));   // seno 0 dBFS = 1
                power[k] = now > power[k] ? now + 0.3f * (power[k] - now) : now + keep * (power[k] - now);
                highest = juce::jmax (highest, power[k]);
            }
            silent = highest < 1.0e-14f;
            return true;
        }
    };

    void draw (juce::Graphics& g, juce::Rectangle<float> area, double maxFrequency, const Trace& trace,
               juce::Colour line, juce::Colour fill) const
    {
        if (trace.silent) return;

        const auto& s = processor.analyzer;
        const double fs = processor.getCurrentSampleRate(), bin = fs / size;
        const double halfWidth = s.smoothing > 0 ? std::pow (2.0, 0.5 / s.smoothing) : 1.0;
        const double limit = std::min (maxFrequency, fs * 0.5);
        const int steps = int (area.getWidth() / 3.0f);
        juce::Path path;
        float lastX = area.getX();

        for (int n = 0; n <= steps; ++n)
        {
            const double f = 20.0 * std::pow (maxFrequency / 20.0, double (n) / steps);
            if (f > limit) break;

            const double step = std::pow (maxFrequency / 20.0, 0.5 / steps);
            const double width = std::max (halfWidth, step);
            const int lo = juce::jlimit (0, size / 2, int (std::floor (f / width / bin)));
            const int hi = juce::jlimit (0, size / 2, int (std::ceil (f * width / bin)));

            float value = 0.0f;
            if (hi - lo <= 2)     // menos resolución que píxeles: interpolar
            {
                const double pos = juce::jlimit (0.0, double (size / 2 - 1), f / bin);
                const int k = int (pos);
                value = trace.power[size_t (k)] + float (pos - k) * (trace.power[size_t (k + 1)] - trace.power[size_t (k)]);
            }
            else
            {
                for (int k = lo; k <= hi; ++k) value += trace.power[size_t (k)];
                value /= float (hi - lo + 1);
            }

            const double db = 10.0 * std::log10 (double (value) + 1.0e-20) + s.tilt * std::log2 (f / 1000.0);
            const float y = area.getY() + float (juce::jlimit (0.0, 1.0, (s.topDb - db) / s.rangeDb)) * area.getHeight();
            lastX = area.getX() + area.getWidth() * float (n) / float (steps);

            if (n == 0) path.startNewSubPath (lastX, y);
            else        path.lineTo (lastX, y);
        }

        if (path.isEmpty()) return;
        juce::Path closed (path);
        closed.lineTo (lastX, area.getBottom());
        closed.lineTo (area.getX(), area.getBottom());
        closed.closeSubPath();
        g.setColour (fill);
        g.fillPath (closed);
        g.setColour (line);
        g.strokePath (path, juce::PathStrokeType (1.3f));
    }

    HeberixEqProcessor& processor;
    Fft fft;
    std::vector<std::complex<double>> work;
    std::array<Trace, 2> traces;
};
} // namespace heberix::ui
