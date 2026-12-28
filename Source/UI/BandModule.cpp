#include "BandModule.h"

namespace heberix::ui
{
void drawFilterShape (juce::Graphics& g, juce::Rectangle<float> r, FilterType type)
{
    const float x = r.getX(), w = r.getWidth(), top = r.getY(), bottom = r.getBottom(), mid = r.getCentreY();
    juce::Path p;

    switch (type)
    {
        case FilterType::LowShelf:
            p.startNewSubPath (x, bottom);
            p.lineTo (x + w * 0.3f, bottom);
            p.cubicTo (x + w * 0.55f, bottom, x + w * 0.45f, top, x + w * 0.7f, top);
            p.lineTo (x + w, top);
            break;
        case FilterType::HighShelf:
            p.startNewSubPath (x, top);
            p.lineTo (x + w * 0.3f, top);
            p.cubicTo (x + w * 0.55f, top, x + w * 0.45f, bottom, x + w * 0.7f, bottom);
            p.lineTo (x + w, bottom);
            break;
        case FilterType::Bell:
            p.startNewSubPath (x, bottom);
            p.cubicTo (x + w * 0.35f, bottom, x + w * 0.3f, top, x + w * 0.5f, top);
            p.cubicTo (x + w * 0.7f, top, x + w * 0.65f, bottom, x + w, bottom);
            break;
        case FilterType::HighPass:
            p.startNewSubPath (x, bottom);
            p.quadraticTo (x + w * 0.25f, top, x + w * 0.6f, mid - r.getHeight() * 0.3f);
            p.lineTo (x + w, mid - r.getHeight() * 0.3f);
            break;
        case FilterType::BoostCut:
            p.startNewSubPath (x, top);
            p.cubicTo (x + w * 0.3f, top, x + w * 0.35f, bottom, x + w * 0.6f, bottom);
            p.cubicTo (x + w * 0.8f, bottom, x + w * 0.8f, mid, x + w, mid);
            break;
        case FilterType::LowPass:
            p.startNewSubPath (x, mid - r.getHeight() * 0.3f);
            p.lineTo (x + w * 0.4f, mid - r.getHeight() * 0.3f);
            p.quadraticTo (x + w * 0.75f, top, x + w, bottom);
            break;
    }

    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PowerButton::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    g.setColour ((getToggleState() ? colours::accent : colours::outline).brighter (over ? 0.3f : 0.0f));
    juce::Path ring;
    ring.addCentredArc (c.x, c.y + 1.0f, 9.0f, 9.0f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.6f, true);
    g.strokePath (ring, juce::PathStrokeType (2.4f));
    g.fillRoundedRectangle (c.x - 1.2f, c.y - 11.0f, 2.4f, 11.0f, 1.2f);
}

TypeSelector::TypeSelector (juce::RangedAudioParameter& p, juce::RangedAudioParameter& f)
    : juce::Button ("Filter type"),
      frequency (f),
      attachment (p, [this] (float v)
      {
          type = FilterType (juce::jlimit (0, numFilterTypes - 1, juce::roundToInt (v)));
          repaint();
          if (onTypeChanged) onTypeChanged();
      })
{
    attachment.sendInitialUpdate();
}

void TypeSelector::paintButton (juce::Graphics& g, bool over, bool)
{
    g.setColour (over ? colours::accent : colours::text);
    drawFilterShape (g, { 4.0f, getHeight() * 0.5f - 8.0f, 26.0f, 16.0f }, type);
    juce::Path arrow;
    const float x = float (getWidth()) - 15.0f, y = getHeight() * 0.5f - 2.0f;
    arrow.addTriangle (x, y, x + 11.0f, y, x + 5.5f, y + 6.0f);
    g.fillPath (arrow);
}

void TypeSelector::choose (FilterType chosen)
{
    // El shelf Boost/Cut solo trabaja en graves: si la banda está más arriba, va a 60 Hz.
    if (chosen == FilterType::BoostCut && frequency.convertFrom0to1 (frequency.getValue()) > float (boostCutMaxFreq))
    {
        frequency.beginChangeGesture();
        frequency.setValueNotifyingHost (frequency.convertTo0to1 (60.0f));
        frequency.endChangeGesture();
    }
    attachment.setValueAsCompleteGesture (float (int (chosen)));
}

void TypeSelector::clicked()
{
    static const char* names[] { "Low shelf", "Peak / bell", "High shelf", "High pass (12 dB/oct)", "Low pass (12 dB/oct)",
                                 "Boost/Cut (graves, estilo pasivo)" };
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());

    for (int i = 0; i < numFilterTypes; ++i)
        menu.addItem (i + 1, names[i], true, i == int (type));

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                  .withParentComponent (getTopLevelComponent()),
                        [safe = juce::Component::SafePointer<TypeSelector> (this)] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->choose (FilterType (result - 1));
                        });
}

BandModule::BandModule (juce::AudioProcessorValueTreeState& state, int index)
    : band (index), type (*state.getParameter (params::id (index, "type")), *state.getParameter (params::id (index, "freq")))
{
    const char* names[] { "freq", "gain", "q", "cut" };

    for (size_t i = 0; i < 4; ++i)
    {
        auto& knob = knobs[i];
        auto& label = values[i];
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        knob.setTitle ("Band " + juce::String (band + 1) + " " + names[i]);
        addAndMakeVisible (knob);

        label.setFont (font (18.0f));
        label.setJustificationType (juce::Justification::centredLeft);
        label.setEditable (false, true);        // doble clic para escribir un valor
        label.setMinimumHorizontalScale (0.8f);
        label.setBorderSize ({ 0, 0, 0, 0 });
        addAndMakeVisible (label);

        auto& parameter = *state.getParameter (params::id (band, names[i]));
        knob.onValueChange = [&knob, &label]
        {
            label.setText (knob.getTextFromValue (knob.getValue()), juce::dontSendNotification);
        };
        label.onTextChange = [&knob, &label]
        {
            knob.setValue (knob.getValueFromText (label.getText()), juce::sendNotificationSync);
            label.setText (knob.getTextFromValue (knob.getValue()), juce::dontSendNotification);
        };

        knobAttachments[i] = std::make_unique<juce::SliderParameterAttachment> (parameter, knob);
        knob.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
        knob.onValueChange();
    }

    mode.addItemList (params::modeNames(), 1);
    mode.setTitle ("Band " + juce::String (band + 1) + " channel");
    mode.setWantsKeyboardFocus (false);
    addAndMakeVisible (mode);
    modeAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (*state.getParameter (params::id (band, "mode")), mode);

    for (auto& k : knobs) { k.setWantsKeyboardFocus (false); k.addMouseListener (this, false); }
    power.setWantsKeyboardFocus (false);
    type.setWantsKeyboardFocus (false);

    addAndMakeVisible (power);
    addAndMakeVisible (type);
    powerAttachment = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (params::id (band, "on")), power);
    power.onStateChange = [this] { updateEnablement(); };
    type.onTypeChanged = [this] { updateEnablement(); };
    updateEnablement();
}

void BandModule::mouseDown (const juce::MouseEvent&)
{
    if (onClick) onClick();
}

void BandModule::updateEnablement()
{
    const bool on = power.getToggleState();
    const bool boostCut = type.getType() == FilterType::BoostCut;

    // Los mandos siguen editables con la banda apagada; solo se atenúan.
    for (auto& k : knobs)  k.setAlpha (on ? 1.0f : 0.45f);
    for (auto& v : values) v.setAlpha (on ? 1.0f : 0.45f);

    const bool gainUsed = hasGain (type.getType());
    knobs[1].setEnabled (gainUsed);
    values[1].setEnabled (gainUsed);
    if (! gainUsed) values[1].setAlpha (0.3f);

    knobs[2].setVisible (! boostCut);
    values[2].setVisible (! boostCut);
    knobs[3].setVisible (boostCut);
    values[3].setVisible (boostCut);
    repaint();
}

void BandModule::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (colours::band (band));
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (selected ? colours::raised : colours::module);
    g.fillRoundedRectangle (r.withTrimmedTop (6.0f), 8.0f);
    g.setColour (selected ? colours::band (band) : colours::outline);
    g.drawRoundedRectangle (r.withTrimmedTop (5.0f), 8.0f, selected ? 2.0f : 1.0f);
    g.setColour (colours::panel.withAlpha (0.55f));
    g.fillRoundedRectangle (6.0f, 12.0f, float (getWidth()) - 12.0f, 46.0f, 8.0f);

    g.setColour (colours::text);
    g.setFont (font (18.0f, true));
    g.drawText ("BAND " + juce::String (band + 1), juce::Rectangle<int> (60, 23, 80, 24), juce::Justification::centredLeft);

    const bool boostCut = type.getType() == FilterType::BoostCut;
    g.setFont (font (16.0f));
    const char* captions[] { "FREQ", boostCut ? "BOOST" : "GAIN", boostCut ? "CUT" : "Q" };
    for (int i = 0; i < 3; ++i)
        g.drawText (captions[i], juce::Rectangle<int> (8, 94 + i * 77, 58, 22), juce::Justification::centred);
}

void BandModule::resized()
{
    power.setBounds (16, 20, 30, 30);
    type.setBounds (getWidth() - 62, 19, 52, 32);

    for (int i = 0; i < 4; ++i)
    {
        const int row = juce::jmin (i, 2);
        knobs[size_t (i)].setBounds (68, 75 + row * 77, 60, 60);
        values[size_t (i)].setBounds (133, 93 + row * 77, getWidth() - 137, 24);
    }

    mode.setBounds (14, getHeight() - 46, getWidth() - 28, 34);
}
} // namespace heberix::ui
