// Renders the editor to PNG files without a host (layout checks and the README pictures):
//   TechnoRumbleScreenshot <outFolder> [scale]
// Writes chains.png, blend.png, chain-editor.png and library.png.
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

namespace
{
    bool writePng (Component& c, const File& file, float scale)
    {
        const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
        file.deleteFile();
        FileOutputStream stream (file);
        PNGImageFormat png;
        const bool ok = stream.openedOk() && png.writeImageToStream (image, stream);
        std::printf ("%s %s\n", ok ? "wrote" : "FAILED", file.getFullPathName().toRawUTF8());
        return ok;
    }

    void pump (RumbleProcessor& p, int ms)
    {
        AudioBuffer<float> buffer (2, 512);
        MidiBuffer midi;
        const auto end = Time::getMillisecondCounter() + (uint32) ms;
        int block = 0;
        while (Time::getMillisecondCounter() < end)
        {
            midi.clear();
            if (block++ % 47 == 0)
                midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 120), 0);
            buffer.clear();
            p.processBlock (buffer, midi);
            MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
    }
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const File outDir (File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "."));
    const float scale = argc > 2 ? (float) String (argv[2]).getDoubleValue() : 1.0f;
    outDir.createDirectory();

    auto proc = std::make_unique<RumbleProcessor>();
    proc->setPlayConfigDetails (0, 2, 48000.0, 512);
    proc->prepareToPlay (48000.0, 512);

    // a factory global preset, so every card has something in it
    String error;
    for (auto& pr : proc->presets.list (rpreset::Level::Global))
        if (pr.name == "Hypnotic Roll")
            proc->loadPreset (pr, 0, error);

    std::unique_ptr<AudioProcessorEditor> editor (proc->createEditor());
    editor->setSize (RumblePanel::kBaseWidth, RumblePanel::kBaseHeight);
    auto* rumbleEditor = dynamic_cast<RumbleEditor*> (editor.get());
    if (rumbleEditor == nullptr) return 1;
    auto& panel = rumbleEditor->getPanel();

    pump (*proc, 2500);   // previews render in the background
    bool ok = writePng (*editor, outDir.getChildFile ("chains.png"), scale);

    panel.openChainEditor (0);
    pump (*proc, 300);
    ok = writePng (*editor, outDir.getChildFile ("chain-editor.png"), scale) && ok;

    panel.closeOverlays();
    panel.setTab (1);
    pump (*proc, 800);
    ok = writePng (*editor, outDir.getChildFile ("blend.png"), scale) && ok;

    panel.openLibrary (rpreset::Level::Chain, 1);
    pump (*proc, 300);
    ok = writePng (*editor, outDir.getChildFile ("library.png"), scale) && ok;
    panel.closeOverlays();
    panel.setTab (0);

    // resizing keeps the aspect ratio and is remembered
    editor->setSize (1650, 1050);
    std::printf ("resized to %d x %d, remembered width %d\n", editor->getWidth(), editor->getHeight(), proc->editorWidth.load());

    editor.reset();
    proc.reset();
    return ok ? 0 : 1;
}
