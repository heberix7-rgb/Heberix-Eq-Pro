#pragma once
#include "PluginProcessor.h"
#include "UI/BandModule.h"
#include "UI/ResponseGraph.h"
#include "UI/ShortcutPanel.h"
#include <juce_opengl/juce_opengl.h>

namespace heberix::ui
{
/** Medidor de picos estéreo con retención y aviso por encima de 0 dBFS. */
class OutputMeter : public juce::Component
{
public:
    void push (float peakLeft, float peakRight);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    float level[2] { -100.0f, -100.0f };
    float held = -100.0f;
    int holdFrames = 0;
    bool clipped = false;
};

/** Lienzo de tamaño fijo con toda la interfaz; el editor lo escala. */
class MainView : public juce::Component
{
public:
    MainView (HeberixEqProcessor&, const juce::File& shortcutFile);
    void paint (juce::Graphics&) override;
    void refresh();
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override { grabKeyboardFocus(); }

    void setRendererName (const juce::String&);
    std::function<void()> onGpuToggle;

    ResponseGraph graph;
    std::array<std::unique_ptr<BandModule>, numBands> modules;
    Shortcuts shortcuts;

private:
    void stepPreset (int delta);
    void perform (Action, bool fine);
    void nudge (const char* name, float normalisedStep);
    void cycle (const char* name, int count);
    void showAnalyzerMenu();
    void choosePresetFile (bool saving);

    HeberixEqProcessor& processor;
    juce::ComboBox presetBox;
    juce::TextButton previous { "<" }, next { ">" }, save { "Guardar" }, load { "Cargar" }, bypass { "BYPASS" };
    juce::TextButton phase { "Fase Natural" }, analyzerOn { "Analizador" }, analyzerOptions { "Opciones" },
                     help { "Atajos" }, gpu { "GPU" };
    juce::Slider trim;
    OutputMeter meter;
    ShortcutPanel panel;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttachment, phaseAttachment;
    std::unique_ptr<juce::SliderParameterAttachment> trimAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace heberix::ui

class HeberixEqEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::OpenGLRenderer
{
public:
    explicit HeberixEqEditor (HeberixEqProcessor&,
                              const juce::File& shortcutFile = heberix::ui::Shortcuts::defaultFile());
    ~HeberixEqEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    heberix::ui::MainView& getView() { return view; }
    bool isUsingGpu() const { return glReady.load() && context.isAttached(); }

private:
    void timerCallback() override;
    void setGpu (bool);
    void newOpenGLContextCreated() override { glReady = true; }
    void renderOpenGL() override {}
    void openGLContextClosing() override { glReady = false; }

    HeberixEqProcessor& processor;
    heberix::ui::Theme theme;
    heberix::ui::MainView view;
    juce::OpenGLContext context;
    std::atomic<bool> glReady { false };
    int glWait = 0;
    bool glFailed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeberixEqEditor)
};
