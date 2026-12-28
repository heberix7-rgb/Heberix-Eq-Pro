#pragma once
#include "Theme.h"
#include <juce_data_structures/juce_data_structures.h>

namespace heberix::ui
{
enum class Action
{
    bypass = 0, analyzer, flat, phase, help,
    previousBand, nextBand, toggleBand,
    freqDown, freqUp, gainUp, gainDown, qDown, qUp, typeNext, modeNext,
    count
};

/** Teclas configurables, guardadas para el usuario (no en el proyecto). 1-8 son fijas. */
class Shortcuts
{
public:
    static constexpr int numActions = int (Action::count);

    explicit Shortcuts (const juce::File& settingsFile);

    static juce::String describe (Action);
    juce::KeyPress key (Action a) const { return keys[size_t (a)]; }
    juce::String keyText (Action) const;

    /** Devuelve la acción asignada, o Action::count si la tecla no es del plugin. */
    Action find (const juce::KeyPress&) const;

    /** Asigna la tecla; si ya estaba en uso, intercambia. */
    bool assign (Action, const juce::KeyPress&);
    void restoreDefaults();

    static juce::File defaultFile();

private:
    void save();
    juce::File file;
    std::array<juce::KeyPress, numActions> keys;
};
} // namespace heberix::ui
