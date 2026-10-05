#include "Presets.h"

namespace gs
{
const juce::StringArray& presetParameterIds()
{
    static const juce::StringArray ids { "style", "body", "warmth", "sparkle", "punch", "clean",
                                         "space", "reverbType", "echo", "echoDiv",
                                         "eqLow", "eqMid", "eqHigh" };
    return ids;
}

const std::vector<FactoryPreset>& factoryPresets()
{
    // Choice values: style 0 Fingers / 1 Pick, reverbType 0 Room / 1 Plate / 2 Hall,
    // echoDiv 0 = 1/4, 1 = 1/8, 2 = 1/8 dotted.
    static const std::vector<FactoryPreset> presets {
        { "Default",        { { "style", 0 }, { "body", 50 }, { "warmth", 50 }, { "sparkle", 50 }, { "punch", 50 }, { "clean", 50 },
                              { "space", 25 }, { "reverbType", 1 }, { "echo", 0 }, { "echoDiv", 2 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "Natural Nylon",  { { "style", 0 }, { "body", 45 }, { "warmth", 50 }, { "sparkle", 45 }, { "punch", 55 }, { "clean", 40 },
                              { "space", 18 }, { "reverbType", 0 }, { "echo", 0 }, { "echoDiv", 2 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "Intimate",       { { "style", 0 }, { "body", 60 }, { "warmth", 62 }, { "sparkle", 40 }, { "punch", 35 }, { "clean", 50 },
                              { "space", 10 }, { "reverbType", 0 }, { "echo", 0 }, { "echoDiv", 2 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "Bossa / Latin",  { { "style", 0 }, { "body", 55 }, { "warmth", 60 }, { "sparkle", 45 }, { "punch", 50 }, { "clean", 55 },
                              { "space", 22 }, { "reverbType", 1 }, { "echo", 0 }, { "echoDiv", 2 },
                              { "eqLow", 0 }, { "eqMid", -1 }, { "eqHigh", 0 } } },
        { "Ballad",         { { "style", 0 }, { "body", 60 }, { "warmth", 58 }, { "sparkle", 55 }, { "punch", 35 }, { "clean", 55 },
                              { "space", 55 }, { "reverbType", 2 }, { "echo", 18 }, { "echoDiv", 0 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "Pop Strum",      { { "style", 1 }, { "body", 45 }, { "warmth", 45 }, { "sparkle", 68 }, { "punch", 60 }, { "clean", 60 },
                              { "space", 30 }, { "reverbType", 1 }, { "echo", 10 }, { "echoDiv", 2 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "In The Band",    { { "style", 1 }, { "body", 30 }, { "warmth", 35 }, { "sparkle", 60 }, { "punch", 55 }, { "clean", 65 },
                              { "space", 20 }, { "reverbType", 1 }, { "echo", 0 }, { "echoDiv", 2 },
                              { "eqLow", -3 }, { "eqMid", 0 }, { "eqHigh", 0 } } },
        { "Lo-Fi",          { { "style", 0 }, { "body", 50 }, { "warmth", 85 }, { "sparkle", 15 }, { "punch", 40 }, { "clean", 45 },
                              { "space", 30 }, { "reverbType", 0 }, { "echo", 20 }, { "echoDiv", 1 },
                              { "eqLow", 0 }, { "eqMid", 0 }, { "eqHigh", -5 } } },
    };
    return presets;
}

static juce::File appFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GuitarSlayer");
}

juce::File userPresetFolder() { return appFolder().getChildFile ("Presets"); }
juce::File userIrFolder()     { return appFolder().getChildFile ("IR"); }

void applyValues (juce::AudioProcessorValueTreeState& apvts, const std::vector<std::pair<juce::String, double>>& values)
{
    for (const auto& [id, value] : values)
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
            p->endChangeGesture();
        }
}

bool saveUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::String& name, juce::String& error)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty())
    {
        error = "Please enter a preset name.";
        return false;
    }

    juce::XmlElement xml ("GuitarSlayerPreset");
    xml.setAttribute ("name", name.trim());
    for (const auto& id : presetParameterIds())
        if (auto* p = apvts.getParameter (id))
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", id);
            e->setAttribute ("value", p->convertFrom0to1 (p->getValue()));
        }

    const auto folder = userPresetFolder();
    folder.createDirectory();
    if (! xml.writeTo (folder.getChildFile (clean + ".gspreset")))
    {
        error = "Could not write the preset to " + folder.getFullPathName();
        return false;
    }
    return true;
}

bool loadUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("GuitarSlayerPreset")) return false;

    std::vector<std::pair<juce::String, double>> values;
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id");
        if (presetParameterIds().contains (id))
            values.push_back ({ id, e->getDoubleAttribute ("value") });
    }
    applyValues (apvts, values);
    return true;
}

juce::Array<juce::File> listUserPresets()
{
    auto files = userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.gspreset");
    files.sort();
    return files;
}
} // namespace gs
