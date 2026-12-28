#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

namespace
{
    const juce::Identifier presetProperty { "preset" }, widthProperty { "editorWidth" };
}

HeberixEqProcessor::HeberixEqProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "HEBERIX_EQ", heberix::params::createLayout()),
      reader (state)
{
    startTimerHz (10);
}

void HeberixEqProcessor::prepareToPlay (double sampleRate, int)
{
    // El motor procesa en tramos fijos, así que no depende del tamaño de bloque.
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    engine.prepare (sampleRate, reader.read());
    updateLatency();

    for (auto& p : peaks) p = 0.0f;
}

void HeberixEqProcessor::updateLatency()
{
    const int wanted = reader.read().naturalPhase ? heberix::naturalLatency (currentSampleRate.load()) : 0;
    if (wanted != getLatencySamples())
        setLatencySamples (wanted);
}

void HeberixEqProcessor::releaseResources() { engine.reset(); }
void HeberixEqProcessor::reset() { engine.reset(); }

bool HeberixEqProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == layouts.getMainInputChannelSet();
}

template <typename Sample>
void HeberixEqProcessor::processInternal (juce::AudioBuffer<Sample>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int channels = juce::jmin (buffer.getNumChannels(), 2);
    const int samples = buffer.getNumSamples();
    if (channels == 0 || samples == 0) return;

    const bool analyse = analyzerActive.load (std::memory_order_relaxed);
    if (analyse) inputFifo.push (buffer.getArrayOfReadPointers(), channels, samples);

    auto settings = reader.read();
    settings.bypass = settings.bypass || forceBypass;
    engine.process (buffer.getArrayOfWritePointers(), channels, samples, settings);

    if (analyse) outputFifo.push (buffer.getArrayOfReadPointers(), channels, samples);

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto peak = float (buffer.getMagnitude (juce::jmin (ch, channels - 1), 0, samples));
        auto& slot = peaks[size_t (ch)];
        float previous = slot.load();

        while (peak > previous && ! slot.compare_exchange_weak (previous, peak)) {}
    }
}

void HeberixEqProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processInternal (b, false); }
void HeberixEqProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processInternal (b, false); }
void HeberixEqProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processInternal (b, true); }
void HeberixEqProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processInternal (b, true); }

juce::AudioProcessorParameter* HeberixEqProcessor::getBypassParameter() const
{
    return state.getParameter (heberix::params::bypass);
}

void HeberixEqProcessor::selectPreset (int index)
{
    index = juce::jlimit (0, heberix::presets::count() - 1, index);
    presetIndex = index;
    heberix::presets::apply (state, index);
}

void HeberixEqProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto tree = state.copyState();
    tree.setProperty (presetProperty, presetIndex.load(), nullptr);
    tree.setProperty (widthProperty, editorWidth.load(), nullptr);

    tree.setProperty ("useGpu", useGpu.load(), nullptr);
    tree.setProperty ("anOn", analyzer.enabled, nullptr);
    tree.setProperty ("anIn", analyzer.showInput, nullptr);
    tree.setProperty ("anOut", analyzer.showOutput, nullptr);
    tree.setProperty ("anRange", analyzer.rangeDb, nullptr);
    tree.setProperty ("anTop", analyzer.topDb, nullptr);
    tree.setProperty ("anSpeed", analyzer.speed, nullptr);
    tree.setProperty ("anSmooth", analyzer.smoothing, nullptr);
    tree.setProperty ("anTilt", analyzer.tilt, nullptr);

    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destination);
}

void HeberixEqProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType().toString()))
        return;   // estado ajeno o dañado: se conserva el actual

    presetIndex = juce::jlimit (0, heberix::presets::count() - 1, xml->getIntAttribute (presetProperty.toString(), 0));
    editorWidth = juce::jlimit (836, 2508, xml->getIntAttribute (widthProperty.toString(), 1254));

    useGpu = xml->getBoolAttribute ("useGpu", true);
    analyzer.enabled    = xml->getBoolAttribute ("anOn", true);
    analyzer.showInput  = xml->getBoolAttribute ("anIn", true);
    analyzer.showOutput = xml->getBoolAttribute ("anOut", true);
    analyzer.rangeDb    = juce::jlimit (60, 120, xml->getIntAttribute ("anRange", 90));
    analyzer.topDb      = juce::jlimit (-24, 12, xml->getIntAttribute ("anTop", 0));
    analyzer.speed      = juce::jlimit (0, 2, xml->getIntAttribute ("anSpeed", 1));
    analyzer.smoothing  = juce::jlimit (0, 24, xml->getIntAttribute ("anSmooth", 12));
    analyzer.tilt       = float (juce::jlimit (0.0, 6.0, xml->getDoubleAttribute ("anTilt", 4.5)));

    // Cada parámetro se aplica por separado: lo ausente o no numérico vuelve a su valor por defecto.
    for (auto* base : getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (base);
        if (p == nullptr) continue;

        float normalised = p->getDefaultValue();

        if (auto* child = xml->getChildByAttribute ("id", p->getParameterID()))
        {
            const double value = child->getDoubleAttribute ("value", std::numeric_limits<double>::quiet_NaN());
            if (std::isfinite (value))
                normalised = p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (float (value)));
        }

        p->setValueNotifyingHost (normalised);
    }

    updateLatency();
}

bool HeberixEqProcessor::savePresetFile (const juce::File& file)
{
    auto xml = state.copyState().createXml();
    return xml != nullptr && xml->writeTo (file);
}

bool HeberixEqProcessor::loadPresetFile (const juce::File& file)
{
    if (file.getSize() > 1'000'000) return false;
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType().toString())) return false;

    // Un preset solo cambia parámetros: la ventana y el analizador se conservan.
    for (auto* base : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
        {
            float normalised = p->getDefaultValue();
            if (auto* child = xml->getChildByAttribute ("id", p->getParameterID()))
            {
                const double value = child->getDoubleAttribute ("value", std::numeric_limits<double>::quiet_NaN());
                if (std::isfinite (value))
                    normalised = p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (float (value)));
            }
            p->beginChangeGesture();
            p->setValueNotifyingHost (normalised);
            p->endChangeGesture();
        }
    return true;
}

juce::AudioProcessorEditor* HeberixEqProcessor::createEditor() { return new HeberixEqEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HeberixEqProcessor(); }
