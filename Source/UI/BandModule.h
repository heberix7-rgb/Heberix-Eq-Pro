#pragma once
#include "Theme.h"
#include "../Parameters.h"

namespace heberix::ui
{
void drawFilterShape (juce::Graphics&, juce::Rectangle<float>, FilterType);

class PowerButton : public juce::Button
{
public:
    PowerButton() : juce::Button ("On") { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

/** Selector de forma: muestra el icono y despliega un menú. */
class TypeSelector : public juce::Button
{
public:
    TypeSelector (juce::RangedAudioParameter& type, juce::RangedAudioParameter& frequency);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    using juce::Button::clicked;
    void clicked() override;
    FilterType getType() const { return type; }
    std::function<void()> onTypeChanged;
    /** Aplica un tipo como gesto completo (menú o teclado). */
    void choose (FilterType);

private:
    FilterType type = FilterType::Bell;
    juce::RangedAudioParameter& frequency;
    juce::ParameterAttachment attachment;
};

class BandModule : public juce::Component
{
public:
    BandModule (juce::AudioProcessorValueTreeState&, int band);

    void paint (juce::Graphics&) override;
    void resized() override;

    juce::Slider& frequencySlider() { return knobs[0]; }
    juce::Slider& gainSlider() { return knobs[1]; }
    TypeSelector& typeSelector() { return type; }
    void setSelected (bool shouldBeSelected) { selected = shouldBeSelected; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void()> onClick;

private:
    void updateEnablement();

    const int band;
    PowerButton power;
    TypeSelector type;
    std::array<juce::Slider, 4> knobs;      // freq, gain, q, cut (q y cut comparten sitio)
    std::array<juce::Label, 4> values;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 4> knobAttachments;
    juce::ComboBox mode;
    std::unique_ptr<juce::ComboBoxParameterAttachment> modeAttachment;
    bool selected = false;
    std::unique_ptr<juce::ButtonParameterAttachment> powerAttachment;
};
} // namespace heberix::ui
