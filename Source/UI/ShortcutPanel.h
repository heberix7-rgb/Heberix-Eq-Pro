#pragma once
#include "Shortcuts.h"

namespace heberix::ui
{
/** Lista visible de atajos; clic en una fila y pulsar la tecla nueva. */
class ShortcutPanel : public juce::Component
{
public:
    explicit ShortcutPanel (Shortcuts& s) : shortcuts (s)
    {
        setWantsKeyboardFocus (true);
        setVisible (false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        const auto box = panel();
        g.setColour (colours::raised);
        g.fillRoundedRectangle (box.toFloat(), 12.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (box.toFloat(), 12.0f, 1.5f);

        g.setColour (colours::accent);
        g.setFont (font (24.0f, true));
        g.drawText (juce::String ("Atajos de teclado"), box.withHeight (50).reduced (24, 0), juce::Justification::centredLeft);
        g.setFont (font (15.0f));
        g.setColour (colours::dimText);
        g.drawText (juce::String::fromUTF8 ("Clic en una fila para cambiarla. 1-8 seleccionan banda. Shift + flechas: paso fino. Esc cierra."),
                    box.withTrimmedTop (44).withHeight (22).reduced (24, 0), juce::Justification::centredLeft);

        g.setFont (font (18.0f));
        for (int i = 0; i < Shortcuts::numActions; ++i)
        {
            const auto row = rowBounds (i);
            if (i == waiting)
            {
                g.setColour (colours::outline);
                g.fillRoundedRectangle (row.toFloat(), 5.0f);
            }
            g.setColour (colours::text);
            g.drawText (Shortcuts::describe (Action (i)), row.reduced (10, 0), juce::Justification::centredLeft);
            g.setColour (colours::accent);
            g.drawText (i == waiting ? juce::String::fromUTF8 ("Pulsa una tecla\xe2\x80\xa6") : shortcuts.keyText (Action (i)),
                        row.reduced (10, 0), juce::Justification::centredRight);
        }

        g.setColour (colours::dimText);
        g.setFont (font (16.0f));
        g.drawText ("Restaurar atajos originales", resetBounds(), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! panel().contains (e.getPosition())) { close(); return; }
        waiting = -1;

        for (int i = 0; i < Shortcuts::numActions; ++i)
            if (rowBounds (i).contains (e.getPosition()))
                waiting = i;

        if (resetBounds().contains (e.getPosition()))
            shortcuts.restoreDefaults();

        grabKeyboardFocus();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey) { close(); return true; }
        if (waiting >= 0)
        {
            if (shortcuts.assign (Action (waiting), k)) waiting = -1;
            repaint();
            return true;
        }
        if (shortcuts.find (k) == Action::help) { close(); return true; }
        return false;
    }

    void open()  { waiting = -1; setVisible (true); toFront (true); }
    void close() { setVisible (false); if (auto* p = getParentComponent()) p->grabKeyboardFocus(); }

private:
    juce::Rectangle<int> panel() const { return getLocalBounds().withSizeKeepingCentre (640, 640); }
    juce::Rectangle<int> rowBounds (int i) const { return { panel().getX() + 16, panel().getY() + 76 + i * 32, panel().getWidth() - 32, 30 }; }
    juce::Rectangle<int> resetBounds() const { return { panel().getX() + 180, panel().getBottom() - 40, 280, 30 }; }

    Shortcuts& shortcuts;
    int waiting = -1;
};
} // namespace heberix::ui
