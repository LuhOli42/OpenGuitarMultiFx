#include "PluginEditor.h"
#include "PluginProcessor.h"

#include "../UI/MainComponent.h"

namespace openguitarmultifx
{

PluginEditor::PluginEditor (PluginProcessor& p)
    : AudioProcessorEditor (p), processor (p)
{
    auto& main = processor.getMainComponent();
    main.setSize (logicalWidth, logicalHeight);
    addAndMakeVisible (main);

    setResizable (true, true);
    setResizeLimits (logicalWidth / 2, logicalHeight / 2, logicalWidth * 2, logicalHeight * 2);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) logicalWidth / (double) logicalHeight);
    setSize (logicalWidth * 3 / 4, logicalHeight * 3 / 4);

    // OGMFX_PLUGIN_SNAPSHOT=<file.png>: the editor renders itself to that file ~2.5 s after opening -- a host only
    // embeds the plugin's native window, so a host-side capture cannot see it (Tests/PluginHostSmoke.cpp).
    const auto snapshotPath = juce::SystemStats::getEnvironmentVariable ("OGMFX_PLUGIN_SNAPSHOT", {});
    if (snapshotPath.isNotEmpty())
        juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<PluginEditor> (this), snapshotPath]
        {
            if (safe == nullptr)
                return;
            const auto image = safe->createComponentSnapshot (safe->getLocalBounds());
            juce::File file (snapshotPath);
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
        });
}

PluginEditor::~PluginEditor()
{
    auto& main = processor.getMainComponent();
    main.setTransform ({});
    removeChildComponent (&main);
}

void PluginEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void PluginEditor::resized()
{
    const float scale = (float) getWidth() / (float) logicalWidth;
    processor.getMainComponent().setTransform (juce::AffineTransform::scale (scale));
}

} // namespace openguitarmultifx
