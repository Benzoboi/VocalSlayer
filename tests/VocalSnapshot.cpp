// Renders every view of the VocalSlayer AI editor to PNG for layout checks.
// Usage: VocalSlayerSnapshot <output folder>

#include "VocalProcessor.h"
#include "VocalEditor.h"
#include <random>

int main (int argc, char* argv[])
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);   // everything is printed even if a view crashes
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();

    VocalSlayerProcessor proc;
    proc.prepareToPlay (48000.0, 256);
    std::unique_ptr<VocalSlayerEditor> editor (dynamic_cast<VocalSlayerEditor*> (proc.createEditor()));
    editor->setSize (VocalSlayerEditor::baseWidth, VocalSlayerEditor::baseHeight);

    auto save = [&] (const juce::String& name)
    {
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        const auto file = out.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (image, stream);
        std::printf ("%s\n", file.getFullPathName().toRawUTF8());
    };

    // The tour is hidden without marking it as seen, so the real first run still shows it.
    editor->setProMode (false);
    for (int t = 0; t < 3; ++t) { editor->showTour (t, false); save ("tour_" + juce::String (t)); }
    editor->showTour (-1, false);

    for (int p = 0; p < 3; ++p) { editor->showSimplePage (p); save ("simple_" + juce::String (p)); }
    editor->showSimplePage (0);
    editor->showAssistant (true);
    save ("assistant");
    editor->showAssistant (false);
    editor->showPresetBrowser (true);
    save ("presets");
    editor->showPresetBrowser (false);

    editor->setProMode (true);
    // The standard chain, then one module of every type: every page.
    editor->showModule (proc.getChain()[0]);
    save ("pro_standard");
    {
        const auto standard = proc.getChain();
        vs::Chain every;
        for (int t = 1; t < vs::numMTypes; ++t) every.add ({ (vs::MType) t, 0 });
        proc.setChain (every, true);
        editor->showModule ({});   // refreshes the chain
        for (const auto& m : every)
        {
            editor->showModule (m);
            save ("pro_" + juce::String (vs::typeInfo (m.type).key));
        }
        editor->showModuleBrowser (true);
        save ("pro_browser");
        editor->showModuleBrowser (false);
        editor->showSpecialPage (vsui::ChainView::output);
        save ("pro_out");
        proc.setChain ({}, true);
        editor->showModule ({});
        save ("pro_empty");
        proc.setChain (standard, false);
        editor->showModule (standard[0]);
    }
    editor->showPresetBrowser (true);
    save ("pro_presets");
    editor->showPresetBrowser (false);
    editor->setProMode (false);
    editor.reset();

    // AUTO buttons (need the processor, so they are checked here and not in VocalSlayerTest).
    int failures = 0;
    auto expect = [&] (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what); if (! ok) ++failures; };
    std::printf ("\nAUTO per module\n");
    proc.setValue (vs::pLimStyle, 3.0f);
    proc.setValue (vs::pLimAutoRelease, 0.0f);
    proc.setValue (vs::pImgLowWidth, 200.0f);
    for (auto t : { vs::MType::cleanEq, vs::MType::tune, vs::MType::eq, vs::MType::deesser, vs::MType::comp,
                    vs::MType::imager, vs::MType::delay, vs::MType::reverb, vs::MType::limiter })
        proc.autoModule ({ t, 0 });
    expect (proc.getValue (vs::pLimStyle) < 0.5f && proc.getValue (vs::pLimAutoRelease) > 0.5f && proc.getValue (vs::pLimTruePeak) > 0.5f,
            "OUTPUT: limiter back to Modern, auto release, true peak");
    expect (std::abs (proc.getValue (vs::pLimCeiling) + 1.0f) < 0.01f, "OUTPUT: ceiling -1 dB");
    expect (proc.getValue (vs::pImgLowWidth) < 1.0f && proc.getValue (vs::pImgHighWidth) > 100.0f, "IMAGER: mono lows, wide highs");
    expect (proc.getValue (vs::pDelaySync) > 0.5f && proc.getValue (vs::pRevDuck) > 10.0f, "DELAY / REVERB: synced and ducked");
    for (size_t i = 0; i < vs::paramTable().size(); ++i)
    {
        const auto& info = vs::paramTable()[i];
        const float v = proc.getValue ((int) i);
        if (! std::isfinite (v) || v < info.min - 1.0e-3f || v > info.max + 1.0e-3f)
        {
            std::printf ("  out of range: %s = %f\n", info.id.toRawUTF8(), v);
            ++failures;
        }
    }
    // --- The chain: add, remove, move, duplicate, rename, templates, old projects ---
    std::printf ("\nChain\n");
    {
        using namespace vs;
        auto shot = [&] (const juce::String& name, ModuleRef module)
        {
            std::unique_ptr<VocalSlayerEditor> ed (dynamic_cast<VocalSlayerEditor*> (proc.createEditor()));
            ed->setSize (VocalSlayerEditor::baseWidth, VocalSlayerEditor::baseHeight);
            ed->showTour (-1, false);
            ed->setProMode (true);
            ed->showModule (module);
            const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
            const auto file = out.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            std::printf ("%s\n", file.getFullPathName().toRawUTF8());
        };
        auto flush = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (800); };   // parameters reach the undo history on a timer
        const auto standard = standardChain();
        expect (proc.getChain() == standard && proc.getChainName() == "Standard", "a new plugin runs the standard chain");

        // A third compressor: the next free instance, after the last compressor, as an AI Target compressor.
        const auto comp3 = proc.addModule (MType::comp);
        auto c = proc.getChain();
        expect (comp3 == ModuleRef { MType::comp, 2 } && c.indexOf (comp3) == c.indexOf ({ MType::comp, 1 }) + 1
                    && juce::roundToInt (proc.getValue (roleParamOf (comp3))) == compAiTarget && proc.isChainManual(),
                "+ adds the next compressor right after the others, fitted by the AI to its target");
        expect (proc.getModuleName (comp3) == "COMPRESSOR 3", "modules are named by their order: COMPRESSOR 3");

        // As many EQs as there are (8), then no more.
        for (int k = 0; k < 7; ++k) proc.addModule (MType::eq);
        const auto ninth = proc.addModule (MType::eq);
        expect (proc.getChain().countOf (MType::eq) == 8 && ! ninth.valid() && ! proc.canAdd (MType::eq), "up to 8 EQs, then the type is full");
        shot ("pro_chain_many", ModuleRef { MType::eq, 5 });

        // Remove, undo, move, duplicate, rename.
        flush();
        proc.removeModule (comp3);
        expect (! proc.getChain().contains (comp3), "a module can be removed");
        flush();
        proc.undoManager.undo();
        flush();
        expect (proc.getChain().contains (comp3), "removing can be undone");
        proc.moveModule (comp3, 0);
        expect (proc.getChain()[0] == comp3, "a module can be moved anywhere (a compressor first)");
        proc.setValue (modParam (comp3, cThr), -33.0f);
        const auto copy = proc.duplicateModule (comp3);
        expect (copy.valid() && std::abs (proc.getValue (modParam (copy, cThr)) + 33.0f) < 0.01f && proc.getChain().indexOf (copy) == 1,
                "duplicate: a copy with the same settings right after it");
        proc.renameModule (copy, "Parallel Smash");
        expect (proc.getModuleName (copy) == "PARALLEL SMASH", "a module can be renamed");

        // BASIC knobs bring their module.
        proc.setChain (standard, false);
        proc.ensureModule (MType::delay);
        c = proc.getChain();
        expect (c.contains ({ MType::delay, 0 }) && c.indexOf ({ MType::delay, 0 }) < c.indexOf ({ MType::reverb, 0 }),
                "the ECHO knob adds a delay where it belongs (before the reverb)");

        // Templates, and a chain of your own.
        const auto chains = proc.getChainList();
        auto find = [&chains] (const juce::String& name)
        {
            for (const auto& e : chains) if (e.name == name) return e;
            return VocalSlayerProcessor::ChainEntry {};
        };
        proc.applyChain (find ("Producer Chain"));
        expect (proc.getChain().size == 16 && proc.getChain().countOf (MType::eq) == 4 && proc.getChain().countOf (MType::reverb) == 2
                    && proc.getChainName() == "Producer Chain",
                "Producer Chain: 4 EQs, multiband, saturation, air, 2 reverbs ...");
        shot ("pro_chain_producer", ModuleRef { MType::eq, 2 });
        proc.applyChain (find ("Empty"));
        expect (proc.getChain().size == 0 && proc.getChainName() == "Empty", "start empty: no modules at all");
        shot ("pro_chain_empty", {});
        proc.addModule (MType::comp);
        proc.addModule (MType::eq);
        proc.moveModule ({ MType::eq, 0 }, 0);
        proc.setValue (modParam ({ MType::comp, 0 }, cRatio), 7.5f);
        juce::String error;
        const juce::String testName = "VS Snapshot Test Chain";
        const bool saved = proc.saveChain (testName, error);
        proc.applyChain (find ("Standard"));
        bool loaded = false;
        for (const auto& e : proc.getChainList())
            if (! e.factory && e.name == testName) { proc.applyChain (e); loaded = true; }
        c = proc.getChain();
        expect (saved && loaded && c.size == 2 && c[0] == ModuleRef { MType::eq, 0 } && std::abs (proc.getValue (pC1Ratio) - 7.5f) < 0.01f,
                "a saved chain comes back with its modules, order and settings");
        userChainFolder().getChildFile (juce::File::createLegalFileName (testName) + ".vschain").deleteFile();

        // A preset keeps the singer's modules (repair) and brings its own chain.
        proc.applyChain (find ("Standard"));
        proc.addModule (MType::denoise);
        for (const auto& e : proc.getPresetList()) if (e.name == "Trap Lead (Hard Tune)") proc.applyPreset (e);
        c = proc.getChain();
        expect (c.contains ({ MType::denoise, 0 }) && c.contains ({ MType::comp, 2 }) && c.contains ({ MType::eq, 1 }),
                "a preset brings its chain (New York compressor, tone EQ) and keeps your Denoise");
        for (const auto& e : proc.getPresetList()) if (e.name == "Default") proc.applyPreset (e);

        // Projects from 3.2 and 3.3.
        auto oldProject = [&] (std::initializer_list<std::pair<const char*, double>> params)
        {
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            for (int i = xml->getNumChildElements(); --i >= 0;)
                if (auto* e = xml->getChildElement (i); e->hasTagName ("PARAM"))
                {
                    const auto id = e->getStringAttribute ("id");
                    bool replaced = id.startsWith ("chain");
                    for (const auto& [pid, value] : params) replaced |= id == pid;
                    if (replaced) xml->removeChildElement (e, true);
                }
            for (const auto& [id, value] : params)
            {
                auto* e = xml->createNewChildElement ("PARAM");
                e->setAttribute ("id", id);
                e->setAttribute ("value", value);
            }
            juce::MemoryBlock oldState;
            juce::AudioProcessor::copyXmlToBinary (*xml, oldState);
            auto migrated = std::make_unique<VocalSlayerProcessor>();
            migrated->setStateInformation (oldState.getData(), (int) oldState.getSize());
            return migrated->getChain();
        };
        const auto v32 = oldProject ({ { "chainOrder", 2.0 }, { "grit", 20.0 } });   // EQ > Comp > De-Ess > Grit
        expect (v32.indexOf ({ MType::eq, 0 }) < v32.indexOf ({ MType::comp, 0 }) && v32.indexOf ({ MType::comp, 1 }) < v32.indexOf ({ MType::deesser, 0 })
                    && v32.indexOf ({ MType::deesser, 0 }) < v32.indexOf ({ MType::saturation, 0 }),
                "a 3.2 project keeps its chain order");
        const auto v33 = oldProject ({ { "slot1", 1 }, { "slot2", 8 }, { "slot3", 7 }, { "slot4", 5 }, { "compAThr", -31 } });   // EQ, Comp A, Dynamics, De-Ess
        expect (v33.indexOf ({ MType::comp, 2 }) == v33.indexOf ({ MType::eq, 0 }) + 1 && v33.indexOf ({ MType::deesser, 0 }) > v33.indexOf ({ MType::comp, 0 }),
                "a 3.3 project keeps its rack (Comp A becomes Compressor 3)");
        proc.applyChain (find ("Standard"));
    }

    // --- The AI in the real processor: take -> background fit -> report -> saved -> refit for a new style ---
    std::printf ("\nAI in the plugin\n");
    {
        // A simple singer: formant-filtered saw notes with S sounds and short pauses.
        std::vector<float> voice;
        {
            std::mt19937 rng (7);
            std::normal_distribution<float> g (0.0f, 1.0f);
            gs::Biquad f1, f2, sib;
            f1.setPeak (48000.0, 700.0, 5.0, 12.0);
            f2.setPeak (48000.0, 2400.0, 6.0, 9.0);
            sib.setBandPass (48000.0, 7000.0, 1.5);
            double phase = 0.0;
            const int notes[] = { 57, 60, 62, 64, 65, 64, 62, 60 };
            for (int rep = 0; rep < 6; ++rep)
                for (int n = 0; n < 8; ++n)
                {
                    if (n % 3 == 1) for (int i = 0; i < 4800; ++i) voice.push_back (0.05f * sib.process (g (rng)));
                    const double hz = 440.0 * std::pow (2.0, (notes[n] - 69) / 12.0);
                    for (int i = 0; i < 24000; ++i)
                    {
                        phase += hz / 48000.0;
                        const float saw = (float) (2.0 * (phase - std::floor (phase)) - 1.0);
                        const float env = std::min (1.0f, i / 1440.0f) * std::min (1.0f, (24000 - i) / 2400.0f);
                        voice.push_back (0.06f * env * f2.process (f1.process (saw)));
                    }
                    for (int i = 0; i < 4800; ++i) voice.push_back (0.0003f * g (rng));
                }
        }
        auto waitForAi = [] (VocalSlayerProcessor& p)
        {
            for (int i = 0; i < 400 && p.isAiWorking(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (800);   // the timer applies the result (the state flush can take 500 ms)
        };
        VocalSlayerProcessor p;
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        p.startAnalyze();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        for (size_t pos = 0; pos + 512 <= voice.size() && p.isAnalyzing(); pos += 512)
        {
            for (int c = 0; c < 2; ++c) buffer.copyFrom (c, 0, voice.data() + pos, 512);
            p.processBlock (buffer, midi);
        }
        const bool analysed = ! p.isAnalyzing();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);   // the timer picks up the finished take
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        waitForAi (p);
        const double secs = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
        const auto report = p.getAiReport();
        std::printf ("  take finished %d, AI done in %.1f s, report: %s, tone %.0f%%, %d lines\n", (int) analysed, secs,
                     report.getProperty ("style").toString().toRawUTF8(), (float) report.getProperty ("tone"), report.getNumChildren());
        expect (analysed && p.hasAiTake(), "the take is recorded and kept");
        expect (report.isValid() && report.getNumChildren() >= 4 && ! p.isAiWorking(), "the AI fit runs in the background and leaves a report");
        expect (p.hasProfile() && std::abs (p.getValue (vs::pMBody) - 50.0f) < 0.01f, "the fit is applied (profile stored, macros centred)");
        expect (p.undoManager.canUndo(), "the fit can be undone");

        juce::MemoryBlock state;
        p.getStateInformation (state);
        VocalSlayerProcessor q;
        q.prepareToPlay (48000.0, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        std::printf ("  project state %.1f kB\n", state.getSize() / 1024.0);
        expect (q.hasAiTake() && q.getAiReport().isValid(), "take and report are saved with the project");

        const auto versionBefore = (int) q.getAiReport().getProperty ("version");
        for (const auto& e : q.getPresetList())
            if (e.name == "Rock Lead") q.applyPreset (e);
        expect (q.isAiWorking(), "a new preset refits the kept take (no singing again)");
        waitForAi (q);
        const auto r2 = q.getAiReport();
        std::printf ("  after preset: %s, tone %.0f%%\n", r2.getProperty ("style").toString().toRawUTF8(), (float) r2.getProperty ("tone"));
        expect ((int) r2.getProperty ("version") > versionBefore && r2.getProperty ("style").toString() == "Rock", "the new style is fitted");

        // Views: the AI report, and the live checklist half-way through a take.
        auto shoot = [&] (VocalSlayerProcessor& owner, const juce::String& name, std::function<void (VocalSlayerEditor&)> setup)
        {
            std::unique_ptr<VocalSlayerEditor> ed (dynamic_cast<VocalSlayerEditor*> (owner.createEditor()));
            ed->setSize (VocalSlayerEditor::baseWidth, VocalSlayerEditor::baseHeight);
            ed->showTour (-1, false);
            setup (*ed);
            const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
            const auto file = out.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            std::printf ("%s\n", file.getFullPathName().toRawUTF8());
        };
        shoot (p, "ai_report", [] (VocalSlayerEditor& ed) { ed.setProMode (false); ed.showAiReport (true); });
        shoot (p, "ai_report_pro", [] (VocalSlayerEditor& ed) { ed.setProMode (true); ed.showAiReport (true); });
        auto byHand = p.getChain();
        byHand.move ({ vs::MType::deesser, 0 }, byHand.size - 1);
        p.setChain (byHand, true);
        expect (p.isChainManual() && p.getChain() == byHand, "a chain order set by hand is stored and marked as manual");
        shoot (p, "pro_chain", [&byHand] (VocalSlayerEditor& ed) { ed.setProMode (true); ed.showModule (byHand[0]); });
        p.letAiChooseOrder();
        expect (! p.isChainManual(), "the order can be handed back to the AI");
        for (int i = 0; i < 400 && p.isAiWorking(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        VocalSlayerProcessor live;
        live.prepareToPlay (48000.0, 512);
        live.startAnalyze();
        for (size_t pos = 0; pos + 512 <= voice.size() / 2; pos += 512)
        {
            for (int c = 0; c < 2; ++c) buffer.copyFrom (c, 0, voice.data() + pos, 512);
            live.processBlock (buffer, midi);
        }
        shoot (live, "ai_listening", [] (VocalSlayerEditor& ed) { ed.setProMode (false); });
        live.cancelAnalyze();
    }

    std::printf (failures == 0 ? "ALL AUTO CHECKS PASSED\n" : "%d AUTO CHECK FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
