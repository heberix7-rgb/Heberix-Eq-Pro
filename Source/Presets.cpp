#include "Presets.h"

namespace heberix::presets
{
namespace
{
    using T = FilterType;
    using M = ChannelMode;
    struct Band { T type; float freq, gain, q; M mode = M::Stereo; float cut = 0.0f; };
    struct Preset { const char* name; float output; Band bands[numBands]; };

    // El primero (Plano) coincide con los valores por defecto de los parámetros.
    const Preset table[] =
    {
        { "Plano", 0.0f,
          { { T::LowShelf, 35, 0, 0.7f }, { T::Bell, 120, 0, 1 }, { T::Bell, 320, 0, 1 }, { T::Bell, 1000, 0, 1 },
            { T::Bell, 2000, 0, 1 }, { T::Bell, 4000, 0, 1 }, { T::Bell, 8500, 0, 1 }, { T::HighShelf, 16000, 0, 0.7f } } },
        { "Vocal equilibrado", -1.5f,
          { { T::HighPass, 75, 0, 0.71f }, { T::LowShelf, 160, -1.0f, 0.7f }, { T::Bell, 300, -2.5f, 1.2f },
            { T::Bell, 700, -1.0f, 1.4f }, { T::Bell, 1800, 1.0f, 1.0f }, { T::Bell, 3500, 2.5f, 1.1f },
            { T::Bell, 7000, -1.5f, 3.0f }, { T::HighShelf, 11000, 2.5f, 0.7f } } },
        { "Voz: presencia y aire", -3.0f,
          { { T::HighPass, 90, 0, 0.71f }, { T::Bell, 200, -1.5f, 1 }, { T::Bell, 400, -2.0f, 1.4f },
            { T::Bell, 1000, 0, 1 }, { T::Bell, 2500, 1.5f, 1 }, { T::Bell, 5000, 3.0f, 0.9f },
            { T::Bell, 7500, -1.0f, 3.5f }, { T::HighShelf, 12000, 4.0f, 0.7f } } },
        { "Bombo con pegada", -3.0f,
          { { T::HighPass, 28, 0, 0.71f }, { T::Bell, 60, 4.0f, 1.2f }, { T::Bell, 300, -5.0f, 1.3f },
            { T::Bell, 700, -2.0f, 1 }, { T::Bell, 2000, 0, 1 }, { T::Bell, 4000, 3.5f, 1.4f },
            { T::Bell, 8500, 0, 1 }, { T::LowPass, 14000, 0, 0.71f } } },
        { "Guitarra limpia", -1.5f,
          { { T::HighPass, 80, 0, 0.71f }, { T::Bell, 150, -1.5f, 1 }, { T::Bell, 350, -2.0f, 1.2f },
            { T::Bell, 800, 0, 1 }, { T::Bell, 2200, 2.0f, 1 }, { T::Bell, 4000, 1.5f, 1.2f },
            { T::Bell, 8500, 0, 1 }, { T::HighShelf, 9000, 1.5f, 0.7f } } },
        { "Master suave", -1.5f,
          { { T::LowShelf, 90, 1.0f, 0.7f }, { T::Bell, 120, 0, 1 }, { T::Bell, 300, -0.8f, 0.8f },
            { T::Bell, 1000, 0, 1 }, { T::Bell, 2000, 0, 1 }, { T::Bell, 4000, 0.5f, 0.8f },
            { T::Bell, 8500, 0, 1 }, { T::HighShelf, 12000, 1.2f, 0.7f } } },
        { "Efecto teléfono", 0.0f,
          { { T::HighPass, 350, 0, 0.71f }, { T::HighPass, 350, 0, 0.71f }, { T::Bell, 900, 3.0f, 1 },
            { T::Bell, 1800, 3.0f, 1.2f }, { T::Bell, 2000, 0, 1 }, { T::Bell, 4000, 0, 1 },
            { T::LowPass, 3200, 0, 0.71f }, { T::LowPass, 3200, 0, 0.71f } } },
        { "Graves Boost/Cut", -3.0f,
          { { T::BoostCut, 60, 6.0f, 0.7f, M::Stereo, 6.0f }, { T::Bell, 120, 0, 1 }, { T::Bell, 320, 0, 1 }, { T::Bell, 1000, 0, 1 },
            { T::Bell, 2000, 0, 1 }, { T::Bell, 4000, 0, 1 }, { T::Bell, 8500, 0, 1 }, { T::HighShelf, 16000, 0, 0.7f } } },
        { "Amplitud Mid/Side", -1.0f,
          { { T::HighPass, 120, 0, 0.71f, M::Side }, { T::Bell, 120, 0, 1 }, { T::Bell, 320, -1.5f, 1, M::Mid }, { T::Bell, 1000, 0, 1 },
            { T::Bell, 2500, 1.0f, 0.8f, M::Mid }, { T::Bell, 4000, 0, 1 }, { T::Bell, 8500, 1.5f, 0.8f, M::Side },
            { T::HighShelf, 12000, 2.0f, 0.7f, M::Side } } },
    };

    constexpr int numPresets = int (std::size (table));

    const Preset& get (int index) { return table[juce::jlimit (0, numPresets - 1, index)]; }

    /** Recorre (parámetro, valor normalizado) de un preset. */
    template <typename Fn>
    void forEachValue (juce::AudioProcessorValueTreeState& state, int index, Fn&& fn)
    {
        const auto& preset = get (index);
        auto visit = [&] (const juce::String& paramId, float value)
        {
            if (auto* p = state.getParameter (paramId))
                fn (*p, p->convertTo0to1 (value));
        };

        for (int i = 0; i < numBands; ++i)
        {
            const auto& b = preset.bands[i];
            visit (params::id (i, "on"), 1.0f);
            visit (params::id (i, "type"), float (int (b.type)));
            visit (params::id (i, "freq"), b.freq);
            visit (params::id (i, "gain"), b.gain);
            visit (params::id (i, "q"), b.q);
            visit (params::id (i, "mode"), float (int (b.mode)));
            visit (params::id (i, "cut"), b.cut);
        }

        visit (params::output, preset.output);
    }
}

int count() { return numPresets; }
juce::String name (int index) { return juce::String::fromUTF8 (get (index).name); }

EngineSettings settings (int index)
{
    EngineSettings s;
    const auto& p = get (index);

    for (int i = 0; i < numBands; ++i)
        s.bands[size_t (i)] = { true, p.bands[i].type, p.bands[i].freq, p.bands[i].gain, p.bands[i].q,
                                p.bands[i].mode, p.bands[i].cut };

    s.outputGainDb = p.output;
    return s;
}

void apply (juce::AudioProcessorValueTreeState& state, int index)
{
    forEachValue (state, index, [] (juce::RangedAudioParameter& p, float v)
    {
        p.beginChangeGesture();
        p.setValueNotifyingHost (v);
        p.endChangeGesture();
    });
}

bool matches (juce::AudioProcessorValueTreeState& state, int index)
{
    bool same = true;
    forEachValue (state, index, [&same] (juce::RangedAudioParameter& p, float v)
    {
        same = same && std::abs (p.getValue() - v) < 1.0e-3f;
    });
    return same;
}
} // namespace heberix::presets
