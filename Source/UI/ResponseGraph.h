#pragma once
#include "Theme.h"
#include "Analyzer.h"

namespace heberix::ui
{
/** Curva combinada y ocho nodos. Lee y escribe solo a través de los parámetros. */
class ResponseGraph : public juce::Component
{
public:
    explicit ResponseGraph (HeberixEqProcessor&);

    int getSelected() const { return selected; }
    void setSelected (int band);
    std::function<void (int)> onSelect;

    /** Repinta si cambió algún parámetro o la frecuencia de muestreo. */
    void refresh (double sampleRate);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Point<float> nodePosition (int band) const;

private:
    juce::Rectangle<float> plot() const { return { 93.0f, 62.0f, float (getWidth()) - 160.0f, float (getHeight()) - 120.0f }; }
    float freqToX (double f) const;
    double xToFreq (float x) const;
    float dbToY (double db) const;
    double yToDb (float y) const;
    int nodeAt (juce::Point<float>) const;
    juce::RangedAudioParameter& param (int band, const char* name) const;
    float realValue (int band, const char* name) const;
    void setReal (int band, const char* name, float value);

    juce::AudioProcessorValueTreeState& state;
    params::Reader reader;
    HeberixEqProcessor& processor;
    Analyzer spectrum;
    int selected = 0;
    double sampleRate = 48000.0;
    std::vector<float> lastValues;
    int dragged = -1, hovered = -1;
    juce::Point<float> grabOffset;
};
} // namespace heberix::ui
