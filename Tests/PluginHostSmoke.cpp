// Loads the built VST3 the way a DAW does and checks the basics: it instantiates, takes a stereo bus, processes
// audio at a few block sizes without NaNs/silence-from-signal surprises, its
// state round-trips through getStateInformation/setStateInformation, and its editor opens and closes.
//
//   OpenGuitarMultiFx_PluginHostSmoke <path/to/OpenGuitarMultiFx.vst3> [--no-editor]
//
// Exit code 0 = every check passed. Uses its own HOME when run from CI so no real presets are touched.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <iostream>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (! ok)
        ++failures;
}

struct Stats { float peak = 0.0f; bool finite = true; };

Stats processNoise (juce::AudioPluginInstance& plugin, int blockSize, int blocks)
{
    juce::AudioBuffer<float> buffer (juce::jmax (2, plugin.getTotalNumOutputChannels()), blockSize);
    juce::MidiBuffer midi;
    juce::Random random (42);
    Stats stats;
    for (int b = 0; b < blocks; ++b)
    {
        buffer.clear();
        for (int i = 0; i < blockSize; ++i)
        {
            const float s = 0.1f * std::sin ((float) (b * blockSize + i) * 0.06f) + 0.01f * (random.nextFloat() - 0.5f);
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, s);
        }
        plugin.processBlock (buffer, midi);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            for (int i = 0; i < blockSize; ++i)
            {
                const float v = buffer.getSample (ch, i);
                if (! std::isfinite (v))
                    stats.finite = false;
                stats.peak = juce::jmax (stats.peak, std::abs (v));
            }
    }
    return stats;
}

int run (const juce::String& path, bool withEditor)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (new juce::VST3PluginFormat());

    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile (found, path);
    check (found.size() == 1, "the bundle exposes one plugin (" + juce::String (found.size()) + ")");
    if (found.isEmpty())
        return 1;
    std::cout << "  " << found[0]->name << " by " << found[0]->manufacturerName << ", " << found[0]->category << std::endl;

    juce::String error;
    // A DAW's plugin scan creates an instance and destroys it at once, while its background start-up is still
    // running -- that used to crash.
    for (int i = 0; i < 3; ++i)
    {
        auto quick = formats.createPluginInstance (*found[0], 48000.0, 128, error);
        check (quick != nullptr, "create + destroy at once (scan), round " + juce::String (i + 1));
    }

    auto plugin = formats.createPluginInstance (*found[0], 48000.0, 128, error);
    check (plugin != nullptr, "instantiates" + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));
    if (plugin == nullptr)
        return 1;

    auto layout = plugin->getBusesLayout();
    check (layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(), "stereo output bus");
    check (plugin->acceptsMidi(), "accepts MIDI");

    for (const double rate : { 48000.0, 44100.0, 96000.0 })
    {
        // VST3 forbids blocks above the announced maximum (the wrapper's own scratch buffers are sized to it), so the
        // sizes tried stay within it: the announced size and a small odd one.
        plugin->prepareToPlay (rate, 128);
        // A fresh instance has row 0 wired in -> out with no blocks: the signal comes straight through.
        const auto announced = processNoise (*plugin, 128, 200);
        check (announced.finite && announced.peak > 0.05f && announced.peak < 1.01f,
               juce::String (rate, 0) + " Hz, 128-sample blocks: finite, passes signal (peak " + juce::String (announced.peak, 3) + ")");
        const auto tiny = processNoise (*plugin, 17, 100);
        check (tiny.finite && tiny.peak > 0.05f, juce::String (rate, 0) + " Hz, 17-sample blocks");
        plugin->releaseResources();
    }

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    check (state.getSize() > 0, "getStateInformation returns the rig (" + juce::String ((int) state.getSize()) + " bytes)");
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    juce::MemoryBlock again;
    plugin->getStateInformation (again);
    check (again == state, "state round-trips unchanged");

    if (withEditor)
    {
        plugin->prepareToPlay (48000.0, 128);
        for (int round = 0; round < 2; ++round)
        {
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorIfNeeded());
            check (editor != nullptr, "editor opens (round " + juce::String (round + 1) + ")");
            if (editor == nullptr)
                break;
            check (editor->getWidth() > 400 && editor->getHeight() > 250,
                   "editor size " + juce::String (editor->getWidth()) + "x" + juce::String (editor->getHeight()));
            editor->setSize (1280, 850);
            // A DAW keeps its message loop running; the app finishes laying itself out from timers and async calls.
            juce::MessageManager::getInstance()->runDispatchLoopUntil (3000);
            const auto snapshot = editor->createComponentSnapshot (editor->getLocalBounds());
            check (snapshot.isValid(), "editor paints");
            // OGMFX_PLUGIN_SNAPSHOT makes the PLUGIN write its own editor image during the loop above (this host-side
            // snapshot only sees the frame the native plugin window is embedded in).
            const auto during = processNoise (*plugin, 128, 50);
            check (during.finite && during.peak > 0.05f, "audio keeps running with the editor open");
            plugin->editorBeingDeleted (editor.get());
            editor = nullptr;
            const auto after = processNoise (*plugin, 128, 50);
            check (after.finite && after.peak > 0.05f, "audio keeps running after the editor closed");
        }
        plugin->releaseResources();
    }

    plugin = nullptr;
    check (true, "instance destroyed");
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: " << argv[0] << " <OpenGuitarMultiFx.vst3> [--no-editor]" << std::endl;
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI gui;
    const bool withEditor = ! (argc > 2 && juce::String (argv[2]) == "--no-editor");
    std::cout << "Plugin host smoke test: " << argv[1] << std::endl;
    run (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]).getFullPathName(), withEditor);
    std::cout << (failures == 0 ? "ALL PASSED" : juce::String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
