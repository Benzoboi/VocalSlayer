#pragma once

#include "VocalUi.h"

// The PRO chain: module cards in signal order (drag to reorder, "+" between cards to insert, right-click
// for more) and the module browser.
namespace vsui
{
inline juce::Colour categoryColour (vs::Category c)
{
    switch (c)
    {
        case vs::Category::repair:    return juce::Colour (0xff2ec4b6);
        case vs::Category::pitch:     return juce::Colour (0xffa06cf0);
        case vs::Category::tone:      return juce::Colour (0xff4c8dff);
        case vs::Category::dynamics:  return juce::Colour (0xffff8c42);
        case vs::Category::character: return juce::Colour (0xfff15bb5);
        case vs::Category::movement:  return juce::Colour (0xffffc94a);
        case vs::Category::stereo:    return juce::Colour (0xff27c6f5);
        case vs::Category::space:     return juce::Colour (0xff7b7ff0);
        case vs::Category::output:    return juce::Colour (0xff4fd08a);
        default:                      return juce::Colours::grey;
    }
}

inline juce::Colour typeColour (vs::MType t) { return categoryColour (vs::typeInfo (t).category); }

// A small line icon per module type, drawn into `r`.
inline void drawModuleIcon (juce::Graphics& g, vs::MType t, juce::Rectangle<float> r, juce::Colour c)
{
    using vs::MType;
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    auto P = [&] (float fx, float fy) { return juce::Point<float> (x + fx * w, y + fy * h); };
    juce::Path p;
    auto line = [&] (std::initializer_list<juce::Point<float>> pts)
    {
        bool first = true;
        for (auto pt : pts) { if (first) p.startNewSubPath (pt); else p.lineTo (pt); first = false; }
    };
    auto wave = [&] (float y0, float amp, float cycles, float x0 = 0.05f, float x1 = 0.95f)
    {
        for (int i = 0; i <= 24; ++i)
        {
            const float fx = x0 + (x1 - x0) * (float) i / 24.0f;
            const auto pt = P (fx, y0 - amp * std::sin ((float) i / 24.0f * cycles * juce::MathConstants<float>::twoPi));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
    };
    switch (t)
    {
        case MType::cleanEq:    p.startNewSubPath (P (0.05f, 0.9f)); p.quadraticTo (P (0.2f, 0.35f), P (0.4f, 0.35f));
                                p.quadraticTo (P (0.55f, 0.35f), P (0.62f, 0.6f)); p.quadraticTo (P (0.7f, 0.35f), P (0.95f, 0.35f)); break;
        case MType::declick:    line ({ P (0.05f, 0.6f), P (0.4f, 0.6f), P (0.5f, 0.1f), P (0.58f, 0.9f), P (0.65f, 0.6f), P (0.95f, 0.6f) }); break;
        case MType::denoise:    wave (0.5f, 0.2f, 2.0f);
                                for (float fx : { 0.15f, 0.35f, 0.55f, 0.75f }) p.addEllipse (P (fx, 0.85f).x - 1.2f, P (fx, 0.85f).y - 1.2f, 2.4f, 2.4f); break;
        case MType::gate:       line ({ P (0.05f, 0.85f), P (0.3f, 0.85f), P (0.3f, 0.2f), P (0.7f, 0.2f), P (0.7f, 0.85f), P (0.95f, 0.85f) }); break;
        case MType::plosive:    p.addEllipse (P (0.25f, 0.25f).x, P (0.25f, 0.25f).y, w * 0.5f, h * 0.5f);
                                line ({ P (0.05f, 0.5f), P (0.18f, 0.5f) }); line ({ P (0.82f, 0.5f), P (0.95f, 0.5f) }); break;
        case MType::breath:     wave (0.3f, 0.08f, 1.5f); wave (0.55f, 0.08f, 1.5f, 0.15f, 0.95f); wave (0.8f, 0.08f, 1.5f, 0.25f, 0.95f); break;
        case MType::ride:       line ({ P (0.5f, 0.05f), P (0.5f, 0.95f) }); p.addRoundedRectangle (P (0.3f, 0.35f).x, P (0.3f, 0.35f).y, w * 0.4f, h * 0.2f, 1.5f); break;
        case MType::tune:       p.addEllipse (P (0.15f, 0.62f).x, P (0.15f, 0.62f).y, w * 0.32f, h * 0.26f);
                                line ({ P (0.47f, 0.75f), P (0.47f, 0.1f), P (0.8f, 0.25f) }); break;
        case MType::eq:         p.startNewSubPath (P (0.05f, 0.7f)); p.cubicTo (P (0.35f, 0.7f), P (0.38f, 0.15f), P (0.5f, 0.15f));
                                p.cubicTo (P (0.62f, 0.15f), P (0.65f, 0.7f), P (0.95f, 0.7f)); break;
        case MType::comp:       line ({ P (0.05f, 0.95f), P (0.5f, 0.45f), P (0.95f, 0.3f) }); line ({ P (0.05f, 0.1f), P (0.05f, 0.95f), P (0.95f, 0.95f) }); break;
        case MType::multiband:  for (float fx : { 0.12f, 0.42f, 0.72f }) p.addRoundedRectangle (P (fx, 0.3f).x, P (fx, 0.3f).y, w * 0.18f, h * 0.6f, 1.0f); break;
        case MType::deesser:    p.startNewSubPath (P (0.75f, 0.2f)); p.cubicTo (P (0.45f, 0.0f), P (0.1f, 0.3f), P (0.5f, 0.5f));
                                p.cubicTo (P (0.9f, 0.7f), P (0.55f, 1.0f), P (0.25f, 0.8f)); break;
        case MType::saturation: for (int i = 0; i <= 20; ++i)
                                {
                                    const float fx = (float) i / 20.0f;
                                    const auto pt = P (0.05f + 0.9f * fx, 0.5f - 0.4f * std::tanh (4.0f * (fx - 0.5f)));
                                    if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
                                } break;
        case MType::air:        line ({ P (0.5f, 0.05f), P (0.5f, 0.95f) }); line ({ P (0.05f, 0.5f), P (0.95f, 0.5f) });
                                line ({ P (0.22f, 0.22f), P (0.78f, 0.78f) }); line ({ P (0.78f, 0.22f), P (0.22f, 0.78f) }); break;
        case MType::modulation: wave (0.5f, 0.3f, 2.0f); break;
        case MType::doubler:    wave (0.38f, 0.18f, 1.5f); wave (0.62f, 0.18f, 1.5f, 0.1f, 1.0f); break;
        case MType::fan:        for (int k = 0; k < 3; ++k)
                                {
                                    juce::Path blade;
                                    blade.addEllipse (-w * 0.1f, -h * 0.45f, w * 0.2f, h * 0.45f);
                                    blade.applyTransform (juce::AffineTransform::rotation ((float) k * 2.094f).translated (P (0.5f, 0.5f)));
                                    p.addPath (blade);
                                } break;
        case MType::stutter:    for (float fx : { 0.1f, 0.3f, 0.5f, 0.7f, 0.9f }) line ({ P (fx, 0.2f), P (fx, 0.8f) }); break;
        case MType::filter:     p.startNewSubPath (P (0.05f, 0.4f)); p.lineTo (P (0.5f, 0.4f)); p.quadraticTo (P (0.62f, 0.2f), P (0.7f, 0.55f));
                                p.lineTo (P (0.9f, 0.95f)); break;
        case MType::imager:     p.addEllipse (P (0.05f, 0.25f).x, P (0.05f, 0.25f).y, w * 0.55f, h * 0.5f);
                                p.addEllipse (P (0.4f, 0.25f).x, P (0.4f, 0.25f).y, w * 0.55f, h * 0.5f); break;
        case MType::sit:        p.addEllipse (P (0.1f, 0.1f).x, P (0.1f, 0.1f).y, w * 0.8f, h * 0.8f);
                                p.addEllipse (P (0.35f, 0.35f).x, P (0.35f, 0.35f).y, w * 0.3f, h * 0.3f); break;
        case MType::delay:      for (int k = 0; k < 4; ++k) { const float fx = 0.1f + 0.24f * (float) k; line ({ P (fx, 0.95f), P (fx, 0.95f - 0.8f * std::pow (0.6f, (float) k)) }); } break;
        case MType::reverb:     p.startNewSubPath (P (0.05f, 0.95f)); p.lineTo (P (0.2f, 0.1f)); p.quadraticTo (P (0.4f, 0.8f), P (0.95f, 0.92f)); break;
        case MType::reverse:    p.startNewSubPath (P (0.05f, 0.92f)); p.quadraticTo (P (0.6f, 0.8f), P (0.8f, 0.1f)); p.lineTo (P (0.95f, 0.95f)); break;
        case MType::limiter:    line ({ P (0.05f, 0.25f), P (0.95f, 0.25f) }); wave (0.62f, 0.3f, 2.0f);
                                break;
        default: break;
    }
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The live second line of a chain card.
inline juce::String moduleSubtitle (const VocalSlayerProcessor& proc, vs::ModuleRef m)
{
    using namespace vs;
    auto v = [&proc] (int p) { return proc.getValue (p); };
    auto f = [&m] (int field) { return modParam (m, field); };
    auto choice = [&v] (int p) { const auto& c = paramTable()[(size_t) p].choices; return c[juce::jlimit (0, c.size() - 1, juce::roundToInt (v (p)))]; };
    auto pct = [&v] (int p) { return juce::String (juce::roundToInt (v (p))) + "%"; };
    auto hz = [] (float x) { return x >= 1000.0f ? juce::String (x / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (x)) + " Hz"; };
    switch (m.type)
    {
        case MType::cleanEq:  return "low cut " + hz (v (pHpf));
        case MType::declick:  return pct (pDeclick);
        case MType::denoise:  return "noise " + pct (pDenoise) + (v (pDeroom) > 0.5f ? ", room " + pct (pDeroom) : juce::String());
        case MType::gate:     return v (f (gThr)) <= -79.5f ? juce::String ("off") : juce::String (juce::roundToInt (v (f (gThr)))) + " dB";
        case MType::plosive:  return pct (f (plAmount)) + " below " + hz (v (f (plFreq)));
        case MType::breath:   return pct (pBreath);
        case MType::ride:     return pct (pRide);
        case MType::sit:      return pct (pSit) + (proc.engine.isBeatPresent() ? ", beat" : ", no beat");
        case MType::tune:
        {
            juce::String s = choice (pKey) + " " + choice (pScale).toLowerCase() + ", " + pct (pTune);
            if (v (pHarmony) > 0.5f) s << " + harmony";
            return s;
        }
        case MType::eq:
        {
            const int role = juce::roundToInt (v (roleParamOf (m)));
            int bands = 0;
            for (int b = 0; b < numEqBands; ++b) bands += v (eqParamOf (m.inst, b, eqOn)) > 0.5f ? 1 : 0;
            static const char* roles[] = { "", "AI clean-up", "AI tone", "AI" };
            const juce::String bandText = juce::String (bands) + (bands == 1 ? " band" : " bands");
            return role > 0 ? juce::String (roles[juce::jlimit (0, 3, role)]) + ", " + bandText : bandText;
        }
        case MType::comp:
        {
            const int role = juce::roundToInt (v (f (cRole)));
            static const char* roles[] = { "", "AI peak", "AI level", "AI target" };
            juce::String s = choice (f (cStyle)) + " " + juce::String (v (f (cRatio)), 1) + ":1";
            if (role == compAiTarget) s << ", target " << juce::roundToInt (v (f (cTarget))) << " dB";
            else if (role > 0) s << ", " << roles[role];
            return s;
        }
        case MType::multiband:  return v (f (mbOn)) > 0.5f ? hz (v (f (mbLowX))) + " / " + hz (v (f (mbHighX))) : juce::String ("bands off");
        case MType::deesser:    return hz (v (f (dsFreq))) + (juce::roundToInt (v (f (dsRole))) != 0 ? ", AI" : "");
        case MType::saturation: return choice (f (sMode)) + " " + pct (f (sAmount));
        case MType::air:        return choice (f (aMode)) + " " + pct (f (aAmount));
        case MType::modulation: return choice (f (mType)) + " " + pct (f (mAmount));
        case MType::doubler:    return pct (f (dAmount)) + (v (f (dMicroShift)) > 0.5f ? " + micro shift" : "");
        case MType::fan:        return pct (pFan);
        case MType::stutter:    return choice (pStutterRate) + " " + pct (pStutter);
        case MType::filter:     return choice (f (fType)) + " " + juce::String (juce::roundToInt (v (f (fAmount)))) + "%";
        case MType::imager:     return "width " + pct (f (iStereoize));
        case MType::delay:      return (v (f (dlSync)) > 0.5f ? choice (f (dlDivL)) : juce::String (juce::roundToInt (v (f (dlMsL)))) + " ms") + ", " + pct (f (dlLevel));
        case MType::reverb:     return choice (f (rvAlgo)) + " " + juce::String (v (f (rvDecay)), 1) + " s, " + pct (f (rvLevel));
        case MType::reverse:    return pct (pReverse);
        case MType::limiter:    return choice (pLimStyle) + ", " + juce::String (v (pLimCeiling), 1) + " dB";
        default:                return {};
    }
}

// --- The chain ---------------------------------------------------------------------------------------------
class ChainView : public juce::Component, public juce::TooltipClient
{
public:
    enum Special { none = 0, input, output };

    explicit ChainView (VocalSlayerProcessor& p) : proc (p) {}

    std::function<void (vs::ModuleRef)> onSelect;
    std::function<void (int)> onSpecial;                            // Special
    std::function<void (int insertIndex)> onAdd;                    // -1: where it usually goes
    std::function<void (vs::ModuleRef)> onContextMenu, onRename;
    std::function<void()> onChainMenu;

    vs::ModuleRef selected;
    int selectedSpecial = none;

    // Reads the chain and the module states; repaints when something changed.
    void refresh()
    {
        const auto chain = proc.getChain();
        std::vector<Card> next;
        for (const auto& m : chain)
        {
            Card c;
            c.m = m;
            c.name = proc.getModuleName (m);
            c.sub = moduleSubtitle (proc, m);
            c.on = proc.getValue (vs::onParamOf (m)) > 0.5f;
            c.mix = proc.getValue (vs::mixParamOf (m));
            c.ai = vs::isAiModule (m, proc.currentValues());
            c.locked = proc.isLocked (m);
            c.gr = proc.engine.getModuleGr (m.id());
            c.listen = juce::roundToInt (proc.getValue (vs::pListenModule)) == m.id();
            next.push_back (c);
        }
        const auto chainTitle = proc.getChainName();
        bool changed = next.size() != cards.size() || chainTitle != title || proc.isChainManual() != manual;
        for (size_t i = 0; ! changed && i < next.size(); ++i)
        {
            const auto& a = next[i];
            const auto& b = cards[i];
            changed = a.m != b.m || a.name != b.name || a.sub != b.sub || a.on != b.on || std::abs (a.mix - b.mix) > 0.4f || a.ai != b.ai
                   || a.locked != b.locked || std::abs (a.gr - b.gr) > 0.25f || a.listen != b.listen;
        }
        if (! changed) return;
        for (size_t i = 0; i < next.size() && i < cards.size(); ++i) next[i].r = cards[i].r;
        cards = std::move (next);
        title = chainTitle;
        manual = proc.isChainManual();
        layoutCards();
        repaint();
    }

    void resized() override { layoutCards(); }

    juce::String getTooltip() override
    {
        if (hoverGap >= 0) return "Insert a module here.";
        if (hoverCard >= 0 && hoverCard < (int) cards.size())
            return juce::String (vs::typeInfo (cards[(size_t) hoverCard].m.type).description)
                 + "  Drag to move; double-click to rename; right-click for more.";
        if (headerArea().contains (mousePos)) return "The chain: load a template or one of your chains, save this one, or start empty.";
        if (inArea().contains (mousePos)) return "The voice coming in: input level.";
        if (outArea().contains (mousePos)) return "The output: level, dry/wet and loudness target.";
        if (addArea().contains (mousePos)) return "Add a module (it goes where it usually sits in a vocal chain; drag it anywhere afterwards).";
        return {};
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = theme();
        g.setColour (t.panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

        // Header: the chain's name (menu) and "+".
        const auto head = headerArea().toFloat();
        g.setColour (t.dim);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("SIGNAL CHAIN", head.withTrimmedLeft (12.0f).withTrimmedTop (3.0f).removeFromTop (12.0f), juce::Justification::centredLeft);
        g.setColour (t.text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (title + juce::String (juce::CharPointer_UTF8 ("  \xe2\x96\xbe")), head.withTrimmedLeft (12.0f).withTrimmedTop (14.0f).withTrimmedRight (40.0f),
                    juce::Justification::centredLeft, true);
        const auto plus = plusButton().toFloat();
        g.setColour (t.accent);
        g.fillEllipse (plus);
        g.setColour (juce::Colours::white);
        g.drawLine (plus.getCentreX() - 6.0f, plus.getCentreY(), plus.getCentreX() + 6.0f, plus.getCentreY(), 2.2f);
        g.drawLine (plus.getCentreX(), plus.getCentreY() - 6.0f, plus.getCentreX(), plus.getCentreY() + 6.0f, 2.2f);

        // The flow line from VOICE IN to OUT.
        const float flowX = 25.0f;
        g.setColour (t.track);
        g.fillRect (flowX - 1.0f, (float) inArea().getBottom(), 2.0f, (float) (outArea().getY() - inArea().getBottom()));

        auto pill = [&] (juce::Rectangle<int> r, const juce::String& text, bool sel)
        {
            g.setColour (sel ? t.accent.withAlpha (0.35f) : t.panel2);
            g.fillRoundedRectangle (r.toFloat(), (float) r.getHeight() * 0.5f);
            g.setColour (sel ? t.accent : t.track);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), (float) r.getHeight() * 0.5f, 1.0f);
            g.setColour (t.text);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (text, r, juce::Justification::centred);
        };
        pill (inArea(), "VOICE IN", selectedSpecial == input);
        pill (outArea(), "OUT", selectedSpecial == output);

        // Cards.
        g.saveState();
        g.reduceClipRegion (cardsArea());
        for (int i = 0; i < (int) cards.size(); ++i)
            if (! (dragging && i == dragIndex)) paintCard (g, cards[(size_t) i], cards[(size_t) i].r.translated (0.0f, (float) -scroll), i == hoverCard);

        // "+ ADD MODULE" after the last card.
        const auto add = addArea().toFloat();
        g.setColour (hoverAdd ? t.accent.withAlpha (0.18f) : juce::Colours::transparentBlack);
        g.fillRoundedRectangle (add, 6.0f);
        g.setColour (hoverAdd ? t.accent : t.dim.withAlpha (0.7f));
        const float dashes[] = { 4.0f, 3.0f };
        juce::Path border;
        border.addRoundedRectangle (add.reduced (0.5f), 6.0f);
        juce::Path dashed;
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, border, dashes, 2);
        g.fillPath (dashed);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (cards.empty() ? "+ ADD YOUR FIRST MODULE" : "+ ADD MODULE", add, juce::Justification::centred);

        // Insert here: a "+" on the flow line between two cards.
        if (hoverGap >= 0 && ! dragging)
        {
            const float gy = gapY (hoverGap) - (float) scroll;
            g.setColour (t.accent);
            g.fillRoundedRectangle (flowX + 12.0f, gy - 1.0f, (float) getWidth() - flowX - 24.0f, 2.0f, 1.0f);
            g.fillEllipse (flowX - 8.0f, gy - 8.0f, 16.0f, 16.0f);
            g.setColour (juce::Colours::white);
            g.drawLine (flowX - 4.0f, gy, flowX + 4.0f, gy, 1.8f);
            g.drawLine (flowX, gy - 4.0f, flowX, gy + 4.0f, 1.8f);
        }

        // Dragging: the card follows the mouse, a line shows where it lands.
        if (dragging && dragIndex >= 0 && dragIndex < (int) cards.size())
        {
            const float ly = gapY (dropIndex > dragIndex ? dropIndex + 1 : dropIndex) - (float) scroll;
            g.setColour (t.accent);
            g.fillRoundedRectangle (flowX - 6.0f, ly - 1.5f, (float) getWidth() - flowX - 6.0f, 3.0f, 1.5f);
            auto r = cards[(size_t) dragIndex].r;
            r.setY ((float) dragY - r.getHeight() * 0.5f);
            g.setOpacity (0.92f);
            paintCard (g, cards[(size_t) dragIndex], r, true);
        }
        g.restoreState();

        if (maxScroll() > 0)   // scroll hint
        {
            const auto area = cardsArea().toFloat();
            const float frac = (float) scroll / (float) maxScroll(), barH = area.getHeight() * area.getHeight() / (area.getHeight() + (float) maxScroll());
            g.setColour (t.track);
            g.fillRoundedRectangle ((float) getWidth() - 5.0f, area.getY() + frac * (area.getHeight() - barH), 3.0f, barH, 1.5f);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { updateHover (e.getPosition()); }
    void mouseExit (const juce::MouseEvent&) override { hoverCard = hoverGap = -1; hoverAdd = false; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pos = e.getPosition();
        pressIndex = -1;
        dragging = false;
        if (headerArea().contains (pos))
        {
            if (plusButton().contains (pos)) { if (onAdd) onAdd (-1); }
            else if (onChainMenu) onChainMenu();
            return;
        }
        if (inArea().contains (pos)) { select ({}, input); return; }
        if (outArea().contains (pos)) { select ({}, output); return; }
        if (hoverGap >= 0) { if (onAdd) onAdd (hoverGap); return; }
        if (addArea().contains (pos)) { if (onAdd) onAdd (-1); return; }
        const int i = cardAt (pos);
        if (i < 0) return;
        const auto& c = cards[(size_t) i];
        if (e.mods.isPopupMenu())
        {
            select (c.m, none);
            if (onContextMenu) onContextMenu (c.m);
            return;
        }
        if (powerArea (c.r.translated (0.0f, (float) -scroll)).contains (pos.toFloat()))
        {
            const int on = vs::onParamOf (c.m);
            proc.undoManager.beginNewTransaction ("Switch " + c.name);
            proc.setValue (on, proc.getValue (on) > 0.5f ? 0.0f : 1.0f);
            refresh();
            return;
        }
        pressIndex = i;
        select (c.m, none);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressIndex < 0 || e.mods.isPopupMenu()) return;
        if (! dragging && e.getDistanceFromDragStart() < 5) return;
        dragging = true;
        dragIndex = pressIndex;
        dragY = e.getPosition().y;
        // Drag near the top / bottom edge: scroll.
        const auto area = cardsArea();
        if (dragY < area.getY() + 12) scroll = juce::jmax (0, scroll - 6);
        if (dragY > area.getBottom() - 12) scroll = juce::jmin (maxScroll(), scroll + 6);
        dropIndex = juce::jlimit (0, (int) cards.size() - 1, indexAtY ((float) dragY + (float) scroll));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging && dragIndex >= 0 && dropIndex >= 0 && dropIndex != dragIndex)
            proc.moveModule (cards[(size_t) dragIndex].m, dropIndex);
        dragging = false;
        dragIndex = dropIndex = pressIndex = -1;
        refresh();
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = cardAt (e.getPosition());
        if (i >= 0 && onRename) onRename (cards[(size_t) i].m);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        scroll = juce::jlimit (0, maxScroll(), scroll - juce::roundToInt (w.deltaY * 120.0f));
        repaint();
    }

    void scrollTo (vs::ModuleRef m)
    {
        for (const auto& c : cards)
            if (c.m == m)
            {
                const auto area = cardsArea();
                if (c.r.getY() - (float) scroll < (float) area.getY()) scroll = juce::roundToInt (c.r.getY()) - area.getY();
                if (c.r.getBottom() - (float) scroll > (float) area.getBottom()) scroll = juce::roundToInt (c.r.getBottom()) - area.getBottom();
                scroll = juce::jlimit (0, maxScroll(), scroll);
            }
        repaint();
    }

private:
    struct Card
    {
        vs::ModuleRef m;
        juce::String name, sub;
        bool on = true, ai = false, locked = false, listen = false;
        float mix = 100.0f, gr = 0.0f;
        juce::Rectangle<float> r;
    };

    juce::Rectangle<int> headerArea() const { return { 0, 0, getWidth(), 34 }; }
    juce::Rectangle<int> plusButton() const { return { getWidth() - 36, 5, 26, 26 }; }
    juce::Rectangle<int> inArea() const { return { 12, 38, 90, 18 }; }
    juce::Rectangle<int> outArea() const { return { 12, getHeight() - 24, 90, 18 }; }
    juce::Rectangle<int> cardsArea() const { return { 0, 60, getWidth(), getHeight() - 60 - 28 }; }
    // Right after the last card (it scrolls with the cards).
    juce::Rectangle<int> addArea() const
    {
        const float bottom = cards.empty() ? (float) cardsArea().getY() + 4.0f : cards.back().r.getBottom() + gap + 1.0f;
        return { 40, juce::roundToInt (bottom) - scroll, getWidth() - 52, 28 };
    }
    static juce::Rectangle<float> powerArea (juce::Rectangle<float> card) { return { card.getRight() - 26.0f, card.getCentreY() - 9.0f, 18.0f, 18.0f }; }

    int maxScroll() const
    {
        if (cards.empty()) return 0;
        return juce::jmax (0, juce::roundToInt (cards.back().r.getBottom() + gap + 32.0f) - cardsArea().getBottom());
    }

    void layoutCards()
    {
        const auto area = cardsArea();
        const int n = (int) cards.size();
        const float room = (float) area.getHeight() - 36.0f;
        cardH = n > 0 ? juce::jlimit (36.0f, 46.0f, room / (float) n - gap) : 46.0f;
        float y = (float) area.getY() + 2.0f;
        for (auto& c : cards)
        {
            c.r = { 40.0f, y, (float) getWidth() - 52.0f, cardH };
            y += cardH + gap;
        }
        scroll = juce::jlimit (0, maxScroll(), scroll);
    }

    float gapY (int index) const
    {
        if (cards.empty()) return (float) cardsArea().getY();
        if (index <= 0) return cards.front().r.getY() - gap * 0.5f;
        if (index >= (int) cards.size()) return cards.back().r.getBottom() + gap * 0.5f;
        return cards[(size_t) index].r.getY() - gap * 0.5f;
    }

    int indexAtY (float y) const
    {
        for (int i = 0; i < (int) cards.size(); ++i)
            if (y < cards[(size_t) i].r.getBottom() + gap * 0.5f) return i;
        return (int) cards.size() - 1;
    }

    int cardAt (juce::Point<int> p) const
    {
        if (! cardsArea().contains (p)) return -1;
        for (int i = 0; i < (int) cards.size(); ++i)
            if (cards[(size_t) i].r.translated (0.0f, (float) -scroll).expanded (0.0f, gap * 0.5f).withTrimmedLeft (-28.0f).contains (p.toFloat())) return i;
        return -1;
    }

    void updateHover (juce::Point<int> p)
    {
        mousePos = p;
        int gapIndex = -1;
        if (cardsArea().contains (p) && p.x < 40 && ! cards.empty())   // on the flow line: insert between cards
            for (int i = 0; i <= (int) cards.size(); ++i)
                if (std::abs ((float) p.y - (gapY (i) - (float) scroll)) < gap * 0.5f + 5.0f) gapIndex = i;
        const int card = gapIndex < 0 ? cardAt (p) : -1;
        const bool add = addArea().contains (p);
        if (gapIndex != hoverGap || card != hoverCard || add != hoverAdd)
        {
            hoverGap = gapIndex;
            hoverCard = card;
            hoverAdd = add;
            setMouseCursor (card >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void select (vs::ModuleRef m, int special)
    {
        selected = m;
        selectedSpecial = special;
        repaint();
        if (special != none) { if (onSpecial) onSpecial (special); }
        else if (onSelect) onSelect (m);
    }

    void paintCard (juce::Graphics& g, const Card& c, juce::Rectangle<float> r, bool hover) const
    {
        const auto& t = theme();
        const bool sel = selectedSpecial == none && c.m == selected;
        const auto colour = typeColour (c.m.type);
        const float alpha = c.on ? 1.0f : 0.45f;

        // Where the card joins the flow line.
        g.setColour (colour.withAlpha (alpha));
        g.fillEllipse (25.0f - 4.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.fillRect (29.0f, r.getCentreY() - 0.75f, r.getX() - 29.0f, 1.5f);

        g.setColour ((sel ? t.panel2.brighter (0.12f) : hover ? t.panel2.brighter (0.05f) : t.panel2).withAlpha (alpha * 0.6f + 0.4f));
        g.fillRoundedRectangle (r, 6.0f);
        if (sel)
        {
            g.setColour (t.accent);
            g.drawRoundedRectangle (r.reduced (0.75f), 6.0f, 1.5f);
        }
        g.setColour (colour.withAlpha (alpha));
        g.fillRoundedRectangle (r.withWidth (4.0f), 2.0f);

        const bool compact = r.getHeight() < 34.0f;
        drawModuleIcon (g, c.m.type, { r.getX() + 11.0f, r.getCentreY() - 8.0f, 16.0f, 16.0f }, colour.withAlpha (alpha));
        auto text = r.withTrimmedLeft (34.0f).withTrimmedRight (32.0f);
        // Badges on the right of the name: MIX below 100 %, AI, lock, listening.
        juce::StringArray badges;
        if (c.mix < 99.5f) badges.add (juce::String (juce::roundToInt (c.mix)) + "%");
        if (c.ai) badges.add ("AI");
        if (c.listen) badges.add ("LISTEN");
        float bx = text.getRight();
        for (int i = badges.size(); --i >= 0;)
        {
            const float bw = (float) badges[i].length() * 6.0f + 8.0f;
            bx -= bw + 3.0f;
            const juce::Rectangle<float> br (bx, r.getY() + (compact ? r.getHeight() * 0.5f - 7.0f : 5.0f), bw, 14.0f);
            g.setColour ((badges[i] == "AI" ? t.accent2 : badges[i] == "LISTEN" ? t.warn : t.track).withAlpha (alpha));
            g.fillRoundedRectangle (br, 3.0f);
            g.setColour (juce::Colours::white.withAlpha (alpha));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (badges[i], br, juce::Justification::centred);
        }
        g.setColour (t.text.withAlpha (alpha));
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        const auto nameArea = compact ? text.withRight (bx - 2.0f) : text.withHeight (r.getHeight() * 0.54f).withRight (bx - 2.0f).withTrimmedTop (2.0f);
        g.drawText (c.name + (c.locked ? juce::String (juce::CharPointer_UTF8 (" \xf0\x9f\x94\x92")) : juce::String()), nameArea,
                    compact ? juce::Justification::centredLeft : juce::Justification::bottomLeft, true);
        if (! compact)
        {
            g.setColour (t.dim.withAlpha (alpha));
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (c.sub, text.withTrimmedTop (r.getHeight() * 0.54f), juce::Justification::topLeft, true);
        }

        // Gain reduction: a thin bar along the bottom.
        if (c.on && c.gr > 0.1f)
        {
            const float frac = juce::jlimit (0.0f, 1.0f, c.gr / 12.0f);
            g.setColour (t.warn.withAlpha (0.85f));
            g.fillRoundedRectangle (r.getX() + 6.0f, r.getBottom() - 3.0f, (r.getWidth() - 12.0f) * frac, 2.0f, 1.0f);
        }

        // Power.
        const auto pw = powerArea (r);
        g.setColour (c.on ? t.good : t.track);
        g.drawEllipse (pw.reduced (2.0f), 1.6f);
        g.drawLine (pw.getCentreX(), pw.getY() + 1.0f, pw.getCentreX(), pw.getCentreY(), 1.6f);
    }

    VocalSlayerProcessor& proc;
    std::vector<Card> cards;
    juce::String title;
    bool manual = false;
    float cardH = 44.0f, gap = 3.0f;
    int scroll = 0;
    int hoverCard = -1, hoverGap = -1, pressIndex = -1, dragIndex = -1, dropIndex = -1, dragY = 0;
    bool hoverAdd = false, dragging = false;
    juce::Point<int> mousePos;
};

// --- The module browser -------------------------------------------------------------------------------------
class ModuleBrowser : public juce::Component, public juce::TooltipClient
{
public:
    explicit ModuleBrowser (VocalSlayerProcessor& p) : proc (p) {}

    std::function<void (vs::MType, int insertIndex)> onPick;
    std::function<void()> onClose;

    void open (int index)
    {
        insertIndex = index;
        layoutTiles();
        setVisible (true);
        toFront (false);
        repaint();
    }

    juce::String getTooltip() override
    {
        for (const auto& t : tiles)
            if (t.r.contains (mousePos.toFloat())) return vs::typeInfo (t.type).description;
        return {};
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = theme();
        g.fillAll (juce::Colours::black.withAlpha (0.5f));
        g.setOrigin (panelArea().getPosition());
        const auto b = panelArea().withPosition (0, 0).toFloat();
        g.setColour (t.panel2);
        g.fillRoundedRectangle (b.reduced (1.0f), 12.0f);
        g.setColour (t.accent.withAlpha (0.7f));
        g.drawRoundedRectangle (b.reduced (1.5f), 12.0f, 1.5f);
        g.setColour (t.text);
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText (insertIndex < 0 ? "ADD A MODULE" : "INSERT A MODULE", 24, 16, 400, 26, juce::Justification::centredLeft);
        g.setColour (t.dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (insertIndex < 0 ? "It goes where it usually sits in a vocal chain. Drag it anywhere afterwards."
                                    : "It goes where you clicked. Drag it anywhere afterwards.",
                    24, 42, (int) b.getWidth() - 100, 18, juce::Justification::centredLeft);
        // Close.
        const auto x = closeArea().toFloat();
        g.setColour (hoverClose ? t.accent : t.dim);
        g.drawLine (x.getX() + 6.0f, x.getY() + 6.0f, x.getRight() - 6.0f, x.getBottom() - 6.0f, 2.0f);
        g.drawLine (x.getRight() - 6.0f, x.getY() + 6.0f, x.getX() + 6.0f, x.getBottom() - 6.0f, 2.0f);

        for (const auto& h : headers)
        {
            g.setColour (categoryColour (h.cat));
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (vs::categoryName (h.cat), h.r, juce::Justification::centredLeft);
        }
        const auto chain = proc.getChain();
        for (const auto& tile : tiles)
        {
            const int used = chain.countOf (tile.type), max = vs::maxInstancesOf (tile.type);
            const bool enabled = used < max && chain.size < vs::numChainSlots;
            const bool hover = enabled && tile.r.contains (mousePos.toFloat());
            const auto colour = typeColour (tile.type);
            g.setColour (hover ? t.panel.brighter (0.1f) : t.panel);
            g.fillRoundedRectangle (tile.r, 6.0f);
            if (hover)
            {
                g.setColour (colour);
                g.drawRoundedRectangle (tile.r.reduced (0.75f), 6.0f, 1.5f);
            }
            const float a = enabled ? 1.0f : 0.35f;
            drawModuleIcon (g, tile.type, { tile.r.getX() + 10.0f, tile.r.getCentreY() - 9.0f, 18.0f, 18.0f }, colour.withAlpha (a));
            g.setColour (t.text.withAlpha (a));
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (vs::typeInfo (tile.type).name, tile.r.withTrimmedLeft (36.0f).withTrimmedTop (4.0f).withHeight (tile.r.getHeight() * 0.5f - 2.0f),
                        juce::Justification::bottomLeft, true);
            g.setColour (t.dim.withAlpha (a));
            g.setFont (juce::FontOptions (10.0f));
            juce::String info = used == 0 ? juce::String (shortText (tile.type))
                              : used >= max ? "all " + juce::String (max) + " in the chain"
                                            : juce::String (used) + " in the chain, " + juce::String (max - used) + " more possible";
            g.drawText (info, tile.r.withTrimmedLeft (36.0f).withTrimmedRight (6.0f).withTrimmedTop (tile.r.getHeight() * 0.5f + 1.0f),
                        juce::Justification::topLeft, true);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        mousePos = e.getPosition() - panelArea().getPosition();
        hoverClose = closeArea().contains (mousePos);
        repaint();
    }
    void mouseExit (const juce::MouseEvent&) override { mousePos = { -1, -1 }; hoverClose = false; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pos = e.getPosition() - panelArea().getPosition();
        if (closeArea().contains (pos) || ! panelArea().contains (e.getPosition())) { if (onClose) onClose(); return; }   // outside: close
        const auto chain = proc.getChain();
        for (const auto& tile : tiles)
            if (tile.r.contains (pos.toFloat()))
            {
                if (chain.countOf (tile.type) >= vs::maxInstancesOf (tile.type)) return;
                if (onPick) onPick (tile.type, insertIndex);
                return;
            }
    }

    int insertIndex = -1;

private:
    struct Tile { vs::MType type; juce::Rectangle<float> r; };
    struct Header { vs::Category cat; juce::Rectangle<float> r; };

    juce::Rectangle<int> panelArea() const { return getLocalBounds().withSizeKeepingCentre (800, 500).withY (juce::jmax (0, (getHeight() - 500) / 2 - 20)); }
    juce::Rectangle<int> closeArea() const { return { panelArea().getWidth() - 44, 14, 28, 28 }; }

    static const char* shortText (vs::MType t)
    {
        using vs::MType;
        switch (t)
        {
            case MType::cleanEq:    return "low cut + the AI's clean-up";
            case MType::declick:    return "mouth clicks";
            case MType::denoise:    return "noise, room, harsh peaks";
            case MType::gate:       return "quiet between phrases";
            case MType::plosive:    return "P and B pops";
            case MType::breath:     return "softer breaths";
            case MType::ride:       return "automatic fader ride";
            case MType::tune:       return "tuning, pitch, harmonies";
            case MType::eq:         return "8-band dynamic EQ";
            case MType::comp:       return "Clean, FET, Opto, Vari-Mu";
            case MType::multiband:  return "3-band compressor";
            case MType::deesser:    return "harsh S sounds";
            case MType::saturation: return "tape, tube, drive, fuzz";
            case MType::air:        return "exciter, shine on top";
            case MType::modulation: return "chorus, flanger, phaser";
            case MType::doubler:    return "double-tracked width";
            case MType::fan:        return "singing into a fan";
            case MType::stutter:    return "beat-synced repeats";
            case MType::filter:     return "sweeps and telephone";
            case MType::imager:     return "stereo width, mono bass";
            case MType::sit:        return "sits on the beat";
            case MType::delay:      return "tempo echoes";
            case MType::reverb:     return "plate, room, hall ...";
            case MType::reverse:    return "reverse swell";
            case MType::limiter:    return "true-peak ceiling";
            default:                return "";
        }
    }

    void layoutTiles()
    {
        tiles.clear();
        headers.clear();
        constexpr int columns = 4;
        const float margin = 20.0f, top = 72.0f, colW = ((float) panelArea().getWidth() - 2.0f * margin - (columns - 1) * 12.0f) / columns;
        constexpr float tileH = 42.0f, headH = 18.0f, spacing = 6.0f;
        std::array<float, columns> y {};
        y.fill (top);
        for (int c = 0; c < (int) vs::Category::count; ++c)
        {
            std::vector<vs::MType> types;
            for (int t = 1; t < vs::numMTypes; ++t)
                if ((int) vs::typeInfo ((vs::MType) t).category == c) types.push_back ((vs::MType) t);
            if (types.empty()) continue;
            const int col = (int) (std::min_element (y.begin(), y.end()) - y.begin());
            const float x = margin + (float) col * (colW + 12.0f);
            headers.push_back ({ (vs::Category) c, { x + 2.0f, y[(size_t) col], colW, headH } });
            y[(size_t) col] += headH + 2.0f;
            for (auto t : types)
            {
                tiles.push_back ({ t, { x, y[(size_t) col], colW, tileH } });
                y[(size_t) col] += tileH + spacing;
            }
            y[(size_t) col] += 8.0f;
        }
    }

    VocalSlayerProcessor& proc;
    std::vector<Tile> tiles;
    std::vector<Header> headers;
    juce::Point<int> mousePos { -1, -1 };
    bool hoverClose = false;
};
} // namespace vsui
