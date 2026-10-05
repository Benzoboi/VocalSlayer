// Renders the editor to PNG files (simple and advanced view) for layout checks.
// Usage: GuitarSlayerSnapshot <output folder>

#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();

    GuitarSlayerProcessor proc;
    proc.prepareToPlay (48000.0, 256);
    std::unique_ptr<GuitarSlayerEditor> editor (dynamic_cast<GuitarSlayerEditor*> (proc.createEditor()));

    auto save = [&] (const char* name)
    {
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        const auto file = out.getChildFile (name);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (image, stream);
        std::printf ("%s %dx%d\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    };

    save ("simple.png");
    editor->setAdvancedVisible (true);
    save ("advanced.png");
    editor.reset();
    return 0;
}
