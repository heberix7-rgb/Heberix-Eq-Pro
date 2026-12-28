#include "Shortcuts.h"

namespace heberix::ui
{
namespace
{
    juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

    std::array<juce::KeyPress, Shortcuts::numActions> defaults()
    {
        using K = juce::KeyPress;
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier);
        return { K ('B'), K ('A'), K ('R', shift, 0), K ('P'), K ('H'),
                 K (K::tabKey, shift, 0), K (K::tabKey), K ('E'),
                 K (K::leftKey), K (K::rightKey), K (K::upKey), K (K::downKey), K ('Z'), K ('X'), K ('T'), K ('M') };
    }

    /** Compara la tecla ignorando mayúsculas; Shift sí distingue. */
    bool same (const juce::KeyPress& a, const juce::KeyPress& b)
    {
        auto code = [] (const juce::KeyPress& k)
        {
            const int c = k.getKeyCode();
            return c < 256 ? int (juce::CharacterFunctions::toUpperCase (juce::juce_wchar (c))) : c;
        };
        return code (a) == code (b) && a.getModifiers().isShiftDown() == b.getModifiers().isShiftDown();
    }

    bool reserved (const juce::KeyPress& k)
    {
        const int c = k.getKeyCode();
        return c == juce::KeyPress::escapeKey || c == juce::KeyPress::spaceKey    // transporte del host
               || (c >= '0' && c <= '9')
               || k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown() || k.getModifiers().isAltDown();
    }
}

Shortcuts::Shortcuts (const juce::File& f) : file (f), keys (defaults())
{
    if (file.existsAsFile() && file.getSize() < 100'000)
        if (const auto xml = juce::parseXML (file))
            for (int i = 0; i < numActions; ++i)
            {
                const auto k = juce::KeyPress::createFromDescription (xml->getStringAttribute ("a" + juce::String (i)));
                if (k.isValid() && ! reserved (k)) keys[size_t (i)] = k;
            }
}

juce::File Shortcuts::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Heberix").getChildFile ("HEBERIX EQ shortcuts.xml");
}

juce::String Shortcuts::describe (Action a)
{
    static const char* names[] { "Bypass global", "Mostrar u ocultar analizador", "Restablecer EQ plano",
                                 "Fase Natural", "Ayuda de atajos", "Banda anterior", "Banda siguiente",
                                 "Encender o apagar banda", "Bajar frecuencia", "Subir frecuencia", "Subir ganancia",
                                 "Bajar ganancia", "Bajar Q (o Cut)", "Subir Q (o Cut)", "Cambiar tipo de filtro",
                                 "Cambiar canal (Est\xc3\xa9reo/M/S/I/D)" };
    return utf8 (names[int (a)]);
}

juce::String Shortcuts::keyText (Action a) const
{
    const auto k = key (a);
    const auto shift = juce::String (k.getModifiers().isShiftDown() ? "Shift + " : "");
    const int c = k.getKeyCode();

    if (c == juce::KeyPress::leftKey)  return shift + utf8 ("\xe2\x86\x90");
    if (c == juce::KeyPress::rightKey) return shift + utf8 ("\xe2\x86\x92");
    if (c == juce::KeyPress::upKey)    return shift + utf8 ("\xe2\x86\x91");
    if (c == juce::KeyPress::downKey)  return shift + utf8 ("\xe2\x86\x93");
    if (c == juce::KeyPress::tabKey)   return shift + "Tab";
    return k.getTextDescription().toUpperCase().replace ("SHIFT", "Shift");
}

Action Shortcuts::find (const juce::KeyPress& pressed) const
{
    if (pressed.getModifiers().isCommandDown() || pressed.getModifiers().isCtrlDown() || pressed.getModifiers().isAltDown())
        return Action::count;

    for (int i = 0; i < numActions; ++i)
        if (same (keys[size_t (i)], pressed))
            return Action (i);

    // Shift + flechas = paso fino.
    const int c = pressed.getKeyCode();
    for (int i = int (Action::freqDown); i <= int (Action::qUp); ++i)
        if (keys[size_t (i)].getKeyCode() == c)
            return Action (i);

    return Action::count;
}

bool Shortcuts::assign (Action a, const juce::KeyPress& k)
{
    if (! k.isValid() || reserved (k)) return false;

    for (auto& other : keys)
        if (same (other, k))
            other = keys[size_t (a)];

    keys[size_t (a)] = juce::KeyPress (k.getKeyCode(), k.getModifiers(), 0);
    save();
    return true;
}

void Shortcuts::restoreDefaults()
{
    keys = defaults();
    save();
}

void Shortcuts::save()
{
    juce::XmlElement xml ("SHORTCUTS");
    for (int i = 0; i < numActions; ++i)
        xml.setAttribute ("a" + juce::String (i), keys[size_t (i)].getTextDescription());

    file.getParentDirectory().createDirectory();
    xml.writeTo (file);
}
} // namespace heberix::ui
