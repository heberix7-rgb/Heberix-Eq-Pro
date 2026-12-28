#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/EqEngine.h"

namespace heberix::params
{
inline const juce::String bypass { "bypass" };
inline const juce::String output { "output" };
inline const juce::String phase { "natural_phase" };

/** band empieza en 0; el ID visible empieza en 1 (p. ej. "b1_freq"). */
inline juce::String id (int band, const char* name) { return "b" + juce::String (band + 1) + "_" + name; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
BandSettings defaultBand (int band);

juce::String formatFreq (float hz);
juce::String formatGain (float db);
juce::String formatQ (float q);

const juce::StringArray& typeNames();
const juce::StringArray& modeNames();

/** Punteros a los valores atómicos; se resuelven una vez y se leen en el hilo de audio. */
class Reader
{
public:
    explicit Reader (juce::AudioProcessorValueTreeState&);
    EngineSettings read() const noexcept;

private:
    struct Band { std::atomic<float>* on; std::atomic<float>* type; std::atomic<float>* freq;
                  std::atomic<float>* gain; std::atomic<float>* q;
                  std::atomic<float>* mode; std::atomic<float>* cut; };
    std::array<Band, numBands> bands {};
    std::atomic<float>* bypassValue = nullptr;
    std::atomic<float>* outputValue = nullptr;
    std::atomic<float>* phaseValue = nullptr;
};
} // namespace heberix::params
