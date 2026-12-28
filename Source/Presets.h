#pragma once
#include "Parameters.h"

namespace heberix::presets
{
int count();
juce::String name (int index);
EngineSettings settings (int index);

/** Escribe el preset en los parámetros notificando al host. Solo hilo de mensajes. */
void apply (juce::AudioProcessorValueTreeState&, int index);

/** ¿Coinciden los parámetros actuales con el preset? (ignora el bypass) */
bool matches (juce::AudioProcessorValueTreeState&, int index);
} // namespace heberix::presets
