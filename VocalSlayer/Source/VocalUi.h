#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "VocalProcessor.h"
#include <functional>
#include <map>

namespace vsui
{
// Two colour themes: Basic (friendly, lighter violet and teal) and Pro (dark studio, red).
struct Theme
{
    juce::Colour background, panel, panel2, track, accent, accent2, text, dim, good, warn;
};

inline Theme makeTheme (bool basic)
{
    if (basic)
        return { juce::Colour (0xff1c1a2c), juce::Colour (0xff2a2741), juce::Colour (0xff353152), juce::Colour (0xff47426a),
                 juce::Colour (0xff9d7bff), juce::Colour (0xff3fcfc0), juce::Colour (0xfff3f0ff), juce::Colour (0xffb3aed4),
                 juce::Colour (0xff5fd08a), juce::Colour (0xfff0b050) };
    return { juce::Colour (0xff15161b), juce::Colour (0xff20222a), juce::Colour (0xff272a33), juce::Colour (0xff363945),
             juce::Colour (0xffe0405a), juce::Colour (0xff8a6cf0), juce::Colour (0xffeceaf0), juce::Colour (0xff9a9ca8),
             juce::Colour (0xff5fd08a), juce::Colour (0xfff0a040) };
}

// The theme used while painting. The editor sets it when the mode changes and
// before it paints, so every component in the window paints with the same theme.
inline Theme& theme()
{
    static Theme t = makeTheme (false);
    return t;
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel() { applyTheme(); }

    void applyTheme()
    {
        using namespace juce;
        setColour (Slider::textBoxTextColourId, theme().text);
        setColour (Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (Label::textColourId, theme().text);
        setColour (ComboBox::backgroundColourId, theme().panel2);
        setColour (ComboBox::outlineColourId, theme().track);
        setColour (ComboBox::textColourId, theme().text);
        setColour (ComboBox::arrowColourId, theme().accent);
        setColour (PopupMenu::backgroundColourId, theme().panel2);
        setColour (PopupMenu::highlightedBackgroundColourId, theme().accent);
        setColour (PopupMenu::textColourId, theme().text);
        setColour (TextButton::buttonColourId, theme().track);
        setColour (TextButton::buttonOnColourId, theme().accent);
        setColour (TextButton::textColourOffId, theme().text);
        setColour (TextButton::textColourOnId, juce::Colours::white);
        setColour (TooltipWindow::backgroundColourId, theme().panel2);
        setColour (TooltipWindow::textColourId, theme().text);
        setColour (AlertWindow::backgroundColourId, theme().panel2);
        setColour (AlertWindow::textColourId, theme().text);
        setColour (TextEditor::backgroundColourId, theme().background);
        setColour (TextEditor::textColourId, theme().text);
        setColour (TextEditor::outlineColourId, theme().track);
        setColour (TextEditor::focusedOutlineColourId, theme().accent);
        setColour (ListBox::backgroundColourId, theme().background);
        setColour (ScrollBar::thumbColourId, theme().track);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && std::abs (s.getMinimum() + s.getMaximum()) < 1.0e-3;
        const float zeroPos = bipolar ? (float) s.valueToProportionOfLength (0.0) : 0.0f;
        const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
        const auto c = bounds.getCentre();
        const float lineW = juce::jmax (2.5f, radius * 0.13f);
        const float arcR = radius - lineW / 2.0f;
        const float angle = start + pos * (end - start);

        juce::Path bg;
        bg.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, start, end, true);
        g.setColour (theme().track);
        g.strokePath (bg, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float from = start + zeroPos * (end - start);
        juce::Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setGradientFill (juce::ColourGradient (theme().accent2, c.x - radius, c.y + radius, theme().accent, c.x + radius, c.y - radius, false));
        g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Effective value (Pro value + Simple macro), when a macro moves it.
        const auto eff = s.getProperties()["effective"];
        if (! eff.isVoid())
        {
            const float ea = start + (float) (double) eff * (end - start);
            if (std::abs (ea - angle) > 0.02f)
            {
                juce::Path e;
                const float r2 = arcR + lineW * 0.9f;
                e.addCentredArc (c.x, c.y, r2, r2, 0.0f, juce::jmin (ea, angle), juce::jmax (ea, angle), true);
                g.setColour (theme().warn.withAlpha (0.9f));
                g.strokePath (e, juce::PathStrokeType (1.6f));
                g.fillEllipse (c.x + r2 * std::sin (ea) - 2.5f, c.y - r2 * std::cos (ea) - 2.5f, 5.0f, 5.0f);
            }
        }

        const float capR = arcR - lineW * 1.5f;
        g.setColour (theme().panel2.brighter (0.08f));
        g.fillEllipse (c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
        g.setColour (theme().text);
        g.drawLine ({ c, { c.x + (capR - 2.0f) * std::sin (angle), c.y - (capR - 2.0f) * std::cos (angle) } }, 2.2f);
    }
};

using APVTS = juce::AudioProcessorValueTreeState;

inline const juce::String& paramId (int p) { return vs::paramTable()[(size_t) p].id; }

// Rotary knob with a label above and the value below.
class ParamKnob : public juce::Component
{
public:
    ParamKnob (APVTS& state, int paramIndex, const juce::String& name, const juce::String& tip, bool large = false,
               const juce::String& subtitle = {})
        : param (paramIndex)
    {
        if (subtitle.isNotEmpty())
        {
            sub.setText (subtitle, juce::dontSendNotification);
            sub.setJustificationType (juce::Justification::centred);
            sub.setFont (juce::FontOptions (10.5f));
            sub.setColour (juce::Label::textColourId, theme().dim.withAlpha (0.8f));
            sub.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (sub);
            word.setJustificationType (juce::Justification::centred);
            word.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            word.setColour (juce::Label::textColourId, theme().accent2);
            word.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (word);
        }
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, large ? 86 : 72, large ? 18 : 15);
        slider.setTooltip (tip);
        addAndMakeVisible (slider);
        label.setText (name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (large ? 13.0f : 11.0f, juce::Font::bold));
        label.setColour (juce::Label::textColourId, theme().dim);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
        attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId (paramIndex), slider);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (16));
        if (sub.getText().isNotEmpty())
        {
            sub.setBounds (r.removeFromTop (14));
            word.setBounds (r.removeFromBottom (15));
        }
        slider.setBounds (r);
    }

    // Basic mode: the value in words (e.g. Subtle / Medium / Strong).
    void setWord (const juce::String& w) { if (word.getText() != w) word.setText (w, juce::dontSendNotification); }
    void refreshColours()
    {
        label.setColour (juce::Label::textColourId, theme().dim);
        sub.setColour (juce::Label::textColourId, theme().dim.withAlpha (0.8f));
        word.setColour (juce::Label::textColourId, theme().accent2);
    }

    const int param;
    juce::Slider slider;

private:
    juce::Label label, sub, word;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
};

class ParamChoice : public juce::Component
{
public:
    ParamChoice (APVTS& state, int paramIndex, const juce::String& name, const juce::String& tip)
    {
        box.addItemList (vs::paramTable()[(size_t) paramIndex].choices, 1);
        box.setJustificationType (juce::Justification::centred);
        box.setTooltip (tip);
        addAndMakeVisible (box);
        label.setText (name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        label.setColour (juce::Label::textColourId, theme().dim);
        addAndMakeVisible (label);
        attachment = std::make_unique<APVTS::ComboBoxAttachment> (state, paramId (paramIndex), box);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (label.getText().isNotEmpty()) label.setBounds (r.removeFromTop (16));
        box.setBounds (r.withSizeKeepingCentre (r.getWidth(), 24));
    }

    juce::ComboBox box;

private:
    juce::Label label;
    std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
};

class ParamToggle : public juce::Component
{
public:
    ParamToggle (APVTS& state, int paramIndex, const juce::String& name, const juce::String& tip)
    {
        button.setButtonText (name);
        button.setClickingTogglesState (true);
        button.setTooltip (tip);
        addAndMakeVisible (button);
        attachment = std::make_unique<APVTS::ButtonAttachment> (state, paramId (paramIndex), button);
    }
    void resized() override { button.setBounds (getLocalBounds().withSizeKeepingCentre (getWidth(), 26)); }
    juce::TextButton button;

private:
    std::unique_ptr<APVTS::ButtonAttachment> attachment;
};

// A Pro panel: titled sections of controls, laid out in rows that wrap.
class ParamPanel : public juce::Component
{
public:
    struct Item { int param; juce::String label; juce::String tip; };

    explicit ParamPanel (APVTS& s) : state (s) {}

    void addSection (const juce::String& title, const std::vector<Item>& items)
    {
        Section sec;
        sec.title = title;
        for (const auto& it : items)
        {
            const auto kind = vs::paramTable()[(size_t) it.param].kind;
            std::unique_ptr<juce::Component> c;
            int w = 74, h = 92;
            if (kind == vs::Kind::choice)      { c = std::make_unique<ParamChoice> (state, it.param, it.label, it.tip); w = 124; h = 46; }
            else if (kind == vs::Kind::toggle) { c = std::make_unique<ParamToggle> (state, it.param, it.label, it.tip); w = 104; h = 30; }
            else
            {
                auto k = std::make_unique<ParamKnob> (state, it.param, it.label, it.tip);
                knobs.push_back (k.get());
                c = std::move (k);
            }
            addAndMakeVisible (*c);
            sec.items.push_back ({ c.get(), w, h });
            owned.push_back (std::move (c));
        }
        sections.push_back (std::move (sec));
    }

    // Adds a component owned elsewhere (e.g. a button) to the last section.
    void addCustom (juce::Component& c, int w, int h)
    {
        addAndMakeVisible (c);
        if (sections.empty()) addSection ({}, {});
        sections.back().items.push_back ({ &c, w, h });
    }

    int getRequiredHeight (int width) const { return layout (width, false); }
    void resized() override { layout (getWidth(), true); }

    void paint (juce::Graphics& g) override
    {
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        for (const auto& s : sections)
        {
            g.setColour (theme().dim.withAlpha (0.85f));
            g.drawText (s.title.toUpperCase(), 6, s.titleY, getWidth() - 12, 14, juce::Justification::centredLeft);
            g.setColour (theme().track.withAlpha (0.6f));
            g.drawHorizontalLine (s.titleY + 16, 6.0f, (float) getWidth() - 6.0f);
        }
    }

    std::vector<ParamKnob*> knobs;

private:
    struct Placed { juce::Component* c; int w, h; };
    struct Section { juce::String title; std::vector<Placed> items; int titleY = 0; };

    int layout (int width, bool apply) const
    {
        int y = 4;
        for (auto& sConst : sections)
        {
            auto& s = const_cast<Section&> (sConst);
            s.titleY = y;
            y += 22;
            int x = 6, rowH = 0;
            for (auto& it : s.items)
            {
                if (x + it.w > width - 6 && x > 6) { x = 6; y += rowH + 6; rowH = 0; }
                rowH = std::max (rowH, 92);
                if (apply) it.c->setBounds (x, y + (92 - it.h) / 2, it.w, it.h);
                x += it.w + 6;
            }
            y += rowH + 12;
        }
        return y;
    }

    APVTS& state;
    std::vector<Section> sections;
    std::vector<std::unique_ptr<juce::Component>> owned;
};

// Interactive EQ display: live spectrum (in and out), the total curve and one
// draggable node per band. Drag = frequency/gain, wheel = Q, double-click =
// band on/off (or add a band on empty space), right-click = band type.
class EqGraph : public juce::Component, private juce::Timer
{
public:
    // instance: EQ 1-8 (0-7). toneStage: this EQ also runs the tone stage and the tone match.
    explicit EqGraph (VocalSlayerProcessor& p, int eqInstance = 0, bool toneStage = true)
        : proc (p), instance (eqInstance), tone (toneStage), fft (12)
    {
        proc.engine.setScopeEqInstance (instance);
        fifo.assign (4096, 0.0f);
        fftData.assign (8192, 0.0f);
        specIn.assign (2049, -120.0f);
        specOut.assign (2049, -120.0f);
        startTimerHz (30);
    }

    std::function<void (int)> onSelect;
    int selected = 0;

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme().background);
        g.fillRoundedRectangle (r, 6.0f);

        // Grid.
        g.setFont (juce::FontOptions (10.0f));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = freqToX (f);
            g.setColour (theme().track.withAlpha (0.5f));
            g.drawVerticalLine ((int) x, 0.0f, r.getBottom());
            g.setColour (theme().dim.withAlpha (0.7f));
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), (int) x + 2, (int) r.getBottom() - 14, 30, 12, juce::Justification::left);
        }
        for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
        {
            const float y = gainToY (db);
            g.setColour (theme().track.withAlpha (db == 0.0 ? 0.9f : 0.4f));
            g.drawHorizontalLine ((int) y, 0.0f, r.getRight());
            g.setColour (theme().dim.withAlpha (0.7f));
            g.drawText (juce::String ((int) db), 4, (int) y - 12, 30, 12, juce::Justification::left);
        }

        // Spectra.
        auto spectrumPath = [&] (const std::vector<float>& s)
        {
            juce::Path p;
            const double fs = proc.engine.getSampleRate();
            bool started = false;
            for (int x = 0; x < getWidth(); x += 2)
            {
                const double f = xToFreq ((float) x);
                const int bin = juce::jlimit (1, 2047, (int) (f / fs * 4096.0));
                const float y = juce::jmap (juce::jlimit (-90.0f, 0.0f, s[(size_t) bin]), -90.0f, 0.0f, r.getBottom(), r.getY() + 10.0f);
                if (! started) { p.startNewSubPath ((float) x, y); started = true; }
                else p.lineTo ((float) x, y);
            }
            return p;
        };
        g.setColour (theme().dim.withAlpha (0.25f));
        g.strokePath (spectrumPath (specIn), juce::PathStrokeType (1.0f));
        auto out = spectrumPath (specOut);
        auto fill = out;
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (0.0f, r.getBottom());
        fill.closeSubPath();
        g.setColour (theme().accent2.withAlpha (0.12f));
        g.fillPath (fill);
        g.setColour (theme().accent2.withAlpha (0.5f));
        g.strokePath (out, juce::PathStrokeType (1.0f));

        // Total EQ curve.
        juce::Path curve;
        for (int x = 0; x < getWidth(); x += 2)
        {
            const float y = gainToY (responseDb (xToFreq ((float) x)));
            if (x == 0) curve.startNewSubPath ((float) x, y);
            else curve.lineTo ((float) x, y);
        }
        g.setColour (theme().accent);
        g.strokePath (curve, juce::PathStrokeType (2.2f));

        // Band nodes.
        for (int b = 0; b < vs::numEqBands; ++b)
        {
            const auto pt = nodePos (b);
            const bool on = proc.getValue (ep (b, vs::eqOn)) > 0.5f;
            const auto col = juce::Colour::fromHSV ((float) b / 8.0f, 0.55f, 0.95f, 1.0f);
            if (on && isFollowing (b))   // follow: a ring where the band really is right now
            {
                const float fx = freqToX (liveFreq (b));
                g.setColour (col.withAlpha (0.5f));
                g.drawLine (pt.x, pt.y, fx, pt.y, 1.0f);
                g.setColour (col);
                g.drawEllipse (fx - 7.0f, pt.y - 7.0f, 14.0f, 14.0f, 2.0f);
            }
            g.setColour (on ? col : theme().dim.withAlpha (0.35f));
            const float rad = b == selected ? 8.0f : 6.0f;
            g.fillEllipse (pt.x - rad, pt.y - rad, rad * 2.0f, rad * 2.0f);
            g.setColour (theme().background);
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (pt.x - rad, pt.y - rad, rad * 2.0f, rad * 2.0f), juce::Justification::centred);
            if (on && proc.getValue (ep (b, vs::eqDyn)) > 0.5f)   // dynamic: show the live gain
            {
                g.setColour (col.withAlpha (0.8f));
                const float dy = gainToY (proc.engine.getEqAppliedGain (b, instance));
                g.drawLine (pt.x, pt.y, pt.x, dy, 2.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = findNode (e.position);
        if (dragging < 0) return;
        selected = dragging;
        if (onSelect) onSelect (selected);
        if (e.mods.isPopupMenu()) { showTypeMenu (dragging); dragging = -1; return; }
        for (int f : { vs::eqFreq, vs::eqGain }) proc.getParam (ep (dragging, f))->beginChangeGesture();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0) return;
        set (dragging, vs::eqFreq, (float) xToFreq (e.position.x));
        if (hasGain (dragging)) set (dragging, vs::eqGain, (float) juce::jlimit (-18.0, 18.0, yToGain (e.position.y)));
        if (proc.getValue (ep (dragging, vs::eqOn)) < 0.5f) set (dragging, vs::eqOn, 1.0f);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging >= 0)
            for (int f : { vs::eqFreq, vs::eqGain }) proc.getParam (ep (dragging, f))->endChangeGesture();
        dragging = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int b = findNode (e.position);
        if (b >= 0) { setGesture (b, vs::eqOn, proc.getValue (ep (b, vs::eqOn)) > 0.5f ? 0.0f : 1.0f); repaint(); return; }
        // Empty space: switch on the first free band as a bell right there.
        for (int i = 0; i < vs::numEqBands; ++i)
            if (proc.getValue (ep (i, vs::eqOn)) < 0.5f)
            {
                setGesture (i, vs::eqType, (float) vs::bell);
                setGesture (i, vs::eqFreq, (float) xToFreq (e.position.x));
                setGesture (i, vs::eqGain, (float) juce::jlimit (-18.0, 18.0, yToGain (e.position.y)));
                setGesture (i, vs::eqOn, 1.0f);
                selected = i;
                if (onSelect) onSelect (i);
                break;
            }
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const int b = findNode (e.position) >= 0 ? findNode (e.position) : selected;
        const float q = proc.getValue (ep (b, vs::eqQ));
        setGesture (b, vs::eqQ, juce::jlimit (0.1f, 18.0f, q * std::pow (1.25f, w.deltaY * 4.0f)));
        repaint();
    }

private:
    int ep (int band, int field) const { return vs::eqParamOf (instance, band, field); }

    void timerCallback() override
    {
        pullSpectrum (proc.engine.scopeIn, specIn, fifoIn);
        pullSpectrum (proc.engine.scopeOut, specOut, fifo);
        repaint();
    }

    void pullSpectrum (vs::ScopeFifo& source, std::vector<float>& spec, std::vector<float>& buffer)
    {
        float tmp[4096];
        const int n = source.pull (tmp, 4096);
        if (buffer.size() != 4096) buffer.assign (4096, 0.0f);
        if (n <= 0) { for (auto& v : spec) v = std::max (-120.0f, v - 1.0f); return; }
        // Keep the newest 4096 samples.
        const int keep = 4096 - n;
        if (keep > 0) std::memmove (buffer.data(), buffer.data() + n, (size_t) keep * sizeof (float));
        std::memcpy (buffer.data() + std::max (0, keep), tmp + std::max (0, n - 4096), (size_t) std::min (n, 4096) * sizeof (float));
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < 4096; ++i)
            fftData[(size_t) i] = buffer[(size_t) i] * (0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / 4095.0f));
        fft.performFrequencyOnlyForwardTransform (fftData.data());
        for (int k = 1; k < 2049; ++k)
        {
            // Pink-weighted (+3 dB/oct) so a voice looks balanced, smoothed over time.
            const double f = k * proc.engine.getSampleRate() / 4096.0;
            const float db = 20.0f * std::log10 (fftData[(size_t) k] / 1024.0f + 1.0e-9f) + 10.0f * (float) std::log10 (f / 1000.0);
            spec[(size_t) k] = db > spec[(size_t) k] ? 0.5f * (spec[(size_t) k] + db) : spec[(size_t) k] * 0.85f + db * 0.15f;
        }
    }

    float freqToX (double f) const { return (float) (std::log (f / 20.0) / std::log (1000.0) * getWidth()); }
    double xToFreq (float x) const { return juce::jlimit (20.0, 20000.0, 20.0 * std::pow (1000.0, (double) x / getWidth())); }
    float gainToY (double db) const { return (float) (getHeight() * 0.5 - db / 18.0 * (getHeight() * 0.5 - 12.0)); }
    double yToGain (float y) const { return (getHeight() * 0.5 - y) / (getHeight() * 0.5 - 12.0) * 18.0; }

    bool hasGain (int b) const
    {
        const int t = juce::roundToInt (proc.getValue (ep (b, vs::eqType)));
        return t == vs::bell || t == vs::lowShelf || t == vs::highShelf || t == vs::tilt;
    }

    bool isFollowing (int b) const { return proc.getValue (ep (b, vs::eqFollow)) > 0.5f; }

    // Where the band acts right now (Follow moves it with the sung pitch).
    double liveFreq (int b) const
    {
        const float f = proc.engine.getEqFrequency (b, instance);
        return isFollowing (b) && f > 0.0f ? (double) f : (double) proc.getValue (ep (b, vs::eqFreq));
    }

    juce::Point<float> nodePos (int b) const
    {
        return { freqToX (proc.getValue (ep (b, vs::eqFreq))),
                 hasGain (b) ? gainToY (proc.getValue (ep (b, vs::eqGain))) : gainToY (0.0) };
    }

    int findNode (juce::Point<float> p) const
    {
        for (int b = vs::numEqBands - 1; b >= 0; --b)
            if (nodePos (b).getDistanceFrom (p) < 11.0f) return b;
        return -1;
    }

    void set (int band, int field, float v)
    {
        auto* p = proc.getParam (ep (band, field));
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    void setGesture (int band, int field, float v)
    {
        auto* p = proc.getParam (ep (band, field));
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }

    void showTypeMenu (int band)
    {
        juce::PopupMenu m;
        const auto& types = vs::paramTable()[(size_t) ep (band, vs::eqType)].choices;
        const int current = juce::roundToInt (proc.getValue (ep (band, vs::eqType)));
        for (int i = 0; i < types.size(); ++i) m.addItem (i + 1, types[i], true, i == current);
        m.addSeparator();
        m.addItem (100, proc.getValue (ep (band, vs::eqOn)) > 0.5f ? "Turn band off" : "Turn band on");
        m.addItem (101, "Dynamic", true, proc.getValue (ep (band, vs::eqDyn)) > 0.5f);
        juce::Component::SafePointer<EqGraph> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, band] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r == 100)      safe->setGesture (band, vs::eqOn, safe->proc.getValue (safe->ep (band, vs::eqOn)) > 0.5f ? 0.0f : 1.0f);
            else if (r == 101) safe->setGesture (band, vs::eqDyn, safe->proc.getValue (safe->ep (band, vs::eqDyn)) > 0.5f ? 0.0f : 1.0f);
            else               { safe->setGesture (band, vs::eqType, (float) (r - 1)); safe->setGesture (band, vs::eqOn, 1.0f); }
            safe->repaint();
        });
    }

    // Response of all bands (+ on EQ 1 the tone stage with the Simple macros and the tone match).
    double responseDb (double f) const
    {
        const double fs = proc.engine.getSampleRate();
        double db = 0.0;
        std::array<gs::Biquad, 4> st;
        for (int b = 0; b < vs::numEqBands; ++b)
        {
            if (proc.getValue (ep (b, vs::eqOn)) < 0.5f) continue;
            vs::EqBandSettings s;
            s.on = true;
            s.type = juce::roundToInt (proc.getValue (ep (b, vs::eqType)));
            s.freq = (float) liveFreq (b);
            s.gain = proc.getValue (ep (b, vs::eqGain));
            s.q = proc.getValue (ep (b, vs::eqQ));
            s.slope = juce::roundToInt (proc.getValue (ep (b, vs::eqSlope)));
            const int n = vs::EqDesign::design (s, fs, s.gain, st);
            for (int i = 0; i < n; ++i) db += 20.0 * std::log10 (vs::EqDesign::magnitude (st[(size_t) i], fs, f) + 1.0e-12);
        }
        if (! tone) return juce::jlimit (-24.0, 24.0, db);
        gs::Biquad t;
        const double body = proc.getValue (vs::pToneBody) + (proc.getValue (vs::pMBody) - 50.0) * 0.1;
        const double pres = proc.getValue (vs::pTonePresence) + (proc.getValue (vs::pMPresence) - 50.0) * 0.1;
        const double air = proc.getValue (vs::pToneAir) + (proc.getValue (vs::pMAir) - 50.0) * 0.1;
        t.setLowShelf (fs, 200.0, body);   db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setPeak (fs, 4000.0, 0.8, pres); db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setHighShelf (fs, std::min (11000.0, 0.4 * fs), air); db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setLowShelf (fs, 200.0, proc.getValue (vs::pMatchLow));       db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setPeak (fs, 450.0, 0.9, proc.getValue (vs::pMatchLowMid));   db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setPeak (fs, 1800.0, 0.8, proc.getValue (vs::pMatchMid));     db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        t.setHighShelf (fs, 8000.0, proc.getValue (vs::pMatchHigh));    db += 20.0 * std::log10 (vs::EqDesign::magnitude (t, fs, f));
        return juce::jlimit (-24.0, 24.0, db);
    }

    VocalSlayerProcessor& proc;
    const int instance;
    const bool tone;
    juce::dsp::FFT fft;
    std::vector<float> fifo, fifoIn, fftData, specIn, specOut;
    int dragging = -1;
};

// Live pitch history: what is sung (white) and where Tune takes it (colour).
class PitchGraph : public juce::Component, private juce::Timer
{
public:
    explicit PitchGraph (VocalSlayerProcessor& p) : proc (p) { sung.assign (150, 0.0f); target.assign (150, 0.0f); startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme().background);
        g.fillRoundedRectangle (r, 6.0f);
        float centre = 60.0f;
        {
            std::vector<float> v;
            for (float s : sung) if (s > 0.0f) v.push_back (s);
            if (! v.empty()) { std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); centre = std::round (v[v.size() / 2]); }
        }
        const float span = 7.0f;
        auto yOf = [&] (float m) { return r.getCentreY() - (m - centre) / span * (r.getHeight() * 0.5f - 6.0f); };
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        g.setFont (juce::FontOptions (10.0f));
        for (int n = (int) (centre - span); n <= (int) (centre + span); ++n)
        {
            const bool natural = std::string ("CDEFGAB").find (names[((n % 12) + 12) % 12][0]) != std::string::npos && names[((n % 12) + 12) % 12][1] == 0;
            g.setColour (theme().track.withAlpha (natural ? 0.55f : 0.25f));
            g.drawHorizontalLine ((int) yOf ((float) n), 30.0f, r.getRight());
            const int pc = ((n % 12) + 12) % 12;
            if (natural && pc != 5 && pc != 11) { g.setColour (theme().dim); g.drawText (names[((n % 12) + 12) % 12] + juce::String (n / 12 - 1), 2, (int) yOf ((float) n) - 6, 28, 12, juce::Justification::left); }
        }
        auto line = [&] (const std::vector<float>& d, juce::Colour c, float w)
        {
            juce::Path p;
            bool drawing = false;
            for (size_t i = 0; i < d.size(); ++i)
            {
                const float x = 30.0f + (r.getWidth() - 30.0f) * (float) i / (float) (d.size() - 1);
                if (d[i] <= 0.0f) { drawing = false; continue; }
                if (! drawing) { p.startNewSubPath (x, yOf (d[i])); drawing = true; }
                else p.lineTo (x, yOf (d[i]));
            }
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (w));
        };
        line (target, theme().accent.withAlpha (0.8f), 3.0f);
        line (sung, theme().text, 1.5f);
    }

private:
    void timerCallback() override
    {
        std::rotate (sung.begin(), sung.begin() + 1, sung.end());
        std::rotate (target.begin(), target.begin() + 1, target.end());
        const bool voiced = proc.engine.isVoiced();
        sung.back() = voiced ? proc.engine.getDetectedMidi() : 0.0f;
        target.back() = voiced && proc.getValue (vs::pTune) > 0.0f ? proc.engine.getTargetMidi() : 0.0f;
        repaint();
    }

    VocalSlayerProcessor& proc;
    std::vector<float> sung, target;
};
// Goniometer (stereo image: vertical = mono, horizontal = side) with a
// correlation bar underneath (+1 mono, 0 wide, below 0 = phase problems in mono).
class Goniometer : public juce::Component, private juce::Timer
{
public:
    explicit Goniometer (VocalSlayerProcessor& p) : proc (p) { pointsL.assign (1024, 0.0f); pointsR.assign (1024, 0.0f); startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme().background);
        g.fillRoundedRectangle (r, 6.0f);
        auto bar = r.removeFromBottom (22).reduced (8, 4);
        const auto c = r.getCentre();
        const float rad = std::min (r.getWidth(), r.getHeight()) * 0.45f;
        g.setColour (theme().track.withAlpha (0.6f));
        g.drawLine (c.x, c.y - rad, c.x, c.y + rad, 1.0f);
        g.drawLine (c.x - rad, c.y, c.x + rad, c.y, 1.0f);
        g.drawEllipse (c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f, 1.0f);
        g.setFont (juce::FontOptions (10.0f));
        g.setColour (theme().dim);
        g.drawText ("M", (int) c.x - 6, (int) (c.y - rad) - 14, 12, 12, juce::Justification::centred);
        g.drawText ("L", (int) (c.x - rad) - 2, (int) (c.y - rad) + 2, 12, 12, juce::Justification::centred);
        g.drawText ("R", (int) (c.x + rad) - 10, (int) (c.y - rad) + 2, 12, 12, juce::Justification::centred);

        float peak = 1.0e-4f;
        for (size_t i = 0; i < pointsL.size(); ++i) peak = std::max (peak, std::max (std::abs (pointsL[i]), std::abs (pointsR[i])));
        const float scale = rad / std::max (0.05f, peak);
        g.setColour (theme().accent2.withAlpha (0.55f));
        for (size_t i = 0; i < pointsL.size(); ++i)
        {
            const float m = (pointsL[i] + pointsR[i]) * 0.7071f, s = (pointsL[i] - pointsR[i]) * 0.7071f;
            g.fillRect (c.x - s * scale, c.y - m * scale, 1.5f, 1.5f);
        }

        const float corr = proc.engine.getCorrelation();
        g.setColour (theme().track);
        g.fillRoundedRectangle (bar, 3.0f);
        const float x = bar.getX() + (corr + 1.0f) * 0.5f * bar.getWidth();
        g.setColour (corr < 0.0f ? juce::Colours::orangered : corr < 0.3f ? theme().warn : theme().good);
        g.fillRoundedRectangle (juce::Rectangle<float> (std::min (x, bar.getCentreX()), bar.getY(), std::abs (x - bar.getCentreX()) + 2.0f, bar.getHeight()), 3.0f);
        g.setColour (theme().text);
        g.drawText ("CORRELATION " + juce::String (corr, 2), bar.toNearestInt(), juce::Justification::centred);
    }

private:
    void timerCallback() override
    {
        float l[1024], r[1024];
        const int nl = proc.engine.scopeL.pull (l, 1024), nr = proc.engine.scopeR.pull (r, 1024);
        const int n = std::min (nl, nr);
        if (n > 0)
        {
            std::rotate (pointsL.begin(), pointsL.begin() + n % 1024, pointsL.end());
            std::rotate (pointsR.begin(), pointsR.begin() + n % 1024, pointsR.end());
            for (int i = 0; i < std::min (n, 1024); ++i)
            {
                pointsL[(size_t) (1024 - std::min (n, 1024) + i)] = l[i];
                pointsR[(size_t) (1024 - std::min (n, 1024) + i)] = r[i];
            }
        }
        repaint();
    }

    VocalSlayerProcessor& proc;
    std::vector<float> pointsL, pointsR;
};

// Gain-reduction history: compression (violet) and limiting (orange) over the last seconds.
class GrHistory : public juce::Component
{
public:
    GrHistory() { comp.assign (240, 0.0f); lim.assign (240, 0.0f); }

    void push (float compDb, float limDb)
    {
        std::rotate (comp.begin(), comp.begin() + 1, comp.end());
        std::rotate (lim.begin(), lim.begin() + 1, lim.end());
        comp.back() = compDb;
        lim.back() = limDb;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme().background);
        g.fillRoundedRectangle (r, 6.0f);
        g.setFont (juce::FontOptions (10.0f));
        for (int db : { 3, 6, 12 })
        {
            const float y = r.getY() + 4.0f + (float) db / 15.0f * (r.getHeight() - 8.0f);
            g.setColour (theme().track.withAlpha (0.5f));
            g.drawHorizontalLine ((int) y, 30.0f, r.getRight());
            g.setColour (theme().dim);
            g.drawText ("-" + juce::String (db), 2, (int) y - 6, 26, 12, juce::Justification::left);
        }
        auto draw = [&] (const std::vector<float>& d, juce::Colour c)
        {
            juce::Path p;
            p.startNewSubPath (30.0f, r.getY() + 4.0f);
            for (size_t i = 0; i < d.size(); ++i)
                p.lineTo (30.0f + (r.getWidth() - 30.0f) * (float) i / (float) (d.size() - 1),
                          r.getY() + 4.0f + juce::jlimit (0.0f, 15.0f, d[i]) / 15.0f * (r.getHeight() - 8.0f));
            p.lineTo (r.getRight(), r.getY() + 4.0f);
            p.closeSubPath();
            g.setColour (c.withAlpha (0.35f));
            g.fillPath (p);
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (1.2f));
        };
        draw (comp, theme().accent2);
        draw (lim, theme().warn);
        g.setColour (theme().dim);
        g.drawText ("GAIN REDUCTION  (violet: compressors, orange: limiter)", 34, (int) r.getBottom() - 16, 400, 14, juce::Justification::left);
    }

private:
    std::vector<float> comp, lim;
};

// Searchable preset browser: search box, category filter, favourites.
class PresetBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PresetBrowser (VocalSlayerProcessor& p) : proc (p)
    {
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search presets...", theme().dim);
        search.onTextChange = [this] { refresh(); };
        addAndMakeVisible (category);
        category.addItem ("All", 1);
        category.addItem ("Favourites", 2);
        int id = 3;
        for (const auto& c : vs::presetCategories()) category.addItem (c, id++);
        category.addItem ("User", id);
        category.setSelectedId (1, juce::dontSendNotification);
        category.onChange = [this] { refresh(); };
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (26);
        for (auto* b : { &load, &fav, &close }) addAndMakeVisible (*b);
        load.setColour (juce::TextButton::buttonColourId, theme().accent);
        load.onClick = [this] { loadSelected(); };
        fav.onClick = [this]
        {
            const int row = list.getSelectedRow();
            if (row >= 0 && row < (int) shown.size()) { proc.toggleFavourite (shown[(size_t) row].name); list.repaint(); }
        };
        close.onClick = [this] { setVisible (false); };
    }

    void open()
    {
        search.clear();
        refresh();
        setVisible (true);
        toFront (true);
        search.grabKeyboardFocus();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme().panel2);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        g.setColour (theme().accent2.withAlpha (0.7f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 10.0f, 2.0f);
        g.setColour (theme().text);
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText ("PRESETS", 20, 12, 200, 24, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20);
        r.removeFromTop (30);
        auto top = r.removeFromTop (28);
        category.setBounds (top.removeFromRight (160));
        top.removeFromRight (8);
        search.setBounds (top);
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (32);
        close.setBounds (bottom.removeFromRight (90));
        bottom.removeFromRight (8);
        fav.setBounds (bottom.removeFromRight (120));
        load.setBounds (bottom.removeFromLeft (120));
        r.removeFromBottom (8);
        list.setBounds (r);
    }

private:
    int getNumRows() override { return (int) shown.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto& e = shown[(size_t) row];
        if (selected) { g.setColour (theme().accent.withAlpha (0.35f)); g.fillRect (0, 0, w, h); }
        const bool isFav = proc.isFavourite (e.name), current = e.name == proc.getPresetName();
        g.setColour (isFav ? theme().warn : theme().track);
        g.fillEllipse (8.0f, h * 0.5f - 4.0f, 8.0f, 8.0f);
        g.setColour (current ? theme().accent2 : theme().text);
        g.setFont (juce::FontOptions (14.0f, current ? juce::Font::bold : juce::Font::plain));
        g.drawText (e.name, 24, 0, w - 180, h, juce::Justification::centredLeft);
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (e.category, w - 160, 0, 150, h, juce::Justification::centredRight);
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { loadSelected(); }
    void returnKeyPressed (int) override { loadSelected(); }

    void refresh()
    {
        shown.clear();
        const auto text = search.getText().trim();
        const auto cat = category.getText();
        for (const auto& e : proc.getPresetList())
        {
            if (text.isNotEmpty() && ! e.name.containsIgnoreCase (text) && ! e.category.containsIgnoreCase (text)) continue;
            if (cat == "Favourites" && ! proc.isFavourite (e.name)) continue;
            if (cat != "All" && cat != "Favourites" && e.category != cat) continue;
            shown.push_back (e);
        }
        list.updateContent();
        list.repaint();
        for (size_t i = 0; i < shown.size(); ++i)
            if (shown[i].name == proc.getPresetName()) list.selectRow ((int) i);
    }

    void loadSelected()
    {
        const int row = list.getSelectedRow();
        if (row < 0 || row >= (int) shown.size()) return;
        proc.applyPreset (shown[(size_t) row]);
        list.repaint();
    }

    VocalSlayerProcessor& proc;
    juce::TextEditor search;
    juce::ComboBox category;
    juce::ListBox list;
    juce::TextButton load { "LOAD" }, fav { "FAVOURITE" }, close { "CLOSE" };
    std::vector<VocalSlayerProcessor::PresetEntry> shown;
};
} // namespace vsui