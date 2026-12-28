#pragma once
#include "Parameters.h"
#include "SpectrumFifo.h"

/** Ajustes del analizador: se guardan con el proyecto, no son automatizables. */
struct AnalyzerSettings
{
    bool enabled = true, showInput = true, showOutput = true;
    int rangeDb = 90;             // rango visible
    int topDb = 0;                // nivel de referencia (borde superior)
    int speed = 1;                // 0 rápida, 1 media, 2 lenta
    int smoothing = 12;           // fracción de octava (0 = sin suavizado)
    float tilt = 4.5f;            // dB/octava
};

class HeberixEqProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    HeberixEqProcessor();
    ~HeberixEqProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "HEBERIX EQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override;

    // Los presets se gestionan dentro del plugin, no como "programas" del host.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }

    void selectPreset (int index);                 // hilo de mensajes
    int getPresetIndex() const { return presetIndex.load(); }

    double getCurrentSampleRate() const { return currentSampleRate.load(); }
    /** Devuelve el pico acumulado desde la última lectura y lo pone a cero. */
    float readPeak (int channel) { return peaks[size_t (channel & 1)].exchange (0.0f); }

    std::atomic<int> editorWidth { 1254 };
    std::atomic<bool> useGpu { true };

    AnalyzerSettings analyzer;                     // hilo de mensajes
    SpectrumFifo inputFifo, outputFifo;            // audio -> interfaz
    std::atomic<bool> analyzerActive { false };

    void resetToFlat() { selectPreset (0); }
    bool savePresetFile (const juce::File&);
    bool loadPresetFile (const juce::File&);
    /** Comunica al host la latencia del modo de fase actual. */
    void updateLatency();

private:
    void timerCallback() override { updateLatency(); }
    template <typename Sample> void processInternal (juce::AudioBuffer<Sample>&, bool forceBypass);

    juce::AudioProcessorValueTreeState state;
    heberix::params::Reader reader;
    heberix::EqEngine engine;

    std::atomic<int> presetIndex { 0 };
    std::atomic<double> currentSampleRate { 48000.0 };
    std::array<std::atomic<float>, 2> peaks {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeberixEqProcessor)
};
