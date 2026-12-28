#include "PluginEditor.h"
#include "Presets.h"

namespace heberix::ui
{
namespace
{
    constexpr float floorDb = -60.0f;
    constexpr int meterWidth = 176;
}

void OutputMeter::push (float left, float right)
{
    const float incoming[2] { juce::Decibels::gainToDecibels (left, -100.0f),
                              juce::Decibels::gainToDecibels (right, -100.0f) };

    for (int ch = 0; ch < 2; ++ch)
        level[ch] = juce::jmax (incoming[ch], level[ch] - 1.2f);   // caída ~36 dB/s a 30 Hz

    const float peak = juce::jmax (incoming[0], incoming[1]);
    clipped = clipped || peak > 0.0f;

    if (peak >= held || --holdFrames <= 0)
    {
        held = peak >= held ? peak : juce::jmax (level[0], level[1]);
        holdFrames = 30;
    }
    repaint();
}

void OutputMeter::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (0.0f, 0.0f, float (meterWidth), float (getHeight()), 6.0f);

    constexpr int segments = 27;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < segments; ++i)
        {
            const float threshold = floorDb + (0.0f - floorDb) * float (i) / float (segments);
            auto on = i >= segments - 2 ? colours::warning : colours::accent;
            g.setColour (level[ch] > threshold ? on : colours::raised);
            g.fillRect (6 + i * 6, 6 + ch * 13, 5, 11);
        }

    g.setFont (font (19.0f));
    g.setColour (clipped ? colours::warning : colours::text);
    g.drawText (held <= floorDb ? juce::String ("-inf dB") : juce::String (held, 1) + " dB",
                juce::Rectangle<int> (meterWidth + 8, 0, getWidth() - meterWidth - 8, getHeight()),
                juce::Justification::centredLeft);
}

void OutputMeter::mouseDown (const juce::MouseEvent&)
{
    clipped = false;   // clic para borrar el aviso de saturación
    held = -100.0f;
    repaint();
}

MainView::MainView (HeberixEqProcessor& p, const juce::File& shortcutFile)
    : graph (p), shortcuts (shortcutFile), processor (p), panel (shortcuts)
{
    auto& state = p.getState();
    setWantsKeyboardFocus (true);

    for (int i = 0; i < presets::count(); ++i)
        presetBox.addItem (presets::name (i), i + 1);

    presetBox.setTitle ("Preset");
    presetBox.setWantsKeyboardFocus (false);
    presetBox.onChange = [this]
    {
        if (const int id = presetBox.getSelectedId(); id > 0)
            processor.selectPreset (id - 1);
    };
    previous.onClick = [this] { stepPreset (-1); };
    next.onClick = [this] { stepPreset (1); };
    save.onClick = [this] { choosePresetFile (true); };
    load.onClick = [this] { choosePresetFile (false); };

    bypass.setClickingTogglesState (true);
    bypassAttachment = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (params::bypass), bypass);
    phase.setClickingTogglesState (true);
    phaseAttachment = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (params::phase), phase);

    analyzerOn.onClick = [this] { processor.analyzer.enabled = ! processor.analyzer.enabled; graph.repaint(); };
    analyzerOptions.onClick = [this] { showAnalyzerMenu(); };
    help.onClick = [this] { panel.open(); };
    gpu.onClick = [this] { processor.useGpu = ! processor.useGpu.load(); if (onGpuToggle) onGpuToggle(); };

    trim.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    trim.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    trim.setTitle ("Output trim");
    trim.setWantsKeyboardFocus (false);
    trim.setPopupDisplayEnabled (true, true, this);
    trimAttachment = std::make_unique<juce::SliderParameterAttachment> (*state.getParameter (params::output), trim);
    trim.setDoubleClickReturnValue (true, 0.0);

    addAndMakeVisible (graph);
    for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &previous, &next, &save, &load, &bypass, &trim, &meter,
                                                             &phase, &analyzerOn, &analyzerOptions, &help, &gpu })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }

    presetBox.setBounds (480, 16, 270, 46);
    previous.setBounds (758, 16, 42, 46);
    next.setBounds (806, 16, 42, 46);
    save.setBounds (860, 16, 92, 46);
    load.setBounds (958, 16, 82, 46);
    bypass.setBounds (1086, 16, 110, 46);
    trim.setBounds (1232, 12, 40, 40);
    meter.setBounds (1384, 22, 280, 36);
    graph.setBounds (4, 78, baseWidth - 8, 468);

    // Barra de herramientas sobre el gráfico.
    phase.setBounds (928, 90, 150, 34);
    analyzerOn.setBounds (1088, 90, 130, 34);
    analyzerOptions.setBounds (1224, 90, 110, 34);
    help.setBounds (1344, 90, 100, 34);
    gpu.setBounds (1454, 90, 196, 34);

    for (int i = 0; i < numBands; ++i)
    {
        auto& module = modules[size_t (i)];
        module = std::make_unique<BandModule> (state, i);
        module->setBounds (10 + i * 207, 562, 204, 366);
        module->onClick = [this, i] { graph.setSelected (i); grabKeyboardFocus(); };
        addAndMakeVisible (*module);
    }

    graph.onSelect = [this] (int band)
    {
        for (int i = 0; i < numBands; ++i)
            modules[size_t (i)]->setSelected (i == band);
    };
    graph.setSelected (0);

    addChildComponent (panel);
    panel.setBounds (0, 0, baseWidth, baseHeight);
    setSize (baseWidth, baseHeight);
    refresh();
}

void MainView::setRendererName (const juce::String& name) { gpu.setButtonText (name); }

void MainView::stepPreset (int delta)
{
    const int n = presets::count();
    processor.selectPreset ((processor.getPresetIndex() + delta + n) % n);
    refresh();
}

void MainView::nudge (const char* name, float step)
{
    auto& p = *processor.getState().getParameter (params::id (graph.getSelected(), name));
    p.beginChangeGesture();
    p.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p.getValue() + step));
    p.endChangeGesture();
}

void MainView::cycle (const char* name, int count)
{
    auto& p = *processor.getState().getParameter (params::id (graph.getSelected(), name));
    const int now = juce::roundToInt (p.convertFrom0to1 (p.getValue()));
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 (float ((now + 1) % count)));
    p.endChangeGesture();
}

void MainView::perform (Action action, bool fine)
{
    auto& state = processor.getState();
    const int band = graph.getSelected();
    auto toggle = [&] (const juce::String& id)
    {
        auto& p = *state.getParameter (id);
        p.beginChangeGesture();
        p.setValueNotifyingHost (p.getValue() > 0.5f ? 0.0f : 1.0f);
        p.endChangeGesture();
    };

    auto& selector = modules[size_t (band)]->typeSelector();
    const bool boostCut = selector.getType() == FilterType::BoostCut;
    const float step = fine ? 0.002f : 0.01f;
    const float gainStep = (fine ? 0.1f : 0.5f) / float (maxGainDb - minGainDb);
    const float shapeStep = boostCut ? 0.5f / float (maxCutDb) : (fine ? 0.005f : 0.025f);

    switch (action)
    {
        case Action::bypass:       toggle (params::bypass); break;
        case Action::phase:        toggle (params::phase); break;
        case Action::analyzer:     processor.analyzer.enabled = ! processor.analyzer.enabled; break;
        case Action::flat:         processor.resetToFlat(); break;
        case Action::help:         panel.open(); break;
        case Action::previousBand: graph.setSelected ((band + numBands - 1) % numBands); break;
        case Action::nextBand:     graph.setSelected ((band + 1) % numBands); break;
        case Action::toggleBand:   toggle (params::id (band, "on")); break;
        case Action::freqDown:     nudge ("freq", -step); break;
        case Action::freqUp:       nudge ("freq", step); break;
        case Action::gainUp:       nudge ("gain", gainStep); break;
        case Action::gainDown:     nudge ("gain", -gainStep); break;
        case Action::qDown:        nudge (boostCut ? "cut" : "q", -shapeStep); break;
        case Action::qUp:          nudge (boostCut ? "cut" : "q", shapeStep); break;
        case Action::typeNext:     selector.choose (FilterType ((int (selector.getType()) + 1) % numFilterTypes)); break;
        case Action::modeNext:     cycle ("mode", numChannelModes); break;
        case Action::count:        break;
    }
    graph.repaint();
}

bool MainView::keyPressed (const juce::KeyPress& key)
{
    // Los campos de texto reciben las teclas antes y las consumen; aquí solo llega el resto.
    if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;

    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();

    if (code >= '1' && code <= '8' && ! mods.isAnyModifierKeyDown())
    {
        graph.setSelected (code - '1');
        return true;
    }

    const auto action = shortcuts.find (key);
    if (action == Action::count) return false;       // el host recibe la tecla

    perform (action, mods.isShiftDown());
    return true;
}

void MainView::showAnalyzerMenu()
{
    auto& a = processor.analyzer;
    juce::PopupMenu menu, range, top, speed, smooth, tilt;
    menu.setLookAndFeel (&getLookAndFeel());
    juce::Component::SafePointer<MainView> safe (this);

    auto item = [safe] (juce::PopupMenu& m, const juce::String& text, bool ticked, std::function<void (AnalyzerSettings&)> change)
    {
        m.addItem (text, true, ticked, [safe, change]
        {
            if (safe != nullptr) { change (safe->processor.analyzer); safe->graph.repaint(); }
        });
    };

    item (menu, "Espectro de entrada (gris)", a.showInput, [] (auto& s) { s.showInput = ! s.showInput; });
    item (menu, "Espectro de salida (naranja)", a.showOutput, [] (auto& s) { s.showOutput = ! s.showOutput; });
    for (int v : { 60, 90, 120 })
        item (range, juce::String (v) + " dB", a.rangeDb == v, [v] (auto& s) { s.rangeDb = v; });
    for (int v : { 12, 0, -12, -24 })
        item (top, juce::String (v) + " dB", a.topDb == v, [v] (auto& s) { s.topDb = v; });
    const char* speeds[] { "R\xc3\xa1pida", "Media", "Lenta" };
    for (int v = 0; v < 3; ++v)
        item (speed, juce::String::fromUTF8 (speeds[v]), a.speed == v, [v] (auto& s) { s.speed = v; });
    for (int v : { 0, 24, 12, 6, 3 })
        item (smooth, v == 0 ? juce::String ("Sin suavizado") : "1/" + juce::String (v) + " de octava", a.smoothing == v,
              [v] (auto& s) { s.smoothing = v; });
    for (float v : { 0.0f, 3.0f, 4.5f })
        item (tilt, juce::String (v, 1) + " dB/oct", juce::approximatelyEqual (a.tilt, v), [v] (auto& s) { s.tilt = v; });

    menu.addSeparator();
    menu.addSubMenu ("Rango visible", range);
    menu.addSubMenu ("Nivel de referencia", top);
    menu.addSubMenu ("Respuesta", speed);
    menu.addSubMenu ("Suavizado", smooth);
    menu.addSubMenu (juce::String::fromUTF8 ("Inclinaci\xc3\xb3n"), tilt);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&analyzerOptions)
                                                  .withParentComponent (getTopLevelComponent()));
}

void MainView::choosePresetFile (bool saving)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("HEBERIX EQ Presets");
    folder.createDirectory();
    chooser = std::make_unique<juce::FileChooser> (saving ? "Guardar preset" : "Cargar preset", folder, "*.heberix");

    const int chooserFlags = juce::FileBrowserComponent::canSelectFiles
                      | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                                : juce::FileBrowserComponent::openMode);

    chooser->launchAsync (chooserFlags, [safe = juce::Component::SafePointer<MainView> (this), saving] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (safe == nullptr || file == juce::File()) return;

        const bool ok = saving ? safe->processor.savePresetFile (file.withFileExtension ("heberix"))
                               : safe->processor.loadPresetFile (file);
        if (! ok)
            juce::NativeMessageBox::showAsync (juce::MessageBoxOptions().withTitle ("HEBERIX EQ")
                                                   .withMessage (saving ? "No se pudo guardar el preset."
                                                                        : "El archivo no es un preset de HEBERIX EQ.")
                                                   .withButton ("OK"), nullptr);
    });
}

void MainView::refresh()
{
    graph.refresh (processor.getCurrentSampleRate());
    meter.push (processor.readPeak (0), processor.readPeak (1));
    analyzerOn.setToggleState (processor.analyzer.enabled, juce::dontSendNotification);

    // El selector refleja el estado real: "*" indica que el preset se ha modificado.
    if (! presetBox.isPopupActive())
    {
        const int index = processor.getPresetIndex();
        const auto wanted = presets::name (index)
                          + (presets::matches (processor.getState(), index) ? "" : " *");

        if (presetBox.getText() != wanted)
        {
            if (wanted.endsWithChar ('*')) presetBox.setText (wanted, juce::dontSendNotification);
            else                           presetBox.setSelectedId (index + 1, juce::dontSendNotification);
        }
    }
}

void MainView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    g.setColour (colours::accent);
    g.setFont (font (40.0f, true));
    g.drawText ("HEBERIX", juce::Rectangle<int> (40, 12, 178, 52), juce::Justification::centredLeft);
    g.setColour (colours::dimText);
    g.setFont (font (32.0f));
    g.drawText ("/  EQ", juce::Rectangle<int> (228, 14, 130, 50), juce::Justification::centredLeft);

    g.setColour (colours::outline);
    for (int x : { 382, 1063, 1214, 1290 })
        g.fillRect (x, 16, 2, 46);

    g.setColour (colours::dimText);
    g.setFont (font (18.0f));
    g.drawText ("PRESET", juce::Rectangle<int> (390, 27, 86, 24), juce::Justification::centred);
    g.drawText ("TRIM", juce::Rectangle<int> (1222, 53, 60, 18), juce::Justification::centred);
    g.drawText ("OUTPUT", juce::Rectangle<int> (1300, 27, 80, 24), juce::Justification::centred);
}
} // namespace heberix::ui

HeberixEqEditor::HeberixEqEditor (HeberixEqProcessor& p, const juce::File& shortcutFile)
    : AudioProcessorEditor (p), processor (p), view (p, shortcutFile)
{
    using namespace heberix::ui;
    setLookAndFeel (&theme);
    addAndMakeVisible (view);
    view.onGpuToggle = [this] { glFailed = false; setGpu (processor.useGpu.load()); };

    context.setRenderer (this);
    context.setContinuousRepainting (false);
    context.setComponentPaintingEnabled (true);

    const int width = processor.editorWidth.load();
    setResizable (true, true);
    setResizeLimits (836, 470, 2508, 1412);
    getConstrainer()->setFixedAspectRatio (double (baseWidth) / baseHeight);
    setSize (width, juce::roundToInt (width * double (baseHeight) / baseWidth));
    setGpu (processor.useGpu.load());
    startTimerHz (30);
}

HeberixEqEditor::~HeberixEqEditor()
{
    stopTimer();
    context.detach();
    processor.analyzerActive = false;
    setLookAndFeel (nullptr);
}

void HeberixEqEditor::setGpu (bool wanted)
{
    if (wanted && ! context.isAttached())
    {
        glWait = 0;
        context.attachTo (*this);
    }
    else if (! wanted && context.isAttached())
        context.detach();
}

void HeberixEqEditor::timerCallback()
{
    // Si el contexto OpenGL no llega a crearse en ~3 s, se vuelve al dibujo por CPU.
    if (context.isAttached() && ! glReady.load() && isShowing() && ++glWait > 90)
    {
        context.detach();
        glFailed = true;
    }

    view.setRendererName (isUsingGpu() ? "Render: GPU"
                                       : glFailed ? "Render: CPU (sin OpenGL)" : "Render: CPU");
    view.refresh();
}

void HeberixEqEditor::paint (juce::Graphics& g) { g.fillAll (heberix::ui::colours::background); }

void HeberixEqEditor::resized()
{
    using namespace heberix::ui;
    const float scale = juce::jmin (getWidth() / float (baseWidth), getHeight() / float (baseHeight));
    view.setTransform (juce::AffineTransform::scale (scale));
    processor.editorWidth = getWidth();
}
