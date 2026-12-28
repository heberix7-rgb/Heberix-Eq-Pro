#include "ResponseGraph.h"

namespace heberix::ui
{
namespace
{
    constexpr float nodeRadius = 14.0f;
}

ResponseGraph::ResponseGraph (HeberixEqProcessor& p) : state (p.getState()), reader (p.getState()), processor (p), spectrum (p)
{
    setOpaque (false);
}

void ResponseGraph::setSelected (int band)
{
    selected = juce::jlimit (0, numBands - 1, band);
    if (onSelect) onSelect (selected);
    repaint();
}

void ResponseGraph::refresh (double newSampleRate)
{
    std::vector<float> values;
    for (auto* p : state.processor.getParameters())
        values.push_back (p->getValue());

    const bool moved = spectrum.update();

    if (moved || values != lastValues || std::abs (newSampleRate - sampleRate) > 0.5)
    {
        lastValues = std::move (values);
        sampleRate = newSampleRate;
        repaint();
    }
}

float ResponseGraph::freqToX (double f) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * float (std::log (f / minFreq) / std::log (graphMaxFreq / minFreq));
}

double ResponseGraph::xToFreq (float x) const
{
    const auto r = plot();
    const double n = juce::jlimit (0.0, 1.0, double ((x - r.getX()) / r.getWidth()));
    return minFreq * std::pow (graphMaxFreq / minFreq, n);
}

float ResponseGraph::dbToY (double db) const
{
    const auto r = plot();
    return r.getCentreY() - float (db / maxGainDb) * r.getHeight() * 0.5f;
}

double ResponseGraph::yToDb (float y) const
{
    const auto r = plot();
    return juce::jlimit (minGainDb, maxGainDb, double ((r.getCentreY() - y) / (r.getHeight() * 0.5f)) * maxGainDb);
}

juce::RangedAudioParameter& ResponseGraph::param (int band, const char* name) const
{
    return *state.getParameter (params::id (band, name));
}

float ResponseGraph::realValue (int band, const char* name) const
{
    auto& p = param (band, name);
    return p.convertFrom0to1 (p.getValue());
}

void ResponseGraph::setReal (int band, const char* name, float value)
{
    auto& p = param (band, name);
    p.setValueNotifyingHost (p.convertTo0to1 (value));
}

juce::Point<float> ResponseGraph::nodePosition (int band) const
{
    const auto type = FilterType (juce::roundToInt (realValue (band, "type")));
    double freq = realValue (band, "freq");
    float gain = hasGain (type) ? realValue (band, "gain") : 0.0f;
    if (type == FilterType::BoostCut) { freq = juce::jmin (freq, boostCutMaxFreq); gain = juce::jmax (0.0f, gain); }
    return { freqToX (freq), dbToY (gain) };
}

int ResponseGraph::nodeAt (juce::Point<float> p) const
{
    int best = -1;
    float bestDistance = nodeRadius + 5.0f;

    for (int i = 0; i < numBands; ++i)
    {
        const float d = nodePosition (i).getDistanceFrom (p);
        if (d <= bestDistance) { best = i; bestDistance = d; }   // gana el dibujado encima
    }
    return best;
}

void ResponseGraph::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (bounds, 10.0f, 1.2f);

    const auto r = plot();

    for (double decade = 10.0; decade <= 10000.0; decade *= 10.0)
        for (int m = 1; m <= 9; ++m)
        {
            const double f = decade * m;
            if (f < minFreq || f > graphMaxFreq) continue;
            g.setColour (m == 1 ? colours::gridStrong : colours::grid);
            g.fillRect (freqToX (f), r.getY(), 1.0f, r.getHeight());
        }

    g.setFont (font (18.0f));

    for (int db = -12; db <= 12; db += 3)
    {
        const float y = dbToY (db);
        g.setColour (db == 0 ? colours::gridStrong.brighter (0.4f) : colours::grid);
        g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
        g.setColour (colours::text);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (20.0f, y - 11.0f, 58.0f, 22.0f),
                    juce::Justification::centredRight);
    }

    static constexpr int labels[] { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 30000 };
    for (int f : labels)
    {
        const auto label = f >= 1000 ? juce::String (f / 1000) + " kHz" : juce::String (f) + " Hz";
        g.drawText (label, juce::Rectangle<float> (freqToX (f) - 36.0f, r.getBottom() + 14.0f, 72.0f, 22.0f),
                    juce::Justification::centred);
    }

    g.setColour (colours::dimText);
    g.drawText ("GAIN (dB)", juce::Rectangle<float> (34.0f, 24.0f, 120.0f, 22.0f), juce::Justification::centredLeft);

    const auto& an = processor.analyzer;
    if (an.enabled)
    {
        g.setFont (font (13.0f));
        for (int i = 0; i <= 3; ++i)   // escala del analizador, a la derecha
        {
            const float y = r.getY() + r.getHeight() * float (i) / 3.0f;
            g.drawText (juce::String (an.topDb - an.rangeDb * i / 3), juce::Rectangle<float> (r.getRight() + 6.0f, y - 9.0f, 52.0f, 18.0f),
                        juce::Justification::centredLeft);
        }
    }

    // Respuesta: la principal reúne las bandas en estéreo; cada banda de un solo canal añade su curva.
    const auto s = reader.read();
    std::array<Coeffs, numBands> coeffs;
    for (int i = 0; i < numBands; ++i)
    {
        const auto& b = s.bands[size_t (i)];
        const auto prototype = b.analog();
        // En Fase Natural la magnitud final es la analógica.
        coeffs[size_t (i)] = design (prototype, sampleRate);
    }

    const int steps = int (r.getWidth() / 2.0f);
    const double limit = juce::jmin (graphMaxFreq, sampleRate * 0.499);

    auto buildCurve = [&] (int extraBand)
    {
        juce::Path curve;
        for (int n = 0; n <= steps; ++n)
        {
            const float x = r.getX() + r.getWidth() * float (n) / float (steps);
            const double f = xToFreq (x);
            if (f > limit) break;
            const double w = 2.0 * pi * f / sampleRate;
            double magnitude = 1.0;

            for (int i = 0; i < numBands; ++i)
            {
                const auto& b = s.bands[size_t (i)];
                if (b.enabled && (b.mode == ChannelMode::Stereo || i == extraBand))
                    magnitude *= s.naturalPhase ? std::sqrt (b.analog().power (f)) : std::abs (coeffs[size_t (i)].response (w));
            }

            const double db = 20.0 * std::log10 (juce::jmax (magnitude, 1.0e-6));
            const float y = juce::jlimit (r.getY() - 40.0f, r.getBottom() + 40.0f, dbToY (db));

            if (n == 0) curve.startNewSubPath (x, y);
            else        curve.lineTo (x, y);
        }
        return curve;
    };

    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (r.getSmallestIntegerContainer());

        spectrum.paint (g, r, graphMaxFreq);

        const auto curve = buildCurve (-1);
        juce::Path fill (curve);
        fill.lineTo (curve.getCurrentPosition().x, dbToY (0));
        fill.lineTo (r.getX(), dbToY (0));
        fill.closeSubPath();

        const auto tint = colours::accent.withAlpha (s.bypass ? 0.06f : 0.26f);
        juce::ColourGradient gradient (tint, 0.0f, r.getY(), tint, 0.0f, r.getBottom(), false);
        gradient.addColour (0.5, colours::accent.withAlpha (0.02f));
        g.setGradientFill (gradient);
        g.fillPath (fill);

        for (int i = 0; i < numBands; ++i)
        {
            const auto& b = s.bands[size_t (i)];
            if (b.enabled && b.mode != ChannelMode::Stereo)
            {
                g.setColour (colours::band (i).withAlpha (0.85f));
                g.strokePath (buildCurve (i), juce::PathStrokeType (1.6f));
            }
        }

        g.setColour (s.bypass ? colours::dimText : colours::curve);
        g.strokePath (curve, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved));
    }

    g.setColour (colours::gridStrong);
    g.drawRect (r, 1.0f);

    for (int i = 0; i < numBands; ++i)
    {
        const auto p = nodePosition (i);
        const bool on = s.bands[size_t (i)].enabled;
        const float radius = nodeRadius + ((i == hovered || i == dragged) ? 2.5f : 0.0f);
        const auto circle = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (p);

        g.setColour (on ? colours::band (i) : colours::module);
        g.fillEllipse (circle);
        g.setColour (on ? colours::panel : colours::band (i).withAlpha (0.6f));
        g.drawEllipse (circle, 1.6f);
        g.setColour (on ? colours::panel : colours::band (i).withAlpha (0.8f));
        g.setFont (font (18.0f, true));
        g.drawText (juce::String (i + 1), circle, juce::Justification::centred);

        if (i == selected)
        {
            g.setColour (colours::text);
            g.drawEllipse (circle.expanded (4.0f), 1.6f);
        }

        if (const auto mode = s.bands[size_t (i)].mode; mode != ChannelMode::Stereo)
        {
            static const char* marks[] { "", "M", "S", "I", "D" };
            g.setColour (colours::band (i));
            g.setFont (font (13.0f, true));
            g.drawText (marks[int (mode)], juce::Rectangle<float> (p.x + radius + 2.0f, p.y - radius - 4.0f, 14.0f, 14.0f),
                        juce::Justification::centred);
        }
    }

    if (const int i = dragged >= 0 ? dragged : hovered; i >= 0)
    {
        const auto& b = s.bands[size_t (i)];
        auto text = params::formatFreq (float (b.freq));
        if (b.type == FilterType::BoostCut)
            text << "   Boost " << juce::String (juce::jmax (0.0, b.gainDb), 1) << " dB   Cut " << juce::String (b.cutDb, 1) << " dB";
        else
        {
            if (hasGain (b.type)) text << "   " << params::formatGain (float (b.gainDb));
            text << "   Q " << params::formatQ (float (b.q));
        }

        g.setColour (colours::band (i));
        g.setFont (font (18.0f));
        g.drawText (text, juce::Rectangle<float> (170.0f, 24.0f, 420.0f, 22.0f),
                    juce::Justification::centredLeft);
    }
}

void ResponseGraph::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown()) return;

    dragged = nodeAt (e.position);
    if (auto* parent = getParentComponent()) parent->grabKeyboardFocus();
    if (dragged < 0) return;
    setSelected (dragged);

    grabOffset = nodePosition (dragged) - e.position;
    param (dragged, "freq").beginChangeGesture();
    param (dragged, "gain").beginChangeGesture();
    repaint();
}

void ResponseGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;

    const auto target = e.position + grabOffset;
    const auto type = FilterType (juce::roundToInt (realValue (dragged, "type")));

    setReal (dragged, "freq", float (xToFreq (target.x)));
    if (type == FilterType::BoostCut)
    {
        setReal (dragged, "freq", float (juce::jmin (xToFreq (target.x), boostCutMaxFreq)));
        setReal (dragged, "gain", float (juce::jmax (0.0, yToDb (target.y))));
    }
    else if (hasGain (type))
        setReal (dragged, "gain", float (yToDb (target.y)));

    repaint();
}

void ResponseGraph::mouseUp (const juce::MouseEvent&)
{
    if (dragged < 0) return;

    param (dragged, "freq").endChangeGesture();
    param (dragged, "gain").endChangeGesture();
    dragged = -1;
    repaint();
}

void ResponseGraph::mouseMove (const juce::MouseEvent& e)
{
    const int now = nodeAt (e.position);
    if (now != hovered)
    {
        hovered = now;
        setMouseCursor (now >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ResponseGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const int i = nodeAt (e.position); i >= 0)
    {
        auto& gain = param (i, "gain");
        gain.beginChangeGesture();   // llega después de mouseUp: necesita su propio gesto
        gain.setValueNotifyingHost (gain.getDefaultValue());
        gain.endChangeGesture();
        repaint();
    }
}

void ResponseGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int i = dragged >= 0 ? dragged : nodeAt (e.position);
    if (i < 0 || std::abs (wheel.deltaY) < 1.0e-6f) return;

    const bool boostCut = juce::roundToInt (realValue (i, "type")) == int (FilterType::BoostCut);
    auto& q = param (i, boostCut ? "cut" : "q");
    q.beginChangeGesture();
    q.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, q.getValue() + (wheel.deltaY > 0 ? 0.03f : -0.03f)));
    q.endChangeGesture();
    repaint();
}
} // namespace heberix::ui
