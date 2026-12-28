// Pruebas del procesador y del editor. Necesitan un servidor gráfico (en Linux sin pantalla: xvfb-run).
// Uso: PluginTests [captura.png]
#include "PluginEditor.h"
#include "Presets.h"
#include <cstdio>

using namespace heberix;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK   " : "FALLO", what);
    if (! ok) ++failures;
}

static float real (HeberixEqProcessor& p, const juce::String& id)
{
    auto* param = p.getState().getParameter (id);
    return param->convertFrom0to1 (param->getValue());
}

static void set (HeberixEqProcessor& p, const juce::String& id, float value)
{
    auto* param = p.getState().getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}


static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::Point<float> down, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier,
             1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, 1, dragged };
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    HeberixEqProcessor proc;

    check (proc.getParameters().size() == 59, "59 parámetros expuestos");

    bool roundTrip = true, automatable = true;
    for (auto* base : proc.getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (base);
        automatable = automatable && p->isAutomatable();
        for (float n : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            const float v = p->convertFrom0to1 (n);
            roundTrip = roundTrip && std::isfinite (v)
                        && std::abs (p->convertFrom0to1 (p->convertTo0to1 (v)) - v) < 1.0e-3f * juce::jmax (1.0f, std::abs (v));
        }
    }
    check (automatable, "todos automatizables");
    check (roundTrip, "normalización ida y vuelta");

    auto* freq = proc.getState().getParameter ("b4_freq");
    check (std::abs (freq->convertFrom0to1 (0.5f) - 774.60f) < 1.0f, "frecuencia en escala logarítmica");
    check (std::abs (freq->convertFrom0to1 (freq->getValueForText ("2.5 kHz")) - 2500.0f) < 1.0f, "texto \"2.5 kHz\" interpretado");
    check (presets::matches (proc.getState(), 0), "los valores por defecto son el preset Plano");

    bool presetsOk = true;
    for (int i = 0; i < presets::count(); ++i)
    {
        proc.selectPreset (i);
        presetsOk = presetsOk && presets::matches (proc.getState(), i);
    }
    check (presetsOk, "todos los presets se aplican completos");

    // Guardar y restaurar.
    proc.selectPreset (1);
    set (proc, "b3_gain", 7.5f);
    set (proc, "b8_type", float (int (FilterType::LowPass)));
    set (proc, "b2_on", 0.0f);
    set (proc, "bypass", 1.0f);
    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    {
        HeberixEqProcessor other;
        other.setStateInformation (saved.getData(), int (saved.getSize()));
        bool same = other.getPresetIndex() == 1;
        for (int i = 0; i < proc.getParameters().size(); ++i)
            same = same && std::abs (proc.getParameters()[i]->getValue() - other.getParameters()[i]->getValue()) < 1.0e-4f;
        check (same, "estado guardado y restaurado");

        const char junk[] = "datos corruptos";
        other.setStateInformation (junk, int (sizeof (junk)));
        check (std::abs (real (other, "b3_gain") - 7.5f) < 0.01f, "un estado dañado se ignora");
    }

    // Procesamiento a través del AudioProcessor, mono y estéreo, con cambios de frecuencia de muestreo.
    set (proc, "bypass", 0.0f);
    bool processed = true;
    for (double fs : { 44100.0, 96000.0, 48000.0 })
    {
        proc.prepareToPlay (fs, 256);
        for (int samples : { 1, 17, 256, 4096, 0 })
        {
            juce::AudioBuffer<float> buffer (2, samples);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < samples; ++i) buffer.setSample (ch, i, 0.25f * std::sin (0.05f * float (i)));
            juce::MidiBuffer midi;
            proc.processBlock (buffer, midi);
            for (int i = 0; i < samples; ++i) processed = processed && std::isfinite (buffer.getSample (1, i));
        }
        proc.releaseResources();
    }
    check (processed, "processBlock estable a 44.1/96/48 kHz y bloques de 0 a 4096");

    // Sincronización interfaz <-> parámetros.
    proc.selectPreset (1);
    const auto keyFile = juce::File::createTempFile (".xml");
    proc.useGpu = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor (new HeberixEqEditor (proc, keyFile));
    auto& view = dynamic_cast<HeberixEqEditor&> (*editor).getView();
    view.refresh();

    set (proc, "b4_freq", 2500.0f);
    set (proc, "b4_gain", -6.0f);
    view.refresh();
    check (std::abs (view.modules[3]->frequencySlider().getValue() - 2500.0) < 1.0
           && std::abs (view.modules[3]->gainSlider().getValue() + 6.0) < 0.01, "automatización -> controles");

    const auto from = view.graph.nodePosition (3);
    const auto to = from + juce::Point<float> (150.0f, -60.0f);
    view.graph.mouseDown (mouse (view.graph, from, from, false));
    view.graph.mouseDrag (mouse (view.graph, to, from, true));
    view.graph.mouseUp (mouse (view.graph, to, from, true));
    view.refresh();
    check (real (proc, "b4_freq") > 2600.0f && real (proc, "b4_gain") > -5.0f, "arrastrar nodo -> parámetros");
    check (std::abs (view.modules[3]->frequencySlider().getValue() - real (proc, "b4_freq")) < 1.0
           && std::abs (view.modules[3]->gainSlider().getValue() - real (proc, "b4_gain")) < 0.01, "arrastrar nodo -> mandos");
    check (view.graph.nodePosition (3).getDistanceFrom (to) < 2.0f, "el nodo queda bajo el cursor");

    view.modules[3]->frequencySlider().setValue (800.0, juce::sendNotificationSync);
    check (std::abs (real (proc, "b4_freq") - 800.0f) < 1.0f
           && view.graph.nodePosition (3).x < from.x, "mando -> parámetro y nodo");

    // Latencia, 64 bits y ajustes del analizador.
    proc.prepareToPlay (48000.0, 512);
    set (proc, "natural_phase", 1.0f);
    proc.updateLatency();
    check (proc.getLatencySamples() == 64, "Fase Natural declara 64 muestras a 48 kHz");
    set (proc, "natural_phase", 0.0f);
    proc.updateLatency();
    check (proc.getLatencySamples() == 0, "sin Fase Natural no hay latencia");
    {
        check (proc.supportsDoublePrecisionProcessing(), "admite 64 bits");
        juce::AudioBuffer<double> b (2, 512);
        b.clear(); b.setSample (0, 0, 0.5);
        juce::MidiBuffer midi;
        proc.processBlock (b, midi);
        check (std::isfinite (b.getSample (0, 100)), "processBlock de 64 bits");

        proc.analyzer.rangeDb = 120; proc.analyzer.speed = 2; proc.analyzer.showInput = false;
        juce::MemoryBlock data;
        proc.getStateInformation (data);
        HeberixEqProcessor other;
        other.setStateInformation (data.getData(), int (data.getSize()));
        check (other.analyzer.rangeDb == 120 && other.analyzer.speed == 2 && ! other.analyzer.showInput,
               "ajustes del analizador guardados");
    }

    // Presets de usuario.
    {
        const auto file = juce::File::createTempFile (".heberix");
        set (proc, "b5_gain", 3.5f);
        set (proc, "b5_mode", float (int (ChannelMode::Side)));
        check (proc.savePresetFile (file), "guardar preset de usuario");
        proc.resetToFlat();
        check (proc.loadPresetFile (file) && std::abs (real (proc, "b5_gain") - 3.5f) < 0.01f
               && juce::roundToInt (real (proc, "b5_mode")) == int (ChannelMode::Side), "cargar preset de usuario");
        file.replaceWithText ("no es un preset");
        check (! proc.loadPresetFile (file), "archivo ajeno rechazado");
        file.deleteFile();
    }

    // Atajos.
    {
        using K = juce::KeyPress;
        proc.resetToFlat();
        check (view.keyPressed (K ('3')) && view.graph.getSelected() == 2, "1-8 selecciona banda");
        view.keyPressed (K (K::upKey));
        check (std::abs (real (proc, "b3_gain") - 0.5f) < 0.05f, "flecha arriba sube ganancia");
        view.keyPressed (K ('b'));
        check (real (proc, "bypass") > 0.5f, "B activa bypass");
        view.keyPressed (K ('R', juce::ModifierKeys::shiftModifier, 0));
        check (std::abs (real (proc, "b3_gain")) < 0.01f, "Shift+R restablece plano");
        const bool before = proc.analyzer.enabled;
        view.keyPressed (K ('a'));
        check (proc.analyzer.enabled != before, "A alterna el analizador");
        proc.analyzer.enabled = true;
        check (! view.keyPressed (K (K::spaceKey)) && ! view.keyPressed (K ('s', juce::ModifierKeys::commandModifier, 0)),
               "teclas del host no se capturan");
        view.shortcuts.assign (heberix::ui::Action::bypass, K ('K'));
        heberix::ui::Shortcuts reloaded (keyFile);
        check (reloaded.find (K ('k')) == heberix::ui::Action::bypass, "atajo reasignado y guardado");
        keyFile.deleteFile();
    }

    if (argc > 1 && juce::String (argv[1]) != "--gpu")
    {
        proc.selectPreset (1);
        set (proc, "b1_type", float (int (FilterType::BoostCut)));
        set (proc, "b1_freq", 60.0f);
        set (proc, "b1_gain", 6.0f);
        set (proc, "b1_cut", 6.0f);
        set (proc, "b6_mode", float (int (ChannelMode::Side)));
        set (proc, "natural_phase", 1.0f);
        proc.analyzer = {};
        set (proc, "bypass", 0.0f);
        view.setRendererName ("Render: CPU");
        view.graph.setSelected (5);
        proc.prepareToPlay (48000.0, 2048);
        juce::AudioBuffer<float> buffer (2, 2048);
        for (int i = 0; i < 2048; ++i)
        {
            buffer.setSample (0, i, 0.5f * std::sin (0.13f * float (i)));
            buffer.setSample (1, i, 0.35f * std::sin (0.13f * float (i)));
        }
        juce::MidiBuffer midi;
        proc.analyzerActive = true;
        juce::Random random (7);
        for (int block = 0; block < 8; ++block)
        {
            float low = 0.0f;
            for (int i = 0; i < 2048; ++i)
            {
                low = 0.95f * low + 0.05f * (random.nextFloat() - 0.5f);
                const float v = 1.2f * low + 0.03f * (random.nextFloat() - 0.5f);
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, 0.8f * v);
            }
            proc.processBlock (buffer, midi);
            view.refresh();
        }

        // Sin señal nueva el medidor cae solo una fracción: captura inmediata.
        editor->setSize (1672, 941);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }

    editor.reset();

    // Comprobación manual de la ruta gráfica: PluginTests --gpu (abre una ventana real 4 s).
    if (argc > 1 && juce::String (argv[1]) == "--gpu")
    {
        proc.useGpu = true;
        std::unique_ptr<HeberixEqEditor> shown (new HeberixEqEditor (proc, juce::File::createTempFile (".xml")));
        shown->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
        shown->setVisible (true);
        juce::Timer::callAfterDelay (4000, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
        std::printf ("INFO  contexto OpenGL activo: %s\n", shown->isUsingGpu() ? "si" : "no (dibujo por CPU)");
    }

    std::printf ("\n%d fallo(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
