#include "Parameters.h"

namespace heberix::params
{
namespace
{
    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float a, float b, float n) { return a * std::pow (b / a, juce::jlimit (0.0f, 1.0f, n)); },
                 [] (float a, float b, float v) { return juce::jlimit (0.0f, 1.0f, std::log (v / a) / std::log (b / a)); },
                 [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
    }

    /** Admite "2.5k", "2,5 kHz", "440", etc. */
    juce::String formatCut (float db) { return juce::String (db, 1) + " dB"; }

    float parseNumber (const juce::String& text)
    {
        const auto t = text.trim().replaceCharacter (',', '.').toLowerCase();
        return t.getFloatValue() * (t.containsChar ('k') ? 1000.0f : 1.0f);
    }

    std::unique_ptr<juce::AudioParameterFloat> floatParam (const juce::String& paramId, const juce::String& name,
                                                           juce::NormalisableRange<float> range, float def,
                                                           juce::String (*format) (float))
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId, 1 }, name, range, def,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([format] (float v, int) { return format (v); })
                .withValueFromStringFunction ([] (const juce::String& s) { return parseNumber (s); }));
    }
}

juce::String formatFreq (float hz)
{
    if (hz < 999.5f)  return juce::String (juce::roundToInt (hz)) + " Hz";
    if (hz < 9995.0f) return juce::String (hz / 1000.0f, 2) + " kHz";
    return juce::String (hz / 1000.0f, 1) + " kHz";
}

juce::String formatGain (float db)
{
    if (std::abs (db) < 0.05f) return "0.0 dB";
    return (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String formatQ (float q) { return juce::String (q, 2); }

const juce::StringArray& typeNames()
{
    static const juce::StringArray names { "Low Shelf", "Peak / Bell", "High Shelf", "High Pass", "Low Pass", "Boost/Cut" };
    return names;
}

const juce::StringArray& modeNames()
{
    static const juce::StringArray utf8 = []
    {
        juce::StringArray a;
        for (auto* n : { "Est\xc3\xa9reo", "Mid", "Side", "Izquierda", "Derecha" }) a.add (juce::String::fromUTF8 (n));
        return a;
    }();
    return utf8;
}

BandSettings defaultBand (int band)
{
    static constexpr double freqs[numBands] { 35, 120, 320, 1000, 2000, 4000, 8500, 16000 };
    BandSettings b;
    b.type = band == 0 ? FilterType::LowShelf : band == numBands - 1 ? FilterType::HighShelf : FilterType::Bell;
    b.freq = freqs[band];
    b.gainDb = 0.0;
    b.q = (band == 0 || band == numBands - 1) ? 0.7 : 1.0;
    return b;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (int i = 0; i < numBands; ++i)
    {
        const auto prefix = "Band " + juce::String (i + 1) + " ";
        const auto def = defaultBand (i);

        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id (i, "on"), 1 }, prefix + "On", true));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id (i, "type"), 1 }, prefix + "Type",
                                                                  typeNames(), int (def.type)));
        layout.add (floatParam (id (i, "freq"), prefix + "Frequency", logRange (float (minFreq), float (maxFreq)),
                                float (def.freq), formatFreq));
        layout.add (floatParam (id (i, "gain"), prefix + "Gain", { float (minGainDb), float (maxGainDb) },
                                0.0f, formatGain));
        layout.add (floatParam (id (i, "q"), prefix + "Q", logRange (float (minQ), float (maxQ)), float (def.q), formatQ));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id (i, "mode"), 1 }, prefix + "Channel",
                                                                  modeNames(), 0));
        layout.add (floatParam (id (i, "cut"), prefix + "Cut", { 0.0f, float (maxCutDb) }, 0.0f, formatCut));
    }

    layout.add (floatParam (output, "Output Trim", { -24.0f, 12.0f }, 0.0f, formatGain));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { bypass, 1 }, "Bypass", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { phase, 1 }, "Natural Phase", false));
    return layout;
}

Reader::Reader (juce::AudioProcessorValueTreeState& state)
{
    for (int i = 0; i < numBands; ++i)
        bands[size_t (i)] = { state.getRawParameterValue (id (i, "on")),
                              state.getRawParameterValue (id (i, "type")),
                              state.getRawParameterValue (id (i, "freq")),
                              state.getRawParameterValue (id (i, "gain")),
                              state.getRawParameterValue (id (i, "q")),
                              state.getRawParameterValue (id (i, "mode")),
                              state.getRawParameterValue (id (i, "cut")) };

    bypassValue = state.getRawParameterValue (bypass);
    outputValue = state.getRawParameterValue (output);
    phaseValue = state.getRawParameterValue (phase);
}

EngineSettings Reader::read() const noexcept
{
    EngineSettings s;

    for (int i = 0; i < numBands; ++i)
    {
        const auto& p = bands[size_t (i)];
        auto& b = s.bands[size_t (i)];
        b.enabled = p.on->load() > 0.5f;
        b.type = FilterType (juce::jlimit (0, numFilterTypes - 1, juce::roundToInt (p.type->load())));
        b.freq = p.freq->load();
        b.gainDb = p.gain->load();
        b.q = p.q->load();
        b.mode = ChannelMode (juce::jlimit (0, numChannelModes - 1, juce::roundToInt (p.mode->load())));
        b.cutDb = p.cut->load();
    }

    s.bypass = bypassValue->load() > 0.5f;
    s.outputGainDb = outputValue->load();
    s.naturalPhase = phaseValue->load() > 0.5f;
    return s;
}
} // namespace heberix::params
