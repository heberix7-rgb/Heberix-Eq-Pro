#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace heberix::ui
{
// Toda la interfaz se dibuja en este lienzo lógico y se escala entera.
constexpr int baseWidth = 1672, baseHeight = 941;
constexpr double graphMaxFreq = 30000.0;

namespace colours
{
    const juce::Colour background { 0xff1a1e20 }, panel { 0xff101416 }, module { 0xff23282a },
                       raised { 0xff2a3033 }, outline { 0xff434a4e }, grid { 0xff2b3235 },
                       gridStrong { 0xff4a5357 }, text { 0xffe8ecee }, dimText { 0xffa9b0b3 },
                       accent { 0xff7ff0b4 }, curve { 0xffa6ffd2 }, warning { 0xffff6b6b };

    inline juce::Colour band (int i)
    {
        static const juce::uint32 c[] { 0xff62f0bd, 0xffffb454, 0xfffff176, 0xffa8f56a,
                                        0xff6af4f0, 0xff8fb4ff, 0xffdc9bff, 0xffff8fcf };
        return juce::Colour (c[i & 7]);
    }
}

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

class Theme : public juce::LookAndFeel_V4
{
public:
    Theme()
    {
        setColour (juce::ComboBox::textColourId, colours::text);
        setColour (juce::PopupMenu::backgroundColourId, colours::raised);
        setColour (juce::PopupMenu::textColourId, colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::outline);
        setColour (juce::PopupMenu::highlightedTextColourId, colours::accent);
        setColour (juce::TextButton::textColourOffId, colours::text);
        setColour (juce::TextButton::textColourOnId, colours::panel);
        setColour (juce::Label::textColourId, colours::text);
        setColour (juce::Label::textWhenEditingColourId, colours::text);
        setColour (juce::TextEditor::backgroundColourId, colours::panel);
        setColour (juce::TextEditor::textColourId, colours::text);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<float> (float (x), float (y), float (w), float (h)).reduced (2.0f);
        const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
        const auto c = area.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float alpha = slider.isEnabled() ? 1.0f : 0.3f;

        juce::Path track, value;
        track.addCentredArc (c.x, c.y, radius - 1.5f, radius - 1.5f, 0.0f, startAngle, endAngle, true);
        value.addCentredArc (c.x, c.y, radius - 1.5f, radius - 1.5f, 0.0f, startAngle, angle, true);
        g.setColour (colours::panel);
        g.strokePath (track, juce::PathStrokeType (3.0f));
        g.setColour (colours::accent.withAlpha (alpha));
        g.strokePath (value, juce::PathStrokeType (2.6f));

        const float inner = radius - 6.0f;
        g.setGradientFill ({ juce::Colour (0xff343b3e), c.x, c.y - inner, juce::Colour (0xff15191b), c.x, c.y + inner, false });
        g.fillEllipse (c.x - inner, c.y - inner, inner * 2.0f, inner * 2.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.4f, -inner + 2.0f, 2.8f, inner * 0.52f, 1.4f);
        g.setColour (colours::text.withAlpha (alpha));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        auto fill = b.getToggleState() ? colours::accent : colours::raised;
        if (over) fill = fill.brighter (0.1f);
        if (down) fill = fill.darker (0.2f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r, 6.0f, 1.2f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        const auto text = b.getButtonText();
        if (text != "<" && text != ">")
            return LookAndFeel_V4::drawButtonText (g, b, over, down);

        const auto c = b.getLocalBounds().toFloat().getCentre();
        const float d = text == "<" ? -1.0f : 1.0f;
        juce::Path arrow;
        arrow.addTriangle (c.x + 7.0f * d, c.y, c.x - 6.0f * d, c.y - 8.0f, c.x - 6.0f * d, c.y + 8.0f);
        g.setColour (colours::text);
        g.fillPath (arrow);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (19.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (21.0f); }
    juce::Font getPopupMenuFont() override { return font (17.0f); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        const auto r = juce::Rectangle<float> (0, 0, float (w), float (h)).reduced (1.0f);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r, 7.0f, 1.2f);
        juce::Path arrow;
        arrow.addTriangle (float (w - 32), h * 0.42f, float (w - 16), h * 0.42f, float (w - 24), h * 0.64f);
        g.setColour (colours::text);
        g.fillPath (arrow);
    }
};
} // namespace heberix::ui
