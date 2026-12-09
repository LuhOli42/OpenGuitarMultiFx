#include "MainComponent.h"
#include "../Platform.h"
#include "Theme.h"
#include "MidiLearnPresetXml.h"
#include "MidiSourceCc.h"
#include "PromptCards.h"
#include "RouteEditorCard.h"
#include "SnapshotPresetXml.h"

#include "AddEffectBrowserDialog.h"
#include "MasterEqDialog.h"
#include "OpenGuitarMultiFxLookAndFeel.h"
#include "TunerOverlay.h"
#include "../Engine/InputGainSettings.h"
#include "../Engine/MasterBusSettings.h"
#include "PresetBrowserDialog.h"
#include "SnapshotEditorCard.h"
#include "Tone3000Panel.h"
#include "TouchSizing.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <utility>

namespace openguitarmultifx
{

namespace
{
    juce::File performanceModeFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("OpenGuitarMultiFx")
                   .getChildFile ("performance_mode.txt");
    }

    juce::File systemMonitorFile_()
    {
        return performanceModeFile().getSiblingFile ("system_monitor.txt");
    }

    juce::File sendModeFile()
    {
        return performanceModeFile().getSiblingFile ("send_mode.txt");
    }
}


namespace
{
    constexpr int blockGap = 21; // prototype .slots space-between pitch minus the 108px block

    // Prototype .ep tiles are 96x96; cableLane is the 22px padding the
    // prototype keeps between an endpoint and the first/last block.
    constexpr int ioWidth = 96;
    constexpr int ioHeight = 96;
    constexpr int cableLane = 22;

    // Prototype frame: 1280x800 device, .tb 76px, .grid top:88 bottom:96,
    // .ft 84px. The 12px gaps are what keep the three bands from touching.
    constexpr int topBarHeight = 76;
    constexpr int footerHeight = 84;
    constexpr int gridTop = 88;
    constexpr int gridBottom = 96;
    constexpr int gridSide = 16;
    constexpr int chainTopPadding = 18;

    /** <paramID>_ch<N>: ChannelKnobMemory's serialized per-channel slots.
        Derived mirror state -- the snapshot format deliberately stores
        only live float params, so hidden-channel values can't persist
        through it and a pure channel switch must not flag dirty. */
    bool isChannelMemoryAttribute (const juce::String& name, const juce::StringArray& paramIds)
    {
        const auto sep = name.lastIndexOf ("_ch");
        return sep > 0 && name.substring (sep + 3).containsOnly ("0123456789")
               && paramIds.contains (name.substring (0, sep));
    }

    /** The dirty-check view of a preset XML: everything EXCEPT the parts a
        pure snapshot switch legitimately moves. The top-level <Block>
        elements are a live-state mirror of the current snapshot by
        construction, so their snapshot-controlled fields are stripped --
        the `bypassed` flag, and every EffectState attribute whose name is
        a captured paramID or channel-memory slot (`*_ch<N>`). Everything
        else stays compared: a model/IR swap (modelPath/irPath), a
        tempo-sync toggle (*_synced/*_subdiv), routing, MIDI Learn, and
        the structural Block skeleton (key/gridSlot, count, order) -- all
        real edits, all still flag dirty, alongside any change inside
        <Snapshots> itself (which buildPresetXml() refreshes from live). */
    std::unique_ptr<juce::XmlElement> dirtyCompareForm (const juce::XmlElement& presetXml)
    {
        auto copy = std::make_unique<juce::XmlElement> (presetXml);

        // Captured param IDs per block position, read from <Snapshots>
        // itself: whatever a snapshot switch can write is not
        // dirty-check content on the live-state mirror.
        std::vector<juce::StringArray> paramIds;
        if (auto* snapshotsXml = copy->getChildByName ("Snapshots"))
        {
            snapshotsXml->removeAttribute ("current");
            for (auto* snapshotXml : snapshotsXml->getChildWithTagNameIterator ("Snapshot"))
            {
                int blockIndex = 0;
                for (auto* blockXml : snapshotXml->getChildWithTagNameIterator ("Block"))
                {
                    if (blockIndex >= (int) paramIds.size())
                        paramIds.emplace_back();
                    for (int a = 0; a < blockXml->getNumAttributes(); ++a)
                    {
                        const auto name = blockXml->getAttributeName (a);
                        if (name != "bypassed")
                            paramIds[(size_t) blockIndex].addIfNotAlreadyThere (name);
                    }
                    ++blockIndex;
                }
            }
        }

        int blockIndex = 0;
        for (auto* blockXml : copy->getChildWithTagNameIterator ("Block"))
        {
            blockXml->removeAttribute ("bypassed");
            if (auto* stateXml = blockXml->getChildByName ("EffectState"))
            {
                static const juce::StringArray none;
                const auto& ids = blockIndex < (int) paramIds.size() ? paramIds[(size_t) blockIndex] : none;
                for (int a = stateXml->getNumAttributes() - 1; a >= 0; --a)
                {
                    const auto name = stateXml->getAttributeName (a);
                    if (ids.contains (name) || isChannelMemoryAttribute (name, ids))
                        stateXml->removeAttribute (name);
                }
            }
            ++blockIndex;
        }
        return copy;
    }

}

MainComponent::MainComponent (bool hostedInPlugin)
{
    registerBuiltInEffects (registry);

    addAndMakeVisible (presetBadge);
    presetBadge.onClicked = [this] { showPresetsPanel(); };
    addAndMakeVisible (presetSaveButton);
    presetSaveButton.setTitle ("Save preset");
    presetSaveButton.onClick = [this] { quickSavePreset(); };

    // The A-H snapshot strip: tap a letter to recall that snapshot (see
    // selectSnapshot()). Shown from the start -- an unsaved chain still has
    // an active snapshot, same as a hardware pedalboard before you save.
    addAndMakeVisible (snapshotBar);
    snapshotBar.setCount (snapshotCount);
    snapshotBar.setCurrent (currentSnapshot);
    snapshotBar.onSnapshotSelected = [this] (int index) { selectSnapshot (index); };
    snapshotBar.onSnapshotLongPressed = [this] (int index) { showSnapshotMenu (index); };
    snapshotBar.onAddPressed = [this] { addSnapshotAndEdit (currentSnapshot); };
    snapshotBar.onAddLongPressed = [this] { addSnapshotAndEdit (currentSnapshot); };
    parameterPanel.getSnapshotMarkerColour = [this] (EffectProcessor* processor, juce::AudioParameterFloat* param)
    {
        return snapshotVaries (processor, param) ? colourOfSnapshot (currentSnapshot) : juce::Colours::transparentBlack;
    };
    presetBadge.setSnapshotIndex (currentSnapshot);

    presetPrevButton.onClick = [this] { stepPresetBy (-1); };
    presetNextButton.onClick = [this] { stepPresetBy (1); };
    addAndMakeVisible (presetPrevButton);
    addAndMakeVisible (presetNextButton);

    for (auto* b : { &undoButton, &redoButton })
    {
        addAndMakeVisible (*b);
        b->setEnabled (false);
    }
    undoButton.onClick = [this] { if (auto* target = undoHistory.undo()) restoreUndoState (*target); };
    redoButton.onClick = [this] { if (auto* target = undoHistory.redo()) restoreUndoState (*target); };

    // The heavier display weight (Sora ExtraBold), not just "bold" --
    // readable from a few feet away is the actual requirement here (this
    // is a stage instrument). Falls back to ordinary bold if the LookAndFeel
    // set up in Main.cpp somehow isn't a OpenGuitarMultiFxLookAndFeel.
    if (auto* laf = dynamic_cast<OpenGuitarMultiFxLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
        presetBadge.setDisplayTypeface (laf->getExtraBoldTypeface());

    addAndMakeVisible (cpuPill);
    // The board's thermal zones (a laptop has them too, but there the temperature is not ours to watch).
    tempPill.setVisible (platform::hasBoardSettings && readHottestZoneCelsius() > 0.0f);
    addChildComponent (tempPill);

    // Live clocks / busy-% of the slow cores, fast cores and GPU, drawn over the UI. Off until asked for: Settings > Audio >
    // System monitor, or a tap on the TEMP pill (remembered in system_monitor.txt).
    tempPill.onTap = [this] { setSystemMonitorShown (! systemMonitor.isVisible()); };
    addChildComponent (systemMonitor);
    {
        const auto saved = systemMonitorFile().existsAsFile() ? systemMonitorFile().loadFileAsString().trim() : juce::String ("off");
        if (tempPill.isVisible() && saved == "on") // only where there are thermal zones (the board)
            systemMonitor.setRunning (true);
    }

    addAndMakeVisible (settingsButton);
    settingsButton.onClick = [this] { showSettingsPanel(); };

    addAndMakeVisible (liveButton);
    liveButton.onClick = [this] { showLive(); };

    // Wi-Fi / Bluetooth: the top bar only shows whether something is connected (small, not tappable); the screens that
    // manage them live in Settings > Connections.
    // Board build only (Platform.h): on a PC or in a DAW the OS owns the network and Bluetooth.
    addChildComponent (wifiButton);
    wifiButton.setStatusOnly (true);
    wifiButton.setVisible (platform::hasBoardSettings);
    addChildComponent (bluetoothButton);
    bluetoothButton.setStatusOnly (true);
    bluetoothButton.setVisible (platform::hasBoardSettings);
    wifiConnected = readWifiConnected();
    bluetoothConnected = readBluetoothConnected();
    wifiButton.setLit (wifiConnected);
    bluetoothButton.setLit (bluetoothConnected);

    addChildComponent (retryAudioButton);
    retryAudioButton.onClick = [this]
    {
        // Idempotent: a no-op while a device is open, a re-run of the
        // whole open sequence otherwise (see AudioEngine::retryDevice).
        // The next timer tick re-derives audioDeviceOk either way, so
        // nothing here needs to read the result.
        audioEngine.retryDevice();
    };

    // Not made visible -- OverlayHost manages its own visibility as cards
    // get pushed/popped (see AGENT.md's UI/UX Design Philosophy).
    addChildComponent (overlayHost);

    // Wraps into rows instead of growing sideways now (see layoutChain()),
    // so it's the vertical scrollbar that's the overflow fallback.
    chainViewport.setViewedComponent (&chainContainer, false);
    touch::enableDragScroll (chainViewport);
    chainViewport.setScrollBarsShown (false, false); // driven by chainScrollBar instead -- see its member comment
    chainViewport.onScrolled = [this] { syncChainScrollBar(); layoutChain(); repaint(); };
    addAndMakeVisible (chainViewport);

    chainScrollBar.setAutoHide (false);
    chainScrollBar.addListener (this);
    addAndMakeVisible (chainScrollBar);
    chainContainer.setMaxVisibleRows (numRows);

    // The only way to add a block now -- hover the grid, a "+" appears
    // exactly under the cursor, click it. No permanent dashed-box tile
    // sitting there all the time any more -- see ChainContainer.h.
    chainContainer.onSlotClicked = [this] (int index)
    {
        // No "was a picker just dismissed by this very click?" guard is
        // needed here: the Add-Effect browser is an OverlayHost card that
        // covers the whole window, so its dismissal click is eaten by the
        // overlay and never reaches this grid (unlike the old PopupMenu,
        // whose dismiss click fell through -- see git history).
        showAddEffectMenu (index);
    };

    parameterPanel.onRemoveRequested = [this] (EffectProcessor* p) { removeEffect (p); };
    parameterPanel.onPreferredHeightChanged = [this] { resized(); };
    parameterPanel.setModelsDirectory (getModelsDirectory());
    parameterPanel.setTone3000Manager (tone3000);
    parameterPanel.setEffectRegistry (registry);
    parameterPanel.setBlockLocationProvider ([this] (EffectProcessor* processor)
    {
        for (auto* block : blocks)
            if (&block->processor == processor)
            {
                const int row = block->gridSlot / juce::jmax (1, chainColumns);
                const int col = block->gridSlot % juce::jmax (1, chainColumns);
                return "Line " + juce::String (row + 1) + ", slot " + juce::String (col + 1);
            }
        return juce::String();
    });
    parameterPanel.onCloseRequested = [this] { selectBlock (nullptr); };
    parameterPanel.onPushOverlay = [this] (std::unique_ptr<juce::Component> c) { overlayHost.pushOverlay (std::move (c)); };
    parameterPanel.onPopOverlay  = [this] { overlayHost.popOverlay(); };

    parameterPanel.onMidiLearnRequested = [this] (juce::AudioParameterFloat* param)
    {
        bypassPedalArmed = nullptr;
        if (sceneMidiArmed != scenemidi::noAction)
        {
            sceneMidiArmed = scenemidi::noAction;
            refreshScenePedalDisplay();
        }

        // Already bound -> tapping it clears the binding outright.
        for (auto it = midiCcBindings.begin(); it != midiCcBindings.end(); ++it)
        {
            if (it->second == param)
            {
                midiCcBindings.erase (it);
                midiLearnArmedParam = nullptr;
                return;
            }
        }

        // Tapping the already-armed knob again cancels the arm; tapping a
        // different (unbound) knob arms that one instead -- only one knob
        // can be listening for the next CC at a time.
        midiLearnArmedParam = (midiLearnArmedParam == param) ? nullptr : param;
    };
    parameterPanel.getMidiCcForParam = [this] (juce::AudioParameterFloat* param) -> int
    {
        for (auto& [cc, boundParam] : midiCcBindings)
            if (boundParam == param)
                return cc;
        return -1;
    };
    parameterPanel.getPedalLinks = [this] (juce::AudioParameterFloat* param) { return pedalLinksFor (param); };
    parameterPanel.onTogglePedalLink = [this] (juce::AudioParameterFloat* param, int pedal) { toggleExpressionLink (param, pedal); };
    addAndMakeVisible (parameterPanel);

    addAndMakeVisible (footerBar);

    // The UI is drawn on the GPU, which re-renders the whole component tree on every frame: ANY animation anywhere
    // (the footer meters never stop) made the board redraw every row, label and icon of the chain and the knob panel
    // 30-60 times a second, enough to saturate a little core and starve the touch queue. These big, mostly still
    // regions are kept as textures instead: painted once, drawn as a few quads per frame, and re-painted only in the
    // part that actually changes (a knob turning, a block lighting up). For the scrolling grid it is the CONTENT that is
    // cached (chainContainer), not the viewport: a scroll then just slides a ready texture instead of invalidating it.
    for (auto* region : std::initializer_list<juce::Component*> { &chainContainer, &snapshotBar, &presetBadge,
                                                                  &presetPrevButton, &presetNextButton, &presetSaveButton, &undoButton, &redoButton,
                                                                  &liveButton, &settingsButton, &wifiButton, &bluetoothButton,
                                                                  &cpuPill, &tempPill })
        region->setBufferedToImage (true);
    footerBar.onTunerTapped = [this] { showTuner(); };
    footerBar.onTapLongPress = [this]
    {
        // Hold TAP: arm the learn; hold it again to give up waiting or to clear a learned pedal.
        if (tapMidiArmed)
            tapMidiArmed = false;
        else if (tunerSettings.tapCc >= 0)
        {
            tunerSettings.tapCc = -1;
            tunersettings::save (tunerSettings);
        }
        else
        {
            cancelOtherLearning();
            tapMidiArmed = true;
        }
        refreshTapPedal();
    };
    footerBar.onMasterEqTapped = [this] { showMasterEq(); };
    footerBar.onMasterGainChanged = [this] (float db)
    {
        audioEngine.setMasterGainDb (db);
        masterBusSaveCountdown = 10; // trailing-edge save in timerCallback (~500 ms)
    };

    audioEngine.setHosted (hostedInPlugin);
    audioEngine.start();
    // start()'s return reflects the requested setup, not the final device state --
    // its USB-switch path can fail on both legs and still return true. The only
    // honest liveness signal is whether a device is open right now.
    audioDeviceOk = audioEngine.isAudioAvailable();
    // The warning used to be all it offered; now there's an action too
    // (audit #93 item 2). Set here, not only on timer transitions -- a
    // failed first open means the transition check never fires.
    retryAudioButton.setVisible (! audioDeviceOk);

    // Remembered across launches -- the interface's gain staging, like the tuning before it, describes the hardware
    // plugged in rather than a sound, so it is not part of any guitar preset. See AudioEngine::setInputGainDb().
    audioEngine.setInputGainDb (inputgain::loadSavedGainDb());

    // The master section (output gain + free-form EQ bands) is app-level for the same reason: it trims the
    // monitoring chain the whole rig plays through, not a per-preset sound. See MasterBusSettings.h.
    {
        const auto master = masterbus::loadState();
        // The output makeup is the STANDALONE app's interface reference. Inside a DAW the host owns gain staging, so
        // the plugin stays at unity -- but it saves the same master_bus.xml, so it must write the loaded value back
        // untouched instead of the engine's 0 (or a plugin session would silently reset the standalone's level).
        savedOutputMakeupDb = master.makeupDb;
        if (! audioEngine.isHosted())
            audioEngine.setOutputMakeupDb (master.makeupDb);
        audioEngine.setMasterGainDb (master.gainDb);
        footerBar.setMasterGainDb (master.gainDb);
        audioEngine.setMasterEqBands (master.bands);
        audioEngine.setOutputLimiterEnabled (master.limiter);
        audioEngine.setLowVolumeDb (master.lowVolumeDb);
    }
    // The two fast cores of the board's A733 (Platform.h): elsewhere both stay off whatever an old file says.
    audioEngine.setSendMode (platform::hasBoardSettings && sendModeFile().existsAsFile()
                             && sendModeFile().loadFileAsString().trim() == "on");
    audioEngine.setPerformanceMode (platform::hasBoardSettings && performanceModeFile().existsAsFile()
                                    && performanceModeFile().loadFileAsString().trim() == "on");

    // Row 0 starts wired device-in -> device-out so the app still makes
    // sound out of the box; rows 1-3 start unrouted, showing a "+" at both
    // ends. Rows are independent until you say otherwise (user decision
    // 2026-09-11).
    rowRouting[0].inputChannel = audioEngine.getInputChannel();
    rowRouting[0].deviceOutputs = { { audioEngine.getOutputChannelPair(), OutputRoute::Channels::stereo } };

    for (int row = 0; row < numRows; ++row)
    {
        addAndMakeVisible (rowInputBlocks[(size_t) row]);
        rowInputBlocks[(size_t) row].setBufferedToImage (true); // static pill: one texture
        rowInputBlocks[(size_t) row].onClicked = [this, row] { showRowInputMenu (row); };

        addAndMakeVisible (rowOutputBlocks[(size_t) row]);
        rowOutputBlocks[(size_t) row].setBufferedToImage (true);
        rowOutputBlocks[(size_t) row].onClicked = [this, row] { showRowOutputMenu (row); };
    }
    refreshRowEndpoints();

    layoutChain();
    // ~1280x850: close to a realistic 10" touch panel candidate resolution
    // (see ARCHITECTURE.md's display section -- exact panel TBD, this is
    // our best stand-in), bumped from a plain 800 to fit the footer bar
    // added 2026-09-10 without re-opening the original clipping bug: the
    // chain area reserves a fixed height for numRows regardless of
    // how many blocks exist, so anything else added below it (the footer)
    // has to come out of the SAME fixed budget the parameter drawer draws
    // from -- see AGENTS.md's decision entries on both the original
    // 1000x660-was-too-short bug and the knob-geometry/footer follow-ups
    // for the exact numbers this size is chosen to keep working.
    setSize (1280, 850);
    // 50ms (20Hz) rather than the original 200ms -- the footer's tuner
    // needle and level meters need to read as live/responsive, not
    // laggy; the timer's other jobs (CPU label text, graveyard sweep,
    // parameterPanel.refresh()) are all cheap enough not to mind running
    // 4x more often.
    startTimer (50);
    addEffectPool.addJob ([this, alive = aliveFlag] { probeStore.warm (registry, *alive); }); // the Add Effect browser's icon sources, built once
    juce::Timer::callAfterDelay (4000, [this, alive = aliveFlag]
    {
        if (alive->load() && addEffectBrowser == nullptr)
            addEffectBrowser = std::make_unique<AddEffectBrowserDialog> (registry, probeStore); // ready before the first tap on a "+"
    });

    // Program Change -> preset switching (Phase 5). Every currently
    // available MIDI input, not just one picked in a settings screen --
    // there's no MIDI device picker yet, and a pedalboard's foot
    // controller is normally the only MIDI device plugged in anyway.
    // Hosted: the DAW owns the MIDI ports and passes MIDI in with the audio (handleHostMidi).
    if (! hostedInPlugin)
        for (auto& midiInput : juce::MidiInput::getAvailableDevices())
        {
            audioEngine.getDeviceManager().setMidiInputDeviceEnabled (midiInput.identifier, true);
            audioEngine.getDeviceManager().addMidiInputDeviceCallback (midiInput.identifier, this);
        }

    scenemidi::load (sceneMidi);
    tunersettings::load (tunerSettings);
    refreshTapPedal(); // the TAP pill shows a learned pedal from launch
    expressionPedals = exppedal::load();
    refreshScenePedalDisplay();

    // Kernels without the ALSA sequencer (the Cubie A7S image): read the rawmidi nodes directly, or no controller
    // would ever reach MIDI Learn.
    if (! hostedInPlugin && RawMidiInput::isNeeded())
    {
        rawMidi = std::make_unique<RawMidiInput> ([this] (const juce::MidiMessage& message)
                                                  { handleIncomingMidiMessage (nullptr, message); });
        bleMidi = std::make_unique<BleMidiInput> ([this] (const juce::MidiMessage& message)
                                                  { handleMidiMessage (message, true); });
    }

    // Snapshot A's colour owns the accent from launch -- no updatePresetDisplay()
    // runs this early (it would also clobber the audio-device warning above).
    applySnapshotAccent();
}

MainComponent::~MainComponent()
{
    aliveFlag->store (false); // must be first -- an in-flight MIDI callAsync can still fire after this point
    rawMidi = nullptr;        // its thread calls handleIncomingMidiMessage()
    bleMidi = nullptr;        // same

    if (! audioEngine.isHosted())
        for (auto& midiInput : juce::MidiInput::getAvailableDevices())
            audioEngine.getDeviceManager().removeMidiInputDeviceCallback (midiInput.identifier, this);

    audioEngine.stop(); // must happen before chain's processors are destroyed by the member destructors below

    // Wait for the background jobs to finish (with aliveFlag down they stop at the next effect boundary) instead of
    // letting ~ThreadPool give up after its timeout and kill the thread mid-construction -- that freed memory a job
    // was still writing and crashed the plugin when a DAW destroyed an instance right after creating it.
    addEffectPool.removeAllJobs (true, -1);
}

void MainComponent::addEffectAsync (const juce::String& registryName, int targetGridSlot, int cabSelection)
{
    addEffectPool.addJob ([this, registryName, targetGridSlot, cabSelection, alive = aliveFlag]
    {
        auto processor = registry.create (registryName);
        if (processor == nullptr)
            return;
        const auto sampleRate = audioEngine.getCurrentSampleRate();
        const auto blockSize = audioEngine.getCurrentBlockSize();
        if (sampleRate > 0.0 && blockSize > 0)
            processor->prepareIfNeeded (sampleRate, blockSize, 2); // the graph's own prepare then finds it ready
        juce::MessageManager::callAsync ([this, registryName, targetGridSlot, cabSelection, alive,
                                          p = std::make_shared<std::unique_ptr<EffectProcessor>> (std::move (processor))]
        {
            if (alive->load())
                addEffect (registryName, targetGridSlot, cabSelection, std::move (*p));
        });
    });
}

void MainComponent::addEffect (const juce::String& registryName, int targetGridSlot, int cabSelection,
                               std::unique_ptr<EffectProcessor> ready)
{
    auto processor = ready != nullptr ? std::move (ready) : registry.create (registryName);
    if (processor == nullptr)
        return;

    auto* raw = processor.get();

    // The browser's two insertion variants for amps ('Amp' / 'Amp + Cab'): a
    // cabSelection >= 0 writes the page-2 Cab selector before the block goes
    // live, so the first prepared sample already carries the chosen voicing.
    // Processors without a `*_cab` param simply find nothing.
    if (cabSelection >= 0)
        if (auto* params = raw->getParameters())
            for (auto* p : params->getParameters (true))
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p);
                    f != nullptr && juce::String (f->paramID).endsWith ("_cab"))
                    *f = (float) cabSelection;

    // < 0 means "no preference" -- append right after the highest occupied
    // slot, same as what clicking the "+" past the current content used to
    // mean before slots could be sparse.
    int slot = targetGridSlot;
    if (slot < 0)
    {
        int maxSlot = -1;
        for (auto* b : blocks)
            maxSlot = juce::jmax (maxSlot, b->gridSlot);
        slot = maxSlot + 1;
    }

    // `blocks`/`chain` stay sorted ascending by gridSlot -- that sort order
    // IS the signal processing order SignalGraph reads directly (see
    // rebuildSignalGraph()), so a block landing at any clicked grid cell
    // (not just the next sequential one, per user request 2026-09-10) just
    // means finding where it falls in that order, not literally inserting
    // at its own slot number as an array index.
    int arrayIndex = 0;
    while (arrayIndex < blocks.size() && blocks[arrayIndex]->gridSlot < slot)
        ++arrayIndex;

    chain.insert (chain.begin() + arrayIndex, std::move (processor));

    // Every snapshot gains a slot for the new block at the same position --
    // its default state, in every snapshot (a snapshot can never change
    // which blocks exist; they all hold the same chain). See
    // normaliseSnapshots().
    for (auto& snapshot : snapshots)
        snapshot.blocks.insert (snapshot.blocks.begin() + arrayIndex, snapshotxml::captureBlock (*raw));

    auto block = std::make_unique<EffectBlockComponent> (*raw, registry.categoryColour (registry.categoryForKey (registryName)));
    block->gridSlot = slot;
    // Tapping the already-open block closes the drawer instead of just
    // re-opening it on itself -- same block, second tap, gone.
    block->onClicked = [this, raw] { selectBlock (selectedProcessor == raw ? nullptr : raw); };
    block->onDragEnded = [this] (EffectBlockComponent& b) { handleBlockDragEnded (b); };
    block->onLongPressed = [this, raw] { showBypassPedalMenu (raw); };
    chainContainer.addAndMakeVisible (*block);
    blocks.insert (arrayIndex, block.release());

    rebuildSignalGraph();
    layoutChain();
    selectBlock (raw);
}

void MainComponent::removeEffect (EffectProcessor* processor)
{
    clearMidiBindingsFor (processor);

    for (int i = 0; i < blocks.size(); ++i)
    {
        if (&blocks[i]->processor == processor)
        {
            blocks.remove (i);
            break;
        }
    }

    for (auto it = chain.begin(); it != chain.end(); ++it)
    {
        if (it->get() == processor)
        {
            const int index = (int) std::distance (chain.begin(), it);
            for (auto& snapshot : snapshots)
                snapshot.blocks.erase (snapshot.blocks.begin() + index);

            graveyard.push_back ({ std::move (*it), juce::Time::getMillisecondCounter() });
            chain.erase (it);
            break;
        }
    }

    if (selectedProcessor == processor)
        selectBlock (nullptr);

    rebuildSignalGraph();
    layoutChain();
}

void MainComponent::selectBlock (EffectProcessor* processor)
{
    selectedProcessor = processor;

    for (auto* block : blocks)
        block->setSelected (&block->processor == processor);

    parameterPanel.setProcessor (processor);
    resized(); // the detail drawer only exists (and only takes up space) once something is selected
}

std::vector<int> MainComponent::feedersFor (int row) const
{
    std::vector<int> feeders;
    for (int candidate = 0; candidate < numRows; ++candidate)
        if (rowRouting[(size_t) candidate].toRows[(size_t) row])
            feeders.push_back (candidate);
    return feeders;
}

juce::String MainComponent::describeRowDestinations (int row) const
{
    const auto& routing = rowRouting[(size_t) row];
    juce::StringArray parts;

    if (routing.toDevice())
        parts.add ("OUT");

    for (int target = 0; target < numRows; ++target)
        if (routing.toRows[(size_t) target])
            parts.add (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 L")) + juce::String (target + 1));

    return parts.joinIntoString (" + ");
}

juce::String MainComponent::describeRowDestinationDetail (int row) const
{
    const auto& routing = rowRouting[(size_t) row];
    juce::StringArray parts;

    // Prototype: OUT over "1 / 2" (the physical pair), "-> L2" over "Line 2".
    for (const auto& out : routing.deviceOutputs)
    {
        const int first = out.pairStart + 1;
        switch (out.channels)
        {
            case OutputRoute::Channels::left:  parts.add (juce::String (first) + " (L)"); break;
            case OutputRoute::Channels::right: parts.add (juce::String (first + 1) + " (R)"); break;
            case OutputRoute::Channels::stereo: parts.add (juce::String (first) + " / " + juce::String (first + 1)); break;
        }
    }

    for (int target = 0; target < numRows; ++target)
        if (routing.toRows[(size_t) target])
            parts.add ("Line " + juce::String (target + 1));

    return parts.joinIntoString (" + ");
}

juce::String MainComponent::describeRowFeeders (const std::vector<int>& feeders) const
{
    juce::StringArray parts;
    for (int feeder : feeders)
        parts.add ("L" + juce::String (feeder + 1));
    return parts.joinIntoString (" + ") + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92"));
}

juce::String MainComponent::describeRowFeedersDetail (const std::vector<int>& feeders) const
{
    juce::StringArray parts;
    for (int feeder : feeders)
        parts.add ("Line " + juce::String (feeder + 1));
    return parts.joinIntoString (" + ");
}

void MainComponent::refreshRowEndpoints()
{
    const auto inputNames = audioEngine.getAvailableInputChannelNames();

    for (int row = 0; row < numRows; ++row)
    {
        const auto& routing = rowRouting[(size_t) row];

        // Left: whatever already feeds this row -- possibly several rows at
        // once (a merge). A row fed by ANOTHER row shows that link rather
        // than a "+" -- the "+" invites adding a device input, and one on
        // top of the incoming row(s) would be exactly the contradiction the
        // routing model avoids (per user request 2026-09-11: "quando a
        // linha tiver sendo usada por um output ela pode sumir o input +").
        // Wording follows the prototype: "IN 1" / channel name, "L1 ->" / "Line 1".
        const auto feeders = feedersFor (row);
        if (! feeders.empty())
            rowInputBlocks[(size_t) row].setDisplay (describeRowFeeders (feeders), describeRowFeedersDetail (feeders));
        else if (routing.inputChannel < 0)
            rowInputBlocks[(size_t) row].setDisplay ({}, {});
        else
            rowInputBlocks[(size_t) row].setDisplay ("IN " + juce::String (routing.inputChannel + 1),
                routing.inputChannel < inputNames.size() ? inputNames[routing.inputChannel] : juce::String ("Default"));

        // Right: everything this row feeds -- possibly several at once.
        rowOutputBlocks[(size_t) row].unroutedDetail = {};
        if (! routing.feedsAnything())
            rowOutputBlocks[(size_t) row].setDisplay ({}, {});
        else
            rowOutputBlocks[(size_t) row].setDisplay (describeRowDestinations (row), describeRowDestinationDetail (row));
    }
}

void MainComponent::showRowInputMenu (int row)
{
    // Physical inputs only. Receiving FROM another row is expressed on that
    // other row's output tile instead, so one link is never two contradictory
    // settings (user decision 2026-09-11).
    auto inputNames = audioEngine.getAvailableInputChannelNames();
    if (inputNames.isEmpty())
        inputNames.add ("Default");

    const auto feeders = feedersFor (row);

    // One "Disconnect from Line N" item per CURRENT feeder (there can be
    // several now -- a merge), each removable independently, plus the
    // physical-input list below. Feeder item IDs start at 1000 so they
    // never collide with the input-list IDs (2..inputNames.size()+1) --
    // there's no realistic input count anywhere near that.
    constexpr int feederItemBase = 1000;

    // Input sensitivity lives here because this is the tile that says where the signal comes from, and the setting is
    // about that signal's level -- see AudioEngine::setInputGainDb(). IDs 2000+ so they miss both other ranges.
    constexpr int gainItemBase = 2000;
    juce::PopupMenu gainMenu;
    const float currentGainDb = audioEngine.getInputGainDb();
    for (int i = 0; i < 11; ++i)
    {
        const float db = -24.0f + 3.0f * (float) i; // -24 .. +6 dB in 3 dB steps
        gainMenu.addItem (gainItemBase + i, (db > 0.0f ? "+" : "") + juce::String (db, 0) + " dB", true,
                          std::abs (db - currentGainDb) < 0.01f);
    }

    juce::PopupMenu menu;
    menu.addSubMenu ("Input gain", gainMenu);
    menu.addSeparator();
    if (feeders.empty())
        menu.addItem (1, "Not connected", true, rowRouting[(size_t) row].inputChannel < 0);
    else
        for (int feeder : feeders)
            menu.addItem (feederItemBase + feeder, "Disconnect from Line " + juce::String (feeder + 1), true, false);

    menu.addSeparator();
    for (int i = 0; i < inputNames.size(); ++i)
        menu.addItem (i + 2, inputNames[i], true, feeders.empty() && rowRouting[(size_t) row].inputChannel == i);

    menu.showMenuAsync (juce::PopupMenu::Options().withStandardItemHeight (touch::minTapTarget),
        [this, row] (int result)
        {
            if (result <= 0)
                return;

            if (result >= gainItemBase)
            {
                const float db = -24.0f + 3.0f * (float) (result - gainItemBase);
                audioEngine.setInputGainDb (db);
                inputgain::saveGainDb (db);
                return;
            }

            if (result >= feederItemBase)
            {
                // Disconnect just this one feeder -- the others (if any)
                // and the row's own device input (if any) are untouched.
                const int feeder = result - feederItemBase;
                rowRouting[(size_t) feeder].toRows[(size_t) row] = false;
            }
            else
            {
                // Picking a physical input replaces every row-based feeder
                // outright (device input and routed-row input stay
                // mutually exclusive -- see refreshRowEndpoints()'s
                // comment on why a row never shows both at once).
                for (int candidate = 0; candidate < numRows; ++candidate)
                    rowRouting[(size_t) candidate].toRows[(size_t) row] = false;

                rowRouting[(size_t) row].inputChannel = result == 1 ? -1 : result - 2;

                // Every row reads its own physical input now (rebuildSignalGraph
                // pins it per lane); the engine-wide channel just follows the
                // latest pick and keeps driving the IN meter and the tuner.
                if (rowRouting[(size_t) row].inputChannel >= 0)
                    audioEngine.setInputChannel (rowRouting[(size_t) row].inputChannel);
            }

            refreshRowEndpoints();
            rebuildSignalGraph();
            layoutChain();
        });
}

void MainComponent::showRowOutputMenu (int row)
{
    auto outputNames = audioEngine.getAvailableOutputPairNames();
    if (outputNames.isEmpty())
        outputNames.add ("Default");

    const auto& routing = rowRouting[(size_t) row];

    // Every entry is a TOGGLE, not a choice: a row can feed the device and
    // several other rows at once (a split). The menu closes after each
    // toggle -- tap the tile again to add or remove another destination.
    juce::PopupMenu menu;
    menu.addItem (1, "Not connected", routing.feedsAnything(), false);
    menu.addSeparator();

    // Per pair: the pair itself, then each of its channels alone (the row
    // folded to mono). Item ids: 2 + pair * 3 + {0 stereo, 1 L, 2 R}.
    for (int i = 0; i < outputNames.size(); ++i)
    {
        const auto ticked = [&] (OutputRoute::Channels c)
        {
            return std::any_of (routing.deviceOutputs.begin(), routing.deviceOutputs.end(),
                                [&] (const OutputRoute& o) { return o.sameDestination ({ i * 2, c }); });
        };
        menu.addItem (2 + i * 3, "Output " + outputNames[i], true, ticked (OutputRoute::Channels::stereo));

        if (! outputNames[i].contains ("/"))
            continue; // a lone odd channel ("Out 5") has no L/R to pick
        menu.addItem (3 + i * 3, "Output " + juce::String (i * 2 + 1) + " (L only)", true, ticked (OutputRoute::Channels::left));
        menu.addItem (4 + i * 3, "Output " + juce::String (i * 2 + 2) + " (R only)", true, ticked (OutputRoute::Channels::right));
    }

    menu.addSeparator();
    constexpr int rowItemBase = 100;
    for (int target = 0; target < numRows; ++target)
    {
        // Only forward -- a lower-numbered line can feed a higher one, never
        // the other way. This also makes a loop structurally impossible (no
        // link can ever point back at an equal-or-lower number), so the
        // separate cycle check this menu used to need is gone along with
        // it. Per user request 2026-09-12: "linkar 3 -> 2 n faz sentido...
        // qualquer opcao de numero 4>2 4>3 etc" -- not offered at all, not
        // just greyed.
        if (target <= row)
            continue;

        // Always offered, even if another row already feeds this target --
        // that's a merge (SignalGraph sums every row that feeds a given
        // one), not a conflict. No longer restricted to "whichever row got
        // there first" now that the engine can actually mix them.
        const bool alreadyOn = routing.toRows[(size_t) target];
        menu.addItem (rowItemBase + target, "Line " + juce::String (target + 1), true, alreadyOn);
    }

    constexpr int editItem = 99;
    if (routing.feedsAnything())
    {
        menu.addSeparator();
        menu.addItem (editItem, "Levels / phase / crossover...");
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withStandardItemHeight (touch::minTapTarget),
        [this, row, outputCount = outputNames.size()] (int result)
        {
            if (result <= 0)
                return;

            if (result == editItem)
            {
                showRowRouteEditor (row);
                return;
            }

            auto& r = rowRouting[(size_t) row];

            if (result == 1)
            {
                r.deviceOutputs.clear();
                r.toRows.fill (false);
                r.rowLinks.fill ({});
            }
            else if (result >= rowItemBase)
            {
                const int target = result - rowItemBase;
                const bool nowOn = ! r.toRows[(size_t) target];
                r.toRows[(size_t) target] = nowOn;
                r.rowLinks[(size_t) target] = {}; // a re-made link starts at unity

                // The target now has a source; a device input on top of it
                // would be a second one (see showRowInputMenu()).
                if (nowOn)
                    rowRouting[(size_t) target].inputChannel = -1;
            }
            else if ((result - 2) / 3 < outputCount)
            {
                const int pair = ((result - 2) / 3) * 2;
                const auto channels = (OutputRoute::Channels) ((result - 2) % 3);
                // A toggle like the row entries: outputs add up (an output
                // split), tapping a ticked one removes just that one.
                r.toggleDeviceOutput ({ pair, channels });
                if (! r.deviceOutputs.empty())
                    audioEngine.setOutputChannelPair (r.deviceOutputs.front().pairStart);
            }

            refreshRowEndpoints();
            rebuildSignalGraph();
            layoutChain();
        });
}

namespace
{
    RouteFilter readRouteFilter (const juce::XmlElement& xml)
    {
        return { RouteFilter::typeFromString (xml.getStringAttribute ("filter", "none")),
                 juce::jlimit (10.0f, 20000.0f, (float) xml.getDoubleAttribute ("filterHz", 120.0)) };
    }
}

void MainComponent::showRowRouteEditor (int row)
{
    using Entry = RouteEditorCard::Entry;
    const auto& routing = rowRouting[(size_t) row];
    std::vector<Entry> entries;
    std::vector<int> targets; // per entry: -1 - outputIndex for an output, the target row for a link

    for (int i = 0; i < (int) routing.deviceOutputs.size(); ++i)
    {
        const auto& out = routing.deviceOutputs[(size_t) i];
        Entry e;
        const int first = out.pairStart + 1;
        switch (out.channels)
        {
            case OutputRoute::Channels::left:  e.name = "Out " + juce::String (first) + " (L)"; e.kind = Entry::Kind::monoOutput; break;
            case OutputRoute::Channels::right: e.name = "Out " + juce::String (first + 1) + " (R)"; e.kind = Entry::Kind::monoOutput; break;
            case OutputRoute::Channels::stereo: e.name = "Out " + juce::String (first) + "/" + juce::String (first + 1); break;
        }
        e.gainDb = RouteEditorCard::dbFromGain (out.gain);
        e.pan = out.pan;
        e.invert = out.invert;
        e.filter = out.filter;
        entries.push_back (e);
        targets.push_back (-1 - i);
    }

    for (int target = 0; target < numRows; ++target)
    {
        if (! routing.toRows[(size_t) target])
            continue;
        const auto& link = routing.rowLinks[(size_t) target];
        Entry e;
        e.name = "Line " + juce::String (target + 1);
        e.kind = Entry::Kind::rowLink;
        e.gainDb = RouteEditorCard::dbFromGain (link.gain);
        e.invert = link.invert;
        e.map = link.map;
        e.filter = link.filter;
        entries.push_back (e);
        targets.push_back (target);
    }

    if (entries.empty())
        return;

    overlayHost.pushOverlay (std::make_unique<RouteEditorCard> (
        "Line " + juce::String (row + 1) + " -- levels / phase / crossover", std::move (entries),
        [this, row, targets] (int index, const Entry& e)
        {
            auto& r = rowRouting[(size_t) row];
            const int t = targets[(size_t) index];
            if (t < 0)
            {
                auto& out = r.deviceOutputs[(size_t) (-1 - t)];
                out.gain = RouteEditorCard::gainFromDb (e.gainDb);
                out.pan = e.pan;
                out.invert = e.invert;
                out.filter = e.filter;
            }
            else
                r.rowLinks[(size_t) t] = { RouteEditorCard::gainFromDb (e.gainDb), e.invert, e.map, e.filter };
            rebuildSignalGraph();
        },
        [this] { overlayHost.popOverlay(); }));
}

void MainComponent::rebuildSignalGraph()
{
    // Order follows the ROW LINKS, not the flat block array: a row's blocks
    // maps 1:1 onto SignalGraph's lanes now -- each row IS a lane, in the
    // same order, so a row's routing translates directly into lane
    // configuration with no flattening/approximation needed. Real splits
    // and merges are the engine's own job now (Source/Engine/SignalGraph.h),
    // not something this function has to fake by reordering blocks.
    auto signalGraph = std::make_unique<SignalGraph>();
    signalGraph->setPipelineEnabled (audioEngine.isPerformanceMode());
    signalGraph->setSendEnabled (audioEngine.isSendMode());

    for (int row = 0; row < numRows; ++row)
    {
        const auto& routing = rowRouting[(size_t) row];

        // `blocks` is sorted by gridSlot and gridSlot == row * chainColumns +
        // col, so a row's blocks are already contiguous and in column order.
        std::vector<EffectProcessor*> rowProcessors;
        for (auto* block : blocks)
            if (block->gridSlot / chainColumns == row)
                rowProcessors.push_back (&block->processor);
        signalGraph->setLaneProcessors (row, std::move (rowProcessors));

        signalGraph->setLaneReadsDeviceInput (row, routing.inputChannel >= 0);
        signalGraph->setLaneDeviceInputChannel (row, routing.inputChannel); // each row reads its own physical input
        signalGraph->setLaneWritesDeviceOutput (row, routing.toDevice());
        for (const auto& out : routing.deviceOutputs)
            signalGraph->addLaneOutputRoute (row, out); // each row plays out of its own pairs/channels

        for (int target = 0; target < numRows; ++target)
            if (routing.toRows[(size_t) target])
                signalGraph->addLaneConnection (row, target, routing.rowLinks[(size_t) target]); // target > row always -- forward-only, enforced in showRowOutputMenu()
    }

    audioEngine.setSignalGraph (std::move (signalGraph));
}

void MainComponent::layoutChain()
{
    // chainColumns is a fixed policy (8) now -- see the member's comment --
    // and blockWidth/blockHeight/rowGap are derived in resized() from the
    // available space before this runs. Wraps into rows once a row fills
    // up, instead of growing sideways forever -- see AGENT.md's UI/UX
    // Design Philosophy (the Quad Cortex Grid reference this is modelled
    // on is a fixed grid, not a horizontally-scrolling strip).
    const int viewportWidth = juce::jmax (blockWidth, chainViewport.getWidth());

    // Each block is positioned by its OWN gridSlot now, not by its index in
    // `blocks` -- a block can sit at any grid cell you clicked (per user
    // request 2026-09-10, "ta adicionando ainda sequencialmente em vez
    // daonde eu clico"), while `blocks`/`chain` themselves stay sorted
    // ascending by gridSlot (see addEffect()/handleBlockDragEnded()), which
    // is what makes that sort order double as the actual signal processing
    // order SignalGraph reads (rebuildSignalGraph()) with no extra
    // bookkeeping.
    std::vector<juce::Rectangle<float>> bounds;
    int maxSlot = -1;

    for (auto* block : blocks)
    {
        const int row = block->gridSlot / chainColumns;
        const int col = block->gridSlot % chainColumns;
        block->setBounds (col * (blockWidth + blockGap), chainTopPadding + row * (blockHeight + rowGap), blockWidth, blockHeight);
        bounds.emplace_back (block->getBounds().toFloat());
        maxSlot = juce::jmax (maxSlot, block->gridSlot);
    }

    const int totalRows = juce::jmax (1, maxSlot / chainColumns + 1);
    // At least numRows tall even when real content doesn't fill that
    // many rows yet -- otherwise the grid's dim placeholder rows
    // (ChainContainer::paint()) would be clipped off (JUCE clips paint()
    // to the component's own bounds). Still grows past that if there's
    // genuinely more content (the scrollbar fallback).
    const int drawnRows = juce::jmax (totalRows, numRows);
    // + drawerScrollPadding: whatever the open drawer currently overlays
    // needs to stay reachable by scrolling -- see the member's comment for
    // why this has to be reapplied HERE rather than added on afterward.
    chainContainer.setSize (viewportWidth, chainTopPadding + drawnRows * (blockHeight + rowGap) - rowGap + drawerScrollPadding);
    chainContainer.setRowMetrics (chainColumns, blockWidth, blockHeight, blockGap, rowGap, chainTopPadding);
    chainContainer.setBlockBounds (std::move (bounds));

    // IN always sits at row 0; OUT sits at whichever row is currently the
    // LAST occupied one (by gridSlot, which can be sparse -- an empty row
    // below some real content still counts as "not the last occupied one"
    // even if it has nothing in it), not a single slot centred across
    // every possible row -- rows in between get a "continues" connector
    // glyph instead, drawn in paint(). Reuses
    // leftGutterColumn/rightGutterColumn/chainRowTop, which only change on
    // an actual window resize (see resized()), so this stays correct when
    // called from addEffect()/removeEffect()/handleBlockDragEnded() too --
    // none of which trigger a full resized() pass. Per user request
    // 2026-09-10 (Quad Cortex-style multi-row IN/OUT routing).
    chainUsedRows = juce::jlimit (1, numRows, totalRows);
    chainContainer.setUsedRows (chainUsedRows);

    // The rows live inside the scrolling viewport, so their endpoint tiles --
    // which sit in the gutters OUTSIDE it -- have to be offset by the same
    // scroll amount or they'd drift away from the row they belong to (the
    // connectors in paint() already do this). Per user report 2026-09-11:
    // "quando scrolamos as 4 linhas esses + e inputs tao se mexendo com o
    // scroll".
    const int scrollOffset = chainViewport.getViewPositionY();

    auto gutterRowSlot = [&] (juce::Rectangle<int> gutterColumn, int row)
    {
        return juce::Rectangle<int> (gutterColumn.getX(), chainRowTop + row * (blockHeight + rowGap) - scrollOffset,
                                      gutterColumn.getWidth(), blockHeight);
    };

    // Every row gets its own pair, not just row 0 and the last occupied one
    // -- each row is independently routable now, so each needs somewhere to
    // say so (per user request 2026-09-11, "+ no início e final de cada
    // linha").
    for (int row = 0; row < numRows; ++row)
    {
        // Tiles hug the OUTER edge of their gutter; the cable lane is the
        // strip between the tile and the first/last block, like the
        // prototype's slots padding.
        const auto leftSlot = gutterRowSlot (leftGutterColumn, row);
        const auto rightSlot = gutterRowSlot (rightGutterColumn, row);
        const auto inBounds = leftSlot.withTrimmedRight (cableLane).withSizeKeepingCentre (ioWidth, ioHeight);
        const auto outBounds = rightSlot.withTrimmedLeft (cableLane).withSizeKeepingCentre (ioWidth, ioHeight);

        rowInputBlocks[(size_t) row].setBounds (inBounds);
        rowOutputBlocks[(size_t) row].setBounds (outBounds);

        // Scrolled past the viewport's band: the row itself is clipped away
        // in there, so its endpoints would otherwise float over the top bar
        // or the footer with no row to belong to.
        const bool rowVisible = inBounds.getCentreY() > chainViewport.getY()
                                 && inBounds.getCentreY() < chainViewport.getBottom();
        rowInputBlocks[(size_t) row].setVisible (rowVisible);
        rowOutputBlocks[(size_t) row].setVisible (rowVisible);
    }

    // Where a row-to-row link crosses the grid: midway between the two rows'
    // own lines, in ChainContainer's coordinates (it draws the crossing; the
    // gutters either side are outside its bounds -- see paint()).
    std::vector<int> crossings;
    for (int row = 0; row < numRows; ++row)
    {
        const auto& routing = rowRouting[(size_t) row];

        for (int target = 0; target < numRows; ++target)
        {
            if (! routing.toRows[(size_t) target])
                continue;

            const int fromY = chainTopPadding + row * (blockHeight + rowGap) + blockHeight / 2;
            const int toY = chainTopPadding + target * (blockHeight + rowGap) + blockHeight / 2;
            const int dir = toY > fromY ? 1 : -1;
            crossings.push_back (fromY + dir * (blockHeight / 2 + rowGap / 2)); // same gap paint() uses
        }
    }
    chainContainer.setCrossings (std::move (crossings));

    repaint(); // the inter-row connector glyphs paint() draws depend on chainUsedRows
}

void MainComponent::handleBlockDragEnded (EffectBlockComponent& blockComp)
{
    if (blocks.indexOf (&blockComp) < 0)
    {
        layoutChain();
        return;
    }

    // Where it was dropped, translated back into a grid cell -- row from Y
    // now that dragging isn't locked to one row anymore, column from X,
    // same as layoutChain()'s own row/col math. Not clamped to existing
    // content -- you can drag a block onto any empty cell, same as adding
    // one there (see EffectBlockComponent::gridSlot's comment).
    const auto centre = blockComp.getBounds().getCentre();
    const int row = juce::jlimit (0, numRows - 1, centre.y / (blockHeight + rowGap));
    const int col = juce::jlimit (0, chainColumns - 1, centre.x / (blockWidth + blockGap));
    const int targetSlot = row * chainColumns + col;

    if (targetSlot != blockComp.gridSlot)
    {
        // Dropped onto an already-occupied cell -- swap slots with whatever
        // was there instead of silently refusing the drop.
        for (auto* other : blocks)
        {
            if (other != &blockComp && other->gridSlot == targetSlot)
            {
                other->gridSlot = blockComp.gridSlot;
                break;
            }
        }
        blockComp.gridSlot = targetSlot;

        // `blocks`/`chain` must stay sorted ascending by gridSlot -- that
        // sort order IS the signal processing order (see
        // rebuildSignalGraph()) -- so re-sort both, in lockstep, by the
        // same permutation rather than the old std::rotate (which only
        // made sense when "move to array index N" and "move to grid slot
        // N" were the same thing).
        std::vector<int> order ((size_t) blocks.size());
        std::iota (order.begin(), order.end(), 0);
        std::sort (order.begin(), order.end(),
                    [this] (int a, int b) { return blocks[a]->gridSlot < blocks[b]->gridSlot; });

        std::vector<std::unique_ptr<EffectProcessor>> newChain;
        newChain.reserve (chain.size());
        juce::Array<EffectBlockComponent*> newBlockOrder;
        for (int i : order)
        {
            newChain.push_back (std::move (chain[(size_t) i]));
            newBlockOrder.add (blocks[i]);
        }
        chain = std::move (newChain);

        // Snapshots store block state by chain POSITION, so the same
        // permutation has to be applied to every snapshot's block list or a
        // reorder would silently move each block's saved values onto the
        // wrong block.
        for (auto& snapshot : snapshots)
        {
            std::vector<snapshotxml::BlockSnapshot> reordered;
            reordered.reserve (snapshot.blocks.size());
            for (int i : order)
                if (i < (int) snapshot.blocks.size())
                    reordered.push_back (std::move (snapshot.blocks[(size_t) i]));
            snapshot.blocks = std::move (reordered);
        }

        blocks.clearQuick (false); // releases ownership without deleting -- newBlockOrder already holds every pointer
        for (auto* b : newBlockOrder)
            blocks.add (b);

        rebuildSignalGraph();
    }

    layoutChain(); // snaps every block, including the dragged one, back onto the clean grid
}

void MainComponent::showAddEffectMenu (int targetGridSlot)
{
    // The real picker is an OverlayHost card (category rail + tile grid + live search). It is the same every time, so it is
    // built ONCE (a few seconds after start, or here if you are faster) and shown again, instead of constructing dozens of
    // components and painting every row for the first time on each open. Categories are registry metadata
    // (EffectRegistry::categoryForKey), so the dialog needs no name table.
    if (addEffectBrowser == nullptr)
        addEffectBrowser = std::make_unique<AddEffectBrowserDialog> (registry, probeStore);

    auto* dialog = addEffectBrowser.get();
    dialog->resetForOpen();
    auto choiceMade = std::make_shared<std::atomic<bool>> (false);

    // The pop is deferred one message-loop tick: freeing a std::function's storage while it is still running
    // (tile -> grid -> dialog -> this callback) is UB. The deferred side guards on aliveFlag (the window may close before
    // the tick runs) and on the dialog still being the top card (an outside tap dismissed it: the pending choice is void).
    dialog->onEffectChosen = [this, targetGridSlot, dialog, choiceMade] (juce::String key, bool cabOn)
    {
        // The card stays on screen until the deferred pop -- a second tile tap in the same tick must not schedule a
        // second addEffect.
        if (choiceMade->exchange (true))
            return;

        juce::MessageManager::callAsync ([this, key = std::move (key), targetGridSlot, cabOn, dialog, alive = aliveFlag]
        {
            if (! alive->load() || overlayHost.topLayer() != dialog)
                return;

            overlayHost.popOverlay();
            addEffectAsync (key, targetGridSlot, cabOn ? 1 : 0);
        });
    };
    dialog->onPopOverlay = [this, dialog]
    {
        juce::MessageManager::callAsync ([this, dialog, alive = aliveFlag]
        {
            if (alive->load() && overlayHost.topLayer() == dialog)
                overlayHost.popOverlay();
        });
    };
    overlayHost.pushPersistent (*dialog);
}

juce::File MainComponent::getModelsDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("OpenGuitarMultiFx")
               .getChildFile ("models");
}

juce::File MainComponent::getPresetsDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("OpenGuitarMultiFx")
               .getChildFile ("presets");
}

void MainComponent::showSettingsPanel()
{
    // The app's one Settings screen, reached through the "..." button --
    // just login/key right now, search and download live in ParameterPanel,
    // contextual to whichever block is selected. See Tone3000Panel.h and
    // AGENT.md's UI/UX Design Philosophy for why this is a card pushed onto
    // overlayHost rather than a separate OS window.
    // Built once and shown again (a fresh build + first paint of nine pages was the slow open); the state is re-pushed below.
    if (settingsPanel == nullptr)
        settingsPanel = std::make_unique<Tone3000Panel> (tone3000, appUpdater);
    auto* panel = settingsPanel.get();
    panel->onPushOverlay = [this] (std::unique_ptr<juce::Component> c) { overlayHost.pushOverlay (std::move (c)); };
    panel->onPopOverlay  = [this] { overlayHost.popOverlay(); };
    panel->onQualityChanged = [this] (EffectRegistry::OversamplingQuality q) { applyRenderQuality (q); };
    panel->onThemeChanged = [this] (theme::Id id)
    {
        theme::setCurrent (id);
        theme::save();
        if (auto* laf = dynamic_cast<OpenGuitarMultiFxLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
            laf->applyTheme();
        // Labels/buttons cache nothing, but lookAndFeelChanged() is where
        // components re-pull colours; then one repaint of the whole tree.
        if (auto* top = getTopLevelComponent())
        {
            if (auto* window = dynamic_cast<juce::ResizableWindow*> (top))
                window->setBackgroundColour (theme::current().background);
            top->sendLookAndFeelChange();
            top->repaint();
        }
    };
    // The return value only reports whether the REQUESTED rate applied (Settings
    // shows it) -- a failed switch can still leave a device open, and timerCallback
    // re-derives audioDeviceOk from the device itself every tick regardless.
    auto* rawPanel = panel;
    panel->onSampleRateChanged = [this, rawPanel] (double rate)
    {
        const auto err = audioEngine.setSampleRate (rate);
        // The ms readout of each buffer size depends on the rate.
        rawPanel->showBufferSizes (audioEngine.getAvailableBufferSizes(), audioEngine.getCurrentBufferSize(), audioEngine.getCurrentSampleRate());
        return err;
    };
    panel->onBufferSizeChanged = [this] (int size) { return audioEngine.setBufferSize (size); };
    panel->getMidiMappings = [this] { return describeMidiMappings(); };
    panel->onRemoveMidiMapping = [this] (const MidiMappingRow& row) { removeMidiMapping (row); };
    panel->getExpressionPedalStatus = [this] (int i) { return expressionPedalStatus (i); };
    panel->onExpressionLearn = [this] (int i) { toggleExpressionLearn (i); };
    panel->onExpressionCalibrate = [this] (int i) { toggleExpressionCalibration (i); };
    panel->onExpressionLinkKnobs = [this, alive = aliveFlag] (int i)
    {
        // Close Settings after the button's click has finished (the card owns that button), then link on screen.
        juce::MessageManager::callAsync ([this, alive, i]
        {
            if (! alive->load())
                return;
            overlayHost.popOverlay();
            setExpressionLinkMode (i);
        });
    };
    panel->onExpressionClear = [this] (int i)
    {
        if (i == expressionCalibrating)
            expressionCalibrating = -1;
        expressionPedals.pedals[(size_t) i].cc = -1;
        expressionAuto[(size_t) i].reset();
        exppedal::save (expressionPedals);
    };
    panel->onExpressionEdited = [this] (int i, const exppedal::Pedal& edited)
    {
        auto& pedal = expressionPedals.pedals[(size_t) i];
        const int cc = pedal.cc; // the CC only changes through Learn/Clear
        pedal = edited;
        pedal.cc = cc;
        pedal.autoOffMs = juce::jlimit (exppedal::minAutoOffMs, exppedal::maxAutoOffMs, pedal.autoOffMs);
        if (! pedal.autoEngage)
            expressionAuto[(size_t) i].reset();
        exppedal::save (expressionPedals);
    };
    panel->onClosing = [this, alive = aliveFlag]
    {
        if (! alive->load())
            return;
        expressionLearnArmed = -1;
        expressionCalibrating = -1;
    };
    panel->setPerformanceMode (audioEngine.isPerformanceMode());
    panel->onPerformanceModeChanged = [this] (bool enabled)
    {
        audioEngine.setPerformanceMode (enabled);
        performanceModeFile().getParentDirectory().createDirectory();
        performanceModeFile().replaceWithText (enabled ? "on" : "off");
        rebuildSignalGraph(); // the new graph picks the mode up
    };
    panel->setSendMode (audioEngine.isSendMode());
    panel->onSendModeChanged = [this] (bool enabled)
    {
        audioEngine.setSendMode (enabled);
        sendModeFile().getParentDirectory().createDirectory();
        sendModeFile().replaceWithText (enabled ? "on" : "off");
        rebuildSignalGraph();
    };
    {
        const auto saved = performanceModeFile().getSiblingFile ("slow_clock.txt");
        const auto text = saved.existsAsFile() ? saved.loadFileAsString().trim() : juce::String();
        panel->setSlowClock (text == "full" ? Tone3000Panel::cpuFull : text == "max" ? Tone3000Panel::cpuMax : text.getIntValue());
    }
    panel->onSlowClockChanged = [] (int mhz)
    {
        // The thermal guard (a root service on the board) reads this file once a second and applies it.
        const auto file = performanceModeFile().getSiblingFile ("slow_clock.txt");
        file.getParentDirectory().createDirectory();
        file.replaceWithText (mhz == 416 || mhz == 780       ? juce::String (mhz)
                              : mhz == Tone3000Panel::cpuFull ? juce::String ("full")
                              : mhz == Tone3000Panel::cpuMax  ? juce::String ("max")
                                                              : juce::String ("auto"));
    };
    panel->setSystemMonitor (systemMonitor.isVisible());
    panel->onSystemMonitorChanged = [this] (bool shown) { setSystemMonitorShown (shown); };
    panel->onOpenWifi = [this] { openWifiCard(); };
    panel->onOpenBluetooth = [this] { openBluetoothCard(); };
    panel->onRetryDevice = [this, rawPanel]
    {
        const auto err = audioEngine.retryDevice();
        if (err.isEmpty() && rawPanel != nullptr)
            // Re-derive the section from the now-open device: rate
            // buttons appear and the retry action hides itself.
        {
            rawPanel->showSampleRates (audioEngine.getAvailableSampleRates(), audioEngine.getCurrentSampleRate());
            rawPanel->showBufferSizes (audioEngine.getAvailableBufferSizes(), audioEngine.getCurrentBufferSize(), audioEngine.getCurrentSampleRate());
            rawPanel->showInterface (audioEngine.describeInterface());
        }
        return err;
    };
    panel->showSampleRates (audioEngine.getAvailableSampleRates(), audioEngine.getCurrentSampleRate());
    panel->showBufferSizes (audioEngine.getAvailableBufferSizes(), audioEngine.getCurrentBufferSize(), audioEngine.getCurrentSampleRate());
    panel->showInterface (audioEngine.describeInterface());

    panel->resetForOpen();
    overlayHost.pushPersistent (*panel);
}

void MainComponent::applyRenderQuality (EffectRegistry::OversamplingQuality quality)
{
    EffectRegistry::setOversamplingQuality (quality);
    EffectRegistry::saveOversamplingQuality();

    // Same discipline as removeEffect(): the old processor is retired (the audio thread may still be running the old
    // SignalGraph on it), the new one takes its place in the same chain position and grid cell.
    EffectProcessor* newSelection = nullptr;
    bool rebuilt = false;

    for (int i = 0; i < (int) chain.size(); ++i)
    {
        const auto key = registry.keyForDisplayName (chain[(size_t) i]->getName());
        if (! registry.dependsOnOversamplingQuality (key))
            continue;

        auto fresh = registry.create (key);
        if (fresh == nullptr)
            continue;

        auto& old = chain[(size_t) i];
        if (auto state = old->getState())
            fresh->setState (*state);
        fresh->setBypassed (old->isBypassed());

        auto* raw = fresh.get();
        const int slot = blocks[i]->gridSlot;
        if (selectedProcessor == old.get())
            newSelection = raw;

        clearMidiBindingsFor (old.get());
        graveyard.push_back ({ std::move (old), juce::Time::getMillisecondCounter() });
        chain[(size_t) i] = std::move (fresh);

        auto block = std::make_unique<EffectBlockComponent> (*raw, registry.categoryColour (registry.categoryForKey (key)));
        block->gridSlot = slot;
        block->onClicked = [this, raw] { selectBlock (selectedProcessor == raw ? nullptr : raw); };
        block->onDragEnded = [this] (EffectBlockComponent& b) { handleBlockDragEnded (b); };
    block->onLongPressed = [this, raw] { showBypassPedalMenu (raw); };
        chainContainer.addAndMakeVisible (*block);
        blocks.set (i, block.release()); // deletes the old block component; its processor is alive in the graveyard
        rebuilt = true;
    }

    if (! rebuilt)
        return;

    if (newSelection != nullptr)
        selectBlock (newSelection);
    else if (selectedProcessor != nullptr)
        selectBlock (selectedProcessor); // keeps the highlight on the untouched selection

    rebuildSignalGraph();
    layoutChain();
}

void MainComponent::toggleTuner()
{
    if (tunerOverlay != nullptr)
        overlayHost.popOverlay();
    else
        showTuner();
}

void MainComponent::applyTunerMute (bool mute)
{
    if (mute && ! tunerMuted)
    {
        tunerSavedGainDb = audioEngine.getMasterGainDb();
        audioEngine.setMasterGainDb (-90.0f); // below -60 dB is a hard mute (AudioEngine::setMasterGainDb)
        tunerMuted = true;
    }
    else if (! mute && tunerMuted)
    {
        audioEngine.setMasterGainDb (tunerSavedGainDb);
        tunerMuted = false;
    }
}

void MainComponent::refreshTunerOverlay()
{
    if (tunerOverlay == nullptr)
        return;

    tunerOverlay->setMuteState (tunerSettings.muteWhileOpen);
    if (tunerMidiArmed)
        tunerOverlay->setMidiLabel ("Press the pedal...", true);
    else if (tunerSettings.cc >= 0)
        tunerOverlay->setMidiLabel ("Pedal: " + midicc::label (tunerSettings.cc), false, true);
    else
        tunerOverlay->setMidiLabel ("MIDI LEARN", false, false);
}

void MainComponent::showTuner()
{
    if (tunerOverlay != nullptr)
        return;

    auto overlay = std::make_unique<TunerOverlay>();
    overlay->getFrequencyHz = [this] { return audioEngine.getDetectedFrequencyHz(); };
    overlay->onPopOverlay = [this] { overlayHost.popOverlay(); };
    overlay->onMuteToggled = [this] (bool mute)
    {
        tunerSettings.muteWhileOpen = mute;
        tunersettings::save (tunerSettings);
        applyTunerMute (mute);
    };
    overlay->setStrobeMode (tunerSettings.strobeMode);
    overlay->onStrobeModeChanged = [this] (bool strobe)
    {
        tunerSettings.strobeMode = strobe;
        tunersettings::save (tunerSettings);
    };
    overlay->onMidiLearnTapped = [this]
    {
        if (tunerMidiArmed)
            tunerMidiArmed = false;
        else if (tunerSettings.cc >= 0)
        {
            tunerSettings.cc = -1;
            tunersettings::save (tunerSettings);
        }
        else
            tunerMidiArmed = true;
        refreshTunerOverlay();
    };
    tunerOverlay = overlay.get();
    refreshTunerOverlay();
    if (tunerSettings.muteWhileOpen)
        applyTunerMute (true);

    // The pitch analysis only runs while this overlay is up (AudioEngine::setTunerActive()): YIN's pass is the most
    // expensive single thing the app does per unit of audio, and nothing reads it otherwise.
    audioEngine.setTunerActive (true);
    overlay->onDestroyed = [this]
    {
        audioEngine.setTunerActive (false);
        applyTunerMute (false);
        tunerMidiArmed = false;
        tunerOverlay = nullptr;
    };

    overlayHost.pushOverlay (std::move (overlay));
}

void MainComponent::showLive()
{
    auto overlay = std::make_unique<LiveOverlay>();
    overlay->onClose = [this] { overlayHost.popOverlay(); };
    overlay->onTunerTapped = [this] { showTuner(); };
    overlay->onTileTapped = [this] (int slot) { pressLiveTile (slot); };
    overlay->onTileEdit = [this] (int slot) { showLiveTileMenu (slot); };
    overlay->onDestroyed = [this] { if (liveOverlay != nullptr) liveOverlay = nullptr; };
    liveOverlay = overlay.get();
    refreshLiveOverlay();
    overlayHost.pushOverlay (std::move (overlay));
}

void MainComponent::refreshLiveOverlay()
{
    if (liveOverlay == nullptr)
        return;

    const auto sceneLetter = snapshotxml::letterFor (currentSnapshot);
    const auto& snapshotName = snapshots[(size_t) currentSnapshot].name;
    liveOverlay->setPresetInfo (
        currentPresetNumber > 0 ? juce::String (currentPresetNumber) + sceneLetter : sceneLetter,
        currentPresetName.isNotEmpty() ? currentPresetName : juce::String ("No preset loaded"),
        snapshotName.isNotEmpty() ? juce::String ("Scene ") + sceneLetter + " - " + snapshotName
                                  : juce::String ("Scene ") + sceneLetter);

    std::array<LiveOverlay::TileInfo, 8> tiles;
    for (int i = 0; i < livetiles::slots; ++i)
    {
        const auto& tile = liveTiles[(size_t) i];
        auto& info = tiles[(size_t) i];

        if (tile.kind == livetiles::Kind::scene)
        {
            info.letter = snapshotxml::letterFor (tile.scene);
            info.name = snapshots[(size_t) tile.scene].name;
            info.colour = colourOfSnapshot (tile.scene);
            info.active = tile.scene == currentSnapshot && tile.scene < snapshotCount;
            info.enabled = tile.scene < snapshotCount;
        }
        else if (tile.kind == livetiles::Kind::pedal && tile.pedal != nullptr)
        {
            info.letter = "FX";
            info.name = tile.pedal->getName();
            info.colour = OpenGuitarMultiFxLookAndFeel::getAppAccentColour();
            info.active = ! tile.pedal->isBypassed();
        }
        else
        {
            info.letter = "-";
            info.name = "Empty";
            info.colour = juce::Colours::grey;
            info.enabled = false;
        }
    }
    liveOverlay->setTiles (tiles);
}

void MainComponent::pressLiveTile (int slot)
{
    if (slot < 0 || slot >= livetiles::slots)
        return;

    const auto& tile = liveTiles[(size_t) slot];
    if (tile.kind == livetiles::Kind::scene)
        selectSnapshot (tile.scene);
    else if (tile.kind == livetiles::Kind::pedal && tile.pedal != nullptr)
        toggleBypassPedal (tile.pedal); // refreshes the stage screen itself
    refreshLiveOverlay();
}

void MainComponent::showLiveTileMenu (int slot)
{
    if (slot < 0 || slot >= livetiles::slots)
        return;

    const auto current = liveTiles[(size_t) slot];
    juce::PopupMenu menu;
    menu.addSectionHeader ("Button " + juce::String (slot + 1));

    for (int s = 0; s < snapshotCount; ++s)
    {
        const auto& name = snapshots[(size_t) s].name;
        menu.addItem (100 + s, "Scene " + snapshotxml::letterFor (s) + (name.isNotEmpty() ? " - " + name : juce::String()),
                      true, current.kind == livetiles::Kind::scene && current.scene == s);
    }

    std::vector<EffectProcessor*> pedalChoices;
    juce::PopupMenu pedalMenu;
    for (auto& p : chain)
    {
        pedalMenu.addItem (200 + (int) pedalChoices.size(), p->getName(), true,
                           current.kind == livetiles::Kind::pedal && current.pedal == p.get());
        pedalChoices.push_back (p.get());
    }
    if (! pedalChoices.empty())
        menu.addSubMenu ("Effect on/off", pedalMenu);

    menu.addItem (300, "Empty", true, current.kind == livetiles::Kind::none);

    menu.showMenuAsync (juce::PopupMenu::Options(), [this, slot, pedalChoices, alive = aliveFlag] (int result)
    {
        if (! alive->load() || result == 0)
            return;

        auto& tile = liveTiles[(size_t) slot];
        if (result >= 100 && result < 108)
            tile = { livetiles::Kind::scene, result - 100, nullptr };
        else if (result >= 200 && result - 200 < (int) pedalChoices.size())
        {
            auto* target = pedalChoices[(size_t) (result - 200)];
            for (auto& p : chain)
                if (p.get() == target)
                    tile = { livetiles::Kind::pedal, 0, target };
        }
        else if (result == 300)
            tile = { livetiles::Kind::none, 0, nullptr };

        refreshLiveOverlay();
        updatePresetDisplay(); // <LiveTiles> is part of the preset: it can now be unsaved
    });
}

void MainComponent::showMasterEq()
{
    if (masterEqDialog == nullptr)
        masterEqDialog = std::make_unique<MasterEqDialog>();
    auto* dialog = masterEqDialog.get();
    dialog->setBands (audioEngine.getMasterEqBands());
    dialog->getSampleRate = [this] { return audioEngine.getCurrentSampleRate(); };
    dialog->onPopOverlay = [this] { overlayHost.popOverlay(); };
    dialog->setLimiterEnabled (audioEngine.isOutputLimiterEnabled());
    dialog->onLimiterToggled = [this] (bool enabled)
    {
        audioEngine.setOutputLimiterEnabled (enabled);
        masterBusSaveCountdown = 10;
    };
    dialog->setLowVolumeDb (audioEngine.getLowVolumeDb());
    dialog->onLowVolumeChanged = [this] (float db)
    {
        audioEngine.setLowVolumeDb (db);
        masterBusSaveCountdown = 10;
    };
    dialog->onBandsChanged = [this] (const std::vector<MasterEqBand>& bands)
    {
        audioEngine.setMasterEqBands (bands);
        masterBusSaveCountdown = 10; // debounced save in timerCallback
    };

    overlayHost.pushPersistent (*dialog);
}

void MainComponent::openOverlayForSnapshot (const juce::String& screen)
{
    if (screen.startsWith ("presets"))
    {
        showPresetsPanel();
        if (auto* browser = dynamic_cast<PresetBrowserDialog*> (overlayHost.topLayer()))
            browser->previewScreen (screen);
        return;
    }
    if (screen == "tuner")
        showTuner();
    else if (screen == "eq")
        showMasterEq();
    else if (screen == "settings")
        showSettingsPanel();
    else if (screen == "live")
        showLive();
    else if (screen == "scene")
    {
        addSnapshot (0);
        addSnapshot (0);
        selectSnapshot (0);
        showSnapshotEditor (0, -1);
    }
    else if (screen == "scene-new")
    {
        addSnapshot (currentSnapshot);
        addSnapshot (currentSnapshot);
        showSnapshotEditor (snapshotCount - 1, 0);
    }
    else if (screen == "routes")
    {
        // Row 1 on its pair, on Out 4 alone (quieter, inverted) and linked to row 2 (left half of a split).
        auto& r = rowRouting[0];
        r.toggleDeviceOutput ({ 2, OutputRoute::Channels::right, 0.5f, 0.0f, true });
        r.toRows[1] = true;
        r.rowLinks[1] = { 0.7f, false, LaneLink::ChannelMap::leftOnly, { RouteFilter::Type::highPass, 250.0f } };
        refreshRowEndpoints();
        rebuildSignalGraph();
        showRowRouteEditor (0);
    }
}

void MainComponent::showPresetsPanel()
{
    if (presetBrowser == nullptr)
        presetBrowser = std::make_unique<PresetBrowserDialog> (presetLibrary);
    auto* dialog = presetBrowser.get();
    auto* browser = dialog; // for callbacks that reopen the card's own dialogs

    dialog->getCurrentPresetName = [this] { return currentPresetName; };

    dialog->onSaveRequested = [this] (juce::String name)
    {
        if (! presets.presetExists (name) || name == currentPresetName)
        {
            savePresetAs (name);
            overlayHost.popOverlay();
            return;
        }

        overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
            "Replace preset?", "\"" + name + "\" already exists. Saving will overwrite it with the current sound.",
            juce::StringArray { "Replace", "Cancel" },
            [this, name] (int choice)
            {
                overlayHost.popOverlay(); // this card
                if (choice != 0)
                    return;
                savePresetAs (name);
                overlayHost.popOverlay(); // the list
            }, 1));
    };

    dialog->onPresetChosen = [this] (juce::String name)
    {
        overlayHost.popOverlay();
        loadPresetAskingToSave (name);
    };

    dialog->onNewRequested = [this, browser]
    {
        // The save-or-discard prompt stacks on top of the browser like
        // every other card; the refresh rides newPresetAskingToSave's
        // onReset so it runs only once the board is ACTUALLY cleared
        // (after Save/Discard too), leaving no stale highlighted tile --
        // and not at all on Cancel.
        juce::Component::SafePointer<PresetBrowserDialog> safeBrowser (browser);
        newPresetAskingToSave ([safeBrowser]
        {
            if (safeBrowser != nullptr)
                safeBrowser->refresh();
        });
    };

    dialog->onDeleteRequested = [this] (juce::String name)
    {
        overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
            "Delete preset?", "\"" + name + "\" will be deleted. This can't be undone.",
            juce::StringArray { "Delete", "Cancel" },
            [this, name] (int choice)
            {
                if (choice != 0)
                {
                    overlayHost.popOverlay();
                    return;
                }

                presets.deletePreset (name);
                if (currentPresetName == name)
                {
                    currentPresetName.clear();
                    currentPresetNumber = 0;
                    presetBaseline.reset();
                    updatePresetDisplay();
                }
                closePresetCardsAndReopenList();
            }, 1));
    };

    dialog->onRenameRequested = [this] (juce::String name)
    {
        overlayHost.pushOverlay (std::make_unique<TextPromptCard> (
            "Rename preset", name,
            [this, name] (juce::String newName)
            {
                if (newName == name)
                {
                    overlayHost.popOverlay();
                    return;
                }
                if (! presets.renamePreset (name, newName))
                {
                    overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
                        "Can't rename", "A preset called \"" + newName + "\" already exists.",
                        juce::StringArray { "OK" }, [this] (int) { overlayHost.popOverlay(); }));
                    return;
                }
                if (currentPresetName == name)
                {
                    currentPresetName = newName;
                    updatePresetDisplay();
                }
                closePresetCardsAndReopenList();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    dialog->onDuplicateRequested = [this] (juce::String name)
    {
        overlayHost.pushOverlay (std::make_unique<TextPromptCard> (
            "Duplicate preset", name + " copy",
            [this, name] (juce::String newName)
            {
                if (! presets.duplicatePreset (name, newName))
                {
                    overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
                        "Can't duplicate", "A preset called \"" + newName + "\" already exists.",
                        juce::StringArray { "OK" }, [this] (int) { overlayHost.popOverlay(); }));
                    return;
                }
                // The copy is a different preset: it keeps the tags but must
                // not inherit the original's bank slot or setlist seats.
                presetLibrary.clearMemberships (newName);
                closePresetCardsAndReopenList();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    dialog->onEditTagsRequested = [this] (juce::String name)
    {
        juce::StringArray current;
        for (auto& e : presetLibrary.entries())
            if (e.name == name)
                current = e.tags;

        overlayHost.pushOverlay (std::make_unique<TextPromptCard> (
            "Tags for \"" + name + "\" (comma separated)", current.joinIntoString (", "),
            [this, name] (juce::String text)
            {
                juce::StringArray tags;
                tags.addTokens (text, ",", "");
                tags.trim();
                tags.removeEmptyStrings();
                presetLibrary.setTags (name, tags);
                closePresetCardsAndReopenList();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    dialog->onNewSetlistRequested = [this] (juce::String presetName)
    {
        overlayHost.pushOverlay (std::make_unique<TextPromptCard> (
            "New setlist", "",
            [this, presetName] (juce::String setlistName)
            {
                presetLibrary.addToSetlist (presetName, setlistName);
                closePresetCardsAndReopenList();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    dialog->onRenameSetlistRequested = [this] (juce::String setlistName)
    {
        overlayHost.pushOverlay (std::make_unique<TextPromptCard> (
            "Rename setlist", setlistName,
            [this, setlistName] (juce::String newName)
            {
                if (newName == setlistName)
                {
                    overlayHost.popOverlay();
                    return;
                }
                if (! presetLibrary.renameSetlist (setlistName, newName))
                {
                    overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
                        "Can't rename", "A setlist called \"" + newName + "\" already exists.",
                        juce::StringArray { "OK" }, [this] (int) { overlayHost.popOverlay(); }));
                    return;
                }
                closePresetCardsAndReopenList();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    dialog->onDeleteSetlistRequested = [this] (juce::String setlistName)
    {
        overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
            "Delete setlist?", "\"" + setlistName + "\" will be removed. The presets in it stay saved.",
            juce::StringArray { "Delete", "Cancel" },
            [this, setlistName] (int choice)
            {
                overlayHost.popOverlay();
                if (choice != 0)
                    return;
                presetLibrary.deleteSetlist (setlistName);
                closePresetCardsAndReopenList();
            }, 1));
    };

    // Stepping keeps the browser open -- it's the performance action the
    // whole setlist mode exists for (the foot-switch up/down equivalent). The
    // refresh has to wait for the load to actually happen: with unsaved edits
    // the target only loads once the Save/Discard prompt resolves, and the
    // browser can meanwhile be closed -- hence the SafePointer, not raw `browser`.
    dialog->onStepSetlist = [this, browser] (juce::String setlistName, int delta)
    {
        const auto target = presetLibrary.stepSetlist (setlistName, currentPresetName, delta);
        if (target.isEmpty())
            return;
        juce::Component::SafePointer<PresetBrowserDialog> safeBrowser (browser);
        loadPresetAskingToSave (target, [safeBrowser]
        {
            if (safeBrowser != nullptr)
                safeBrowser->refresh();
        });
    };

    dialog->onPopOverlay = [this] { overlayHost.popOverlay(); };

    // The constructor's refresh() ran before getCurrentPresetName was wired,
    // so rebuild once more now that every callback exists -- otherwise the
    // loaded preset's tile opens unhighlighted.
    dialog->refresh();
    overlayHost.pushPersistent (*dialog);
}

void MainComponent::closePresetCardsAndReopenList()
{
    // Pops the card(s) on top AND the list under them, then shows a fresh list -- the simplest way to reflect a
    // delete/rename/duplicate. The list is the bottom of this stack: presets are only reached from the badge.
    while (! overlayHost.isEmpty())
        overlayHost.popOverlay();
    showPresetsPanel();
}

void MainComponent::loadPresetAskingToSave (const juce::String& name, std::function<void()> onLoaded)
{
    if (! isPresetDirty())
    {
        loadPresetByName (name);
        if (onLoaded)
            onLoaded();
        return;
    }

    overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
        "Unsaved changes", "\"" + currentPresetName + "\" has changes that aren't saved.",
        juce::StringArray { "Save", "Discard", "Cancel" },
        [this, name, onLoaded = std::move (onLoaded)] (int choice)
        {
            overlayHost.popOverlay();
            if (choice == 2)
                return;
            if (choice == 0)
                savePresetAs (currentPresetName);
            loadPresetByName (name);
            if (onLoaded)
                onLoaded();
        }, 2));
}

void MainComponent::newPreset()
{
    undoHistory.clear();
    // Back to the state the app launches in: an empty <Preset/> runs the same
    // teardown path a preset load does -- the chain retires through the
    // graveyard/spillover discipline, snapshots and MIDI bindings reset.
    applyPresetXml (juce::XmlElement ("Preset"));
    // ...except routing: applyPresetXml leaves every row unfed (RowRouting{})
    // when the XML has no <Routing>, while a fresh board wires row 0
    // device-in -> device-out like the constructor does.
    rowRouting[0].inputChannel = audioEngine.getInputChannel();
    rowRouting[0].deviceOutputs = { { audioEngine.getOutputChannelPair(), OutputRoute::Channels::stereo } };
    refreshRowEndpoints();
    // applyPresetXml already rebuilt the graph on the empty routing -- rebuild
    // again or the fresh board's row-0 device in->out link stays UI-only and
    // the board passes silence until some other action rebuilds it.
    rebuildSignalGraph();
    currentPresetName.clear();
    currentPresetNumber = 0;
    // Empty name -> capturePresetBaseline() stores nullptr, so an unnamed
    // chain is never "dirty" -- exactly like the launch state.
    capturePresetBaseline();
    updatePresetDisplay();
}

void MainComponent::newPresetAskingToSave (std::function<void()> onReset)
{
    if (! isPresetDirty())
    {
        newPreset();
        if (onReset)
            onReset();
        return;
    }

    overlayHost.pushOverlay (std::make_unique<ChoiceCard> (
        "Unsaved changes", "\"" + currentPresetName + "\" has changes that aren't saved.",
        juce::StringArray { "Save", "Discard", "Cancel" },
        [this, onReset = std::move (onReset)] (int choice)
        {
            overlayHost.popOverlay();
            if (choice == 2)
                return;
            if (choice == 0)
                savePresetAs (currentPresetName);
            newPreset();
            if (onReset)
                onReset();
        }, 2));
}

void MainComponent::capturePresetBaseline()
{
    presetBaseline = currentPresetName.isNotEmpty() ? buildPresetXml() : nullptr;
    presetDirty = false;
}

bool MainComponent::isPresetDirty() const
{
    return presetBaseline != nullptr
           && ! dirtyCompareForm (*buildPresetXml())->isEquivalentTo (dirtyCompareForm (*presetBaseline).get(), false);
}

void MainComponent::loadPresetByName (const juce::String& name)
{
    if (auto xml = presets.loadPreset (name))
    {
        applyPresetXml (*xml);
        currentPresetName = name;
        currentPresetNumber = xml->getIntAttribute ("number", 0);
        capturePresetBaseline();
        undoHistory.clear(); // a fresh preset starts a fresh history: undo must not put the old board under the new name
        updatePresetDisplay();
    }
}

void MainComponent::stepPresetBy (int delta)
{
    const auto entries = presetLibrary.entries();
    if (entries.empty())
        return;

    int index = -1;
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].name == currentPresetName)
        {
            index = i;
            break;
        }

    if (index < 0 && currentPresetNumber > 0)
        for (int i = 0; i < (int) entries.size(); ++i)
            if (entries[(size_t) i].number == currentPresetNumber)
            {
                index = i;
                break;
            }

    const int size = (int) entries.size();
    const int next = index < 0 ? (delta > 0 ? 0 : size - 1)
                               : (index + delta % size + size) % size;
    loadPresetAskingToSave (entries[(size_t) next].name);
}

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    handleMidiMessage (message, false);
}

void MainComponent::handleMidiMessage (const juce::MidiMessage& message, bool bluetooth)
{
    // Both branches below hop to the message thread via callAsync before
    // touching anything -- this callback runs on JUCE's own MIDI thread,
    // and both loadPresetByName() (file I/O, chain/UI mutation) and
    // handleMidiCc() (parameter/binding-map mutation) need the message
    // thread. `alive` guards against either firing after MainComponent has
    // already been destroyed.
    if (message.isProgramChange())
    {
        // MIDI Program Change is 0-127; preset numbers start at 1 (see
        // PresetManager::nextAvailableNumber()'s "1 if there are none
        // yet"), so PC 0 maps to preset 1 -- "Patch 1" on a foot
        // controller landing on the first preset is the intuitive
        // mapping, not an off-by-one.
        const int presetNumber = message.getProgramChangeNumber() + 1;

        juce::MessageManager::callAsync ([this, presetNumber, alive = aliveFlag]
        {
            if (! alive->load())
                return;

            const auto name = presets.nameForNumber (presetNumber);
            if (name.isNotEmpty())
                loadPresetByName (name);
        });
    }
    else if (message.isController())
    {
        const int ccNumber = midicc::key (message.getControllerNumber(), bluetooth); // a BT CC is its own binding
        const int ccValue = message.getControllerValue();

        juce::MessageManager::callAsync ([this, ccNumber, ccValue, alive = aliveFlag]
        {
            if (alive->load())
                handleMidiCc (ccNumber, ccValue);
        });
    }
}

void MainComponent::selectSnapshot (int index)
{
    if (index < 0 || index >= snapshotCount || index == currentSnapshot)
        return;

    // Recall semantics (docs/PresetsAndSnapshots.md): edits made in the
    // outgoing snapshot stay stored in it -- write the live state back
    // BEFORE loading the incoming one, so a knob tweak survives the
    // round-trip away and back even if the preset is never saved.
    storeCurrentSnapshot();

    // Params + bypass flags only, written into the SAME processors -- the
    // graph is never rebuilt, so delay/reverb tails keep ringing through
    // the switch and every enable/disable rides processWithBypass()'s
    // crossfade + trails exactly like a hand-toggled bypass.
    const auto& target = snapshots[(size_t) index];
    for (int i = 0; i < (int) chain.size() && i < (int) target.blocks.size(); ++i)
        snapshotxml::applyBlock (*chain[(size_t) i], target.blocks[(size_t) i]);

    currentSnapshot = index;

    // A pure snapshot switch isn't an unsaved preset change, and none is
    // flagged: isPresetDirty()'s compare form excludes exactly the parts
    // a switch moves (`current` + the live <Block> mirror), while real
    // edits still differ inside <Snapshots> -- see dirtyCompareForm().
    updatePresetDisplay();
}

void MainComponent::showSnapshotMenu (int index)
{
    showSnapshotEditor (juce::jlimit (0, snapshotCount - 1, index), -1);
}

// The scene editor card (docs/ui/prototype.html, page "snap"). `newFromScene` >= 0 means the scene was just made by
// the "+" cell as a copy of that scene: the card then offers "Start from" and a Cancel that drops it again.
void MainComponent::showSnapshotEditor (int index, int newFromScene)
{
    const bool isNew = newFromScene >= 0;
    auto source = std::make_shared<int> (newFromScene);

    SnapshotEditorCard::Actions actions;

    actions.getState = [this, index, source]
    {
        SnapshotEditorCard::State st;
        st.index = index;
        st.name = snapshots[(size_t) index].name;
        st.colour = colourOfSnapshot (index);
        st.usingDefaultColour = snapshots[(size_t) index].colour.isEmpty();
        st.sourceIndex = *source;
        for (int i = 0; i < snapshotCount; ++i)
            st.scenes.push_back ({ snapshotxml::letterFor (i), snapshots[(size_t) i].name, colourOfSnapshot (i) });
        return st;
    };

    actions.onClose = [this]
    {
        overlayHost.popOverlay();
        if (sceneMidiArmed != scenemidi::noAction)
        {
            sceneMidiArmed = scenemidi::noAction; // leaving the card cancels a pending Learn
            refreshScenePedalDisplay();
        }
    };

    actions.onCancelNew = [this, index, source]
    {
        const int back = *source, dropped = index; // the pop below destroys this lambda's captures
        overlayHost.popOverlay();
        removeSnapshot (dropped);
        selectSnapshot (juce::jlimit (0, snapshotCount - 1, back));
    };

    actions.onNameChanged = [this, index] (juce::String newName)
    {
        snapshots[(size_t) index].name = newName;
        updatePresetDisplay();
    };

    actions.onColourChosen = [this, index] (juce::Colour colour)
    {
        // Picking the slot's own default hue keeps the "default" state (the
        // empty string) instead of freezing the same colour in as an
        // override that would no longer follow the palette.
        snapshots[(size_t) index].colour = colour == snapshotxml::defaultColourFor (index)
                                               ? juce::String()
                                               : colour.toString();
        updatePresetDisplay();
    };

    actions.onCustomColour = [this, index]
    {
        overlayHost.pushOverlay (std::make_unique<ColourPickerCard> (
            "Colour for scene " + snapshotxml::letterFor (index), colourOfSnapshot (index),
            [this, index] (juce::Colour colour)
            {
                snapshots[(size_t) index].colour = colour.toString();
                overlayHost.popOverlay();
                updatePresetDisplay();
            },
            [this] { overlayHost.popOverlay(); }));
    };

    actions.ccFor = [this] (int action) { return sceneMidi.ccFor (action); };
    actions.pedalArmed = [this] (int action) { return sceneMidiArmed == action; };
    actions.onTogglePedal = [this] (int action) { toggleScenePedal (action); };

    actions.onStartFrom = [this, index, source] (int from)
    {
        *source = from;
        copySnapshot (from, index);
    };

    actions.onCopyTo = [this, index] (int target) { copySnapshot (index, target); };

    actions.onRemove = [this, index]
    {
        const int removed = index; // the pop below destroys this lambda's captures
        overlayHost.popOverlay();
        removeSnapshot (removed);
    };

    overlayHost.pushOverlay (std::make_unique<SnapshotEditorCard> (isNew, std::move (actions)));
}

void MainComponent::addSnapshot (int source)
{
    if (snapshotCount >= snapshotxml::maxSnapshots || source < 0 || source >= snapshotCount)
        return;

    if (source == currentSnapshot)
        storeCurrentSnapshot(); // the live chain IS the source's latest state (Recall)

    const int added = snapshotCount++;
    auto& slot = snapshots[(size_t) added];
    slot = {}; // no leftover name / colour from a scene removed earlier
    slot.blocks = snapshots[(size_t) source].blocks;
    selectSnapshot (added);
}

void MainComponent::addSnapshotAndEdit (int source)
{
    if (snapshotCount >= snapshotxml::maxSnapshots)
        return;

    addSnapshot (source);
    showSnapshotEditor (snapshotCount - 1, source);
}

void MainComponent::removeSnapshot (int index)
{
    if (snapshotCount <= 1 || index < 0 || index >= snapshotCount)
        return;

    storeCurrentSnapshot();
    for (int i = index; i + 1 < snapshotCount; ++i)
        snapshots[(size_t) i] = std::move (snapshots[(size_t) i + 1]);
    snapshots[(size_t) --snapshotCount] = {};
    normaliseSnapshots();

    // The live scene keeps sounding unless it was the one removed; then the one before it (or the new A) takes over.
    const bool removedLive = index == currentSnapshot;
    if (currentSnapshot > index || (removedLive && currentSnapshot > 0))
        --currentSnapshot;
    if (removedLive)
        for (int i = 0; i < (int) chain.size() && i < (int) snapshots[(size_t) currentSnapshot].blocks.size(); ++i)
            snapshotxml::applyBlock (*chain[(size_t) i], snapshots[(size_t) currentSnapshot].blocks[(size_t) i]);

    updatePresetDisplay();
}

void MainComponent::toggleScenePedal (int action)
{
    if (sceneMidi.ccFor (action) >= 0)
    {
        sceneMidi.clearAction (action);
        scenemidi::save (sceneMidi);
        sceneMidiArmed = scenemidi::noAction;
    }
    else if (sceneMidiArmed == action)
    {
        sceneMidiArmed = scenemidi::noAction;
    }
    else
    {
        sceneMidiArmed = action;
        midiLearnArmedParam = nullptr; // one learn at a time
        bypassPedalArmed = nullptr;
    }

    refreshScenePedalDisplay();
}

void MainComponent::refreshScenePedalDisplay()
{
    std::array<int, snapshotxml::maxSnapshots> ccs;
    for (int i = 0; i < snapshotxml::maxSnapshots; ++i)
        ccs[(size_t) i] = sceneMidi.ccFor (i);
    snapshotBar.setPedalCcs (ccs);

    juce::String caption;
    if (sceneMidiArmed != scenemidi::noAction)
    {
        const auto what = sceneMidiArmed == scenemidi::nextScene     ? juce::String ("NEXT scene")
                        : sceneMidiArmed == scenemidi::previousScene ? juce::String ("PREVIOUS scene")
                                                                     : "scene " + snapshotxml::letterFor (sceneMidiArmed);
        caption = "press the footswitch for " + what + " ...";
    }
    snapshotBar.setCaptionOverride (caption);

    // A footswitch learned (or a Learn cancelled) while the scene card is open shows there at once.
    if (auto* card = dynamic_cast<SnapshotEditorCard*> (overlayHost.topLayer()))
        card->refresh();
}

void MainComponent::freeCcForLearning (int cc, bool learningKnob)
{
    if (const int pedal = expressionPedals.indexForCc (cc); pedal >= 0 && ! learningKnob)
    {
        expressionPedals.pedals[(size_t) pedal].cc = -1;
        expressionAuto[(size_t) pedal].reset();
        exppedal::save (expressionPedals);
    }
    if (tunerSettings.cc == cc)
    {
        tunerSettings.cc = -1;
        tunersettings::save (tunerSettings);
        refreshTunerOverlay();
    }
    if (tunerSettings.tapCc == cc)
    {
        tunerSettings.tapCc = -1;
        tunersettings::save (tunerSettings);
        refreshTapPedal();
    }
    // A pedal CC collects knobs; any other CC drives exactly one, so learning onto it replaces what was there.
    if (! (learningKnob && expressionPedals.indexForCc (cc) >= 0))
        midiCcBindings.erase (cc);
    bypassPedals.erase (cc);
    if (sceneMidi.hasCc (cc))
    {
        sceneMidi.clearCc (cc);
        scenemidi::save (sceneMidi);
        refreshScenePedalDisplay();
    }
}

juce::String MainComponent::describeBlock (const EffectProcessor* processor) const
{
    if (processor == nullptr)
        return {};

    const juce::String name (processor->getName());
    int sameName = 0, ordinal = 0;
    for (auto& p : chain)
        if (name == p->getName())
        {
            ++sameName;
            if (p.get() == processor)
                ordinal = sameName;
        }
    return sameName > 1 ? name + " #" + juce::String (ordinal) : name;
}

EffectProcessor* MainComponent::processorOwning (const juce::AudioParameterFloat* param) const
{
    for (auto& p : chain)
        if (auto* group = p->getParameters())
            for (auto* candidate : group->getParameters (true))
                if (candidate == param)
                    return p.get();
    return nullptr;
}

std::vector<MidiMappingRow> MainComponent::describeMidiMappings() const
{
    std::vector<MidiMappingRow> rows;
    const auto add = [this, &rows] (MidiMappingRow::Kind kind, int cc, const juce::String& type,
                                    const juce::String& target, bool perPreset)
    {
        MidiMappingRow row;
        row.kind = kind;
        row.cc = cc;
        row.source = midicc::label (cc);
        if (const int pedal = expressionPedals.indexForCc (cc); pedal >= 0)
            row.source << " - EXP " << (pedal + 1);
        row.type = type;
        row.target = target;
        row.perPreset = perPreset;
        rows.push_back (row);
    };

    for (auto& [cc, param] : midiCcBindings)
    {
        const auto* owner = processorOwning (param);
        add (MidiMappingRow::Kind::knob, cc, "Knob",
             (owner != nullptr ? describeBlock (owner) + " - " : juce::String()) + param->getName (64), true);
        rows.back().ref = param;
    }
    for (auto& [cc, processor] : bypassPedals)
        add (MidiMappingRow::Kind::blockOnOff, cc, "Block on/off", describeBlock (processor), true);

    for (int action = scenemidi::previousScene; action < snapshotxml::maxSnapshots; ++action)
        if (const int cc = sceneMidi.ccFor (action); cc >= 0)
            add (MidiMappingRow::Kind::scene, cc, "Scene footswitch",
                 action == scenemidi::nextScene     ? juce::String ("Next scene")
                 : action == scenemidi::previousScene ? juce::String ("Previous scene")
                                                      : "Scene " + snapshotxml::letterFor (action),
                 false);

    if (tunerSettings.cc >= 0)
        add (MidiMappingRow::Kind::tuner, tunerSettings.cc, "Tuner", "Open / close the tuner", false);

    std::sort (rows.begin(), rows.end(), [] (const auto& a, const auto& b) { return a.cc < b.cc; });
    return rows;
}

void MainComponent::removeMidiMapping (const MidiMappingRow& row)
{
    switch (row.kind)
    {
        case MidiMappingRow::Kind::knob:
            for (auto [it, end] = midiCcBindings.equal_range (row.cc); it != end; ++it)
                if (it->second == row.ref)
                {
                    midiCcBindings.erase (it);
                    break;
                }
            break;
        case MidiMappingRow::Kind::blockOnOff:
            bypassPedals.erase (row.cc);
            refreshBypassPedalDisplay();
            break;
        case MidiMappingRow::Kind::scene:
            sceneMidi.clearCc (row.cc);
            scenemidi::save (sceneMidi);
            refreshScenePedalDisplay();
            break;
        case MidiMappingRow::Kind::tuner:
            if (tunerSettings.cc == row.cc)
            {
                tunerSettings.cc = -1;
                tunersettings::save (tunerSettings);
                refreshTunerOverlay();
            }
            break;
    }
}

ExpressionPedalStatus MainComponent::expressionPedalStatus (int index) const
{
    ExpressionPedalStatus status;
    if (index < 0 || index >= exppedal::numPedals)
        return status;

    status.pedal = expressionPedals.pedals[(size_t) index];
    status.lastRaw = status.pedal.isAssigned() ? expressionLastRaw[(size_t) index] : -1;
    status.learning = expressionLearnArmed == index;
    status.calibrating = expressionCalibrating == index;
    if (status.calibrating && expressionCalibrator.highest() >= 0)
    {
        status.calibrationLow = expressionCalibrator.lowest();
        status.calibrationHigh = expressionCalibrator.highest();
    }

    if (status.pedal.isAssigned())
    {
        juce::StringArray knobs;
        for (auto [it, end] = midiCcBindings.equal_range (status.pedal.cc); it != end; ++it)
        {
            const auto* owner = processorOwning (it->second);
            knobs.add ((owner != nullptr ? describeBlock (owner) + " - " : juce::String()) + it->second->getName (64));
        }
        status.drives = knobs.joinIntoString (", ");
    }
    return status;
}

std::vector<ParameterPanel::PedalLink> MainComponent::pedalLinksFor (juce::AudioParameterFloat* param) const
{
    std::vector<ParameterPanel::PedalLink> links;
    for (int i = 0; i < exppedal::numPedals; ++i)
    {
        const auto& pedal = expressionPedals.pedals[(size_t) i];
        if (! pedal.isAssigned())
            continue;
        ParameterPanel::PedalLink link;
        link.pedal = i;
        link.label = "EXP " + juce::String (i + 1);
        for (auto [it, end] = midiCcBindings.equal_range (pedal.cc); it != end; ++it)
            link.linked = link.linked || it->second == param;
        links.push_back (link);
    }
    return links;
}

void MainComponent::toggleExpressionLink (juce::AudioParameterFloat* param, int pedal)
{
    if (param == nullptr || pedal < 0 || pedal >= exppedal::numPedals || processorOwning (param) == nullptr)
        return;
    const int cc = expressionPedals.pedals[(size_t) pedal].cc;
    if (cc < 0)
        return;

    bool wasLinked = false;
    for (auto it = midiCcBindings.begin(); it != midiCcBindings.end();)
    {
        if (it->second != param)
        {
            ++it;
            continue;
        }
        wasLinked = wasLinked || it->first == cc;
        it = midiCcBindings.erase (it);
    }
    if (! wasLinked)
    {
        // The knob jumps to where the pedal is now, so what you hear matches the pedal from the first tap.
        midiCcBindings.emplace (cc, param);
        if (const int raw = expressionLastRaw[(size_t) pedal]; raw >= 0)
            *param = param->getNormalisableRange().convertFrom0to1 (expressionPedals.pedals[(size_t) pedal].shape (raw));
    }
}

/** The strip across the top while knobs are being linked to a pedal: says what is going on and holds Done. */
class MainComponent::LinkBanner : public juce::Component
{
public:
    LinkBanner()
    {
        addAndMakeVisible (doneButton);
        doneButton.onClick = [this] { if (onDone) onDone(); };
    }

    void setText (juce::String title, juce::String detail)
    {
        if (title == heading && detail == subtitle)
            return;
        heading = std::move (title);
        subtitle = std::move (detail);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = theme::current();
        const auto accent = OpenGuitarMultiFxLookAndFeel::getAppAccentColour();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.surface);
        g.fillRoundedRectangle (r, t.radius);
        g.setColour (accent);
        g.drawRoundedRectangle (r.reduced (1.0f), t.radius, 2.0f);

        auto text = getLocalBounds().reduced (20, 8);
        text.removeFromRight (doneButton.getWidth() + 16);
        g.setColour (accent);
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText (heading, text.removeFromTop (text.getHeight() / 2), juce::Justification::bottomLeft);
        g.setColour (t.textMuted);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (subtitle, text, juce::Justification::topLeft);
    }

    void resized() override
    {
        doneButton.setBounds (getLocalBounds().reduced (10).removeFromRight (120));
    }

    std::function<void()> onDone;

private:
    juce::String heading, subtitle;
    juce::TextButton doneButton { "Done" };
};

void MainComponent::setExpressionLinkMode (int pedal)
{
    if (pedal >= 0 && ! expressionPedals.pedals[(size_t) pedal].isAssigned())
        pedal = -1;
    expressionLinkMode = pedal;

    if (linkBanner == nullptr)
    {
        linkBanner = std::make_unique<LinkBanner>();
        addChildComponent (*linkBanner);
        linkBanner->onDone = [this] { setExpressionLinkMode (-1); };
    }

    if (pedal >= 0)
    {
        cancelOtherLearning();
        // Nothing to tap until a block is open: start on the first one in the chain.
        if (selectedProcessor == nullptr && ! chain.empty())
            selectBlock (chain.front().get());
    }

    parameterPanel.setPedalLinkMode (pedal);
    linkBanner->setVisible (pedal >= 0);
    if (pedal >= 0)
    {
        linkBanner->toFront (false);
        overlayHost.toFront (false); // a card opened on top still covers the banner
    }
    resized();
}

void MainComponent::refreshTapPedal()
{
    footerBar.setTapPedal (tunerSettings.tapCc, tapMidiArmed);
}

void MainComponent::cancelOtherLearning()
{
    if (tapMidiArmed)
    {
        tapMidiArmed = false;
        refreshTapPedal();
    }
    midiLearnArmedParam = nullptr;
    bypassPedalArmed = nullptr;
    if (sceneMidiArmed != scenemidi::noAction)
    {
        sceneMidiArmed = scenemidi::noAction;
        refreshScenePedalDisplay();
    }
    if (tunerMidiArmed)
    {
        tunerMidiArmed = false;
        refreshTunerOverlay();
    }
}

void MainComponent::toggleExpressionLearn (int index)
{
    if (index < 0 || index >= exppedal::numPedals)
        return;
    if (expressionLearnArmed == index)
    {
        expressionLearnArmed = -1;
        return;
    }
    cancelOtherLearning();
    expressionCalibrating = -1;
    expressionLearnArmed = index;
}

void MainComponent::toggleExpressionCalibration (int index)
{
    if (index < 0 || index >= exppedal::numPedals || ! expressionPedals.pedals[(size_t) index].isAssigned())
        return;

    if (expressionCalibrating == index)
    {
        // A pedal that was not moved keeps its old calibration rather than collapsing to one point.
        if (expressionCalibrator.finish (expressionPedals.pedals[(size_t) index]))
            exppedal::save (expressionPedals);
        expressionCalibrating = -1;
        return;
    }

    expressionLearnArmed = -1;
    expressionCalibrating = index;
    expressionCalibrator.begin();
}

void MainComponent::setExpressionBlocksOn (int index, bool on)
{
    const auto& pedal = expressionPedals.pedals[(size_t) index];
    bool changed = false;
    for (auto& [cc, param] : midiCcBindings)
    {
        if (cc != pedal.cc)
            continue;
        if (auto* processor = processorOwning (param); processor != nullptr && processor->isBypassed() == on)
        {
            processor->setBypassed (! on);
            changed = true;
        }
    }
    if (changed)
    {
        for (auto* block : blocks)
            block->repaint();
        refreshLiveOverlay();
    }
}

void MainComponent::showBypassPedalMenu (EffectProcessor* processor)
{
    int boundCc = -1;
    for (auto& [cc, bound] : bypassPedals)
        if (bound == processor)
            boundCc = cc;

    juce::PopupMenu menu;
    menu.addSectionHeader (processor->getName());
    menu.addItem (1, boundCc >= 0 ? "Clear pedal (" + midicc::label (boundCc) + ")" : "Learn pedal (on/off)",
                  true, bypassPedalArmed == processor);
    if (bypassPedalArmed != nullptr && bypassPedalArmed != processor)
        menu.addItem (2, "Cancel learning");

    juce::Component* target = nullptr;
    for (auto* block : blocks)
        if (&block->processor == processor)
            target = block;

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target)
                                                   .withStandardItemHeight (touch::minTapTarget),
                        [this, processor, boundCc, alive = aliveFlag] (int result)
    {
        if (! alive->load() || result == 0)
            return;

        // The processor can be removed while the menu is open; only act if it is still in the chain.
        const bool stillThere = std::any_of (chain.begin(), chain.end(),
                                             [processor] (const auto& p) { return p.get() == processor; });
        if (! stillThere)
            return;

        if (result == 2)
        {
            bypassPedalArmed = nullptr;
        }
        else if (boundCc >= 0)
        {
            bypassPedals.erase (boundCc);
            bypassPedalArmed = nullptr;
        }
        else if (bypassPedalArmed == processor)
        {
            bypassPedalArmed = nullptr;
        }
        else
        {
            bypassPedalArmed = processor;
            midiLearnArmedParam = nullptr; // one learn at a time
            if (sceneMidiArmed != scenemidi::noAction)
            {
                sceneMidiArmed = scenemidi::noAction;
                refreshScenePedalDisplay();
            }
        }
    });
}

void MainComponent::toggleBypassPedal (EffectProcessor* processor)
{
    // Never touch a pointer that has left the chain (removed/replaced blocks are dropped from the map, this is the
    // belt to that pair of braces).
    for (auto* block : blocks)
        if (&block->processor == processor)
        {
            processor->setBypassed (! processor->isBypassed());
            block->repaint();
            refreshLiveOverlay();
            return;
        }
}

void MainComponent::refreshBypassPedalDisplay()
{
    for (auto* block : blocks)
    {
        int cc = -1;
        for (auto& [boundCc, bound] : bypassPedals)
            if (bound == &block->processor)
                cc = boundCc;
        block->setPedal (cc, bypassPedalArmed == &block->processor);
    }
}

juce::Colour MainComponent::colourOfSnapshot (int index) const
{
    const auto& hex = snapshots[(size_t) index].colour;
    return hex.isNotEmpty() ? juce::Colour::fromString (hex) : snapshotxml::defaultColourFor (index);
}

void MainComponent::applySnapshotAccent()
{
    const auto colour = colourOfSnapshot (currentSnapshot);

    // The app's primary colour tracks the live snapshot ("a cor principal
    // tbm pode estar atrelada ao snapshot q estarmos"): knob fill, scrollbar
    // thumbs, button borders that have no per-effect override, popup
    // highlight, meter fill -- every accent read happens inside paint() or
    // findColour(), so one repaint is all it takes to switch themes.
    if (auto* laf = dynamic_cast<OpenGuitarMultiFxLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
        laf->setAppAccentColour (colour);

    const auto& name = snapshots[(size_t) currentSnapshot].name;
    footerBar.setActiveSnapshot (snapshotxml::letterFor (currentSnapshot)
                                     + (name.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + name
                                                          : juce::String()),
                                 colour);

    repaint();
}

bool MainComponent::snapshotVaries (EffectProcessor* processor, juce::AudioParameterFloat* param) const
{
    int block = -1;
    for (int i = 0; i < (int) chain.size(); ++i)
        if (chain[(size_t) i].get() == processor)
            block = i;
    if (block < 0 || param == nullptr)
        return false;

    // The live value stands in for the current snapshot (it may hold an edit not stored yet -- Recall).
    const float live = param->get();
    for (int s = 0; s < snapshotCount; ++s)
    {
        if (s == currentSnapshot || block >= (int) snapshots[(size_t) s].blocks.size())
            continue;
        for (auto& [id, value] : snapshots[(size_t) s].blocks[(size_t) block].params)
            if (id == param->paramID && std::abs (value - live) > 1.0e-4f * juce::jmax (1.0f, std::abs (live)))
                return true;
    }
    return false;
}

void MainComponent::copySnapshot (int from, int to)
{
    if (from == to)
        return;

    if (from == currentSnapshot)
        storeCurrentSnapshot(); // the live chain IS the source's latest state (Recall)

    snapshots[(size_t) to].blocks = snapshots[(size_t) from].blocks;

    // Copying onto the live snapshot: make the chain sound like it now, through the same gapless path as a recall.
    if (to == currentSnapshot)
        for (int i = 0; i < (int) chain.size() && i < (int) snapshots[(size_t) to].blocks.size(); ++i)
            snapshotxml::applyBlock (*chain[(size_t) i], snapshots[(size_t) to].blocks[(size_t) i]);

    updatePresetDisplay();
}

void MainComponent::storeCurrentSnapshot()
{
    auto& snapshot = snapshots[(size_t) currentSnapshot];
    snapshot.blocks.resize (chain.size());
    for (int i = 0; i < (int) chain.size(); ++i)
        snapshot.blocks[(size_t) i] = snapshotxml::captureBlock (*chain[(size_t) i]);
}

void MainComponent::normaliseSnapshots()
{
    for (auto& snapshot : snapshots)
    {
        const int stored = (int) snapshot.blocks.size();
        snapshot.blocks.resize (chain.size());
        // Slots the XML never stored (an old preset, or blocks added since)
        // get the live state as their default -- switching onto them then
        // changes nothing, which is exactly what "no snapshot data" means.
        for (int i = stored; i < (int) chain.size(); ++i)
            snapshot.blocks[(size_t) i] = snapshotxml::captureBlock (*chain[(size_t) i]);
    }
}

void MainComponent::handleMidiCc (int ccNumber, int ccValue)
{
    // CC 69 is reserved for snapshot selection (docs/PresetsAndSnapshots.md
    // -- the Line 6 convention: value 0-7 = A-H). It always switches
    // snapshots, is never learnable onto a parameter, and ignores
    // out-of-range values.
    if (midicc::isSnapshotSelect (ccNumber))
    {
        const int index = snapshotxml::indexForCcValue (ccValue);
        if (index >= 0)
            selectSnapshot (index);
        return;
    }

    // Settings -> Expression -> Learn CC: the pedal's first message names its CC. Footswitch-type bindings on that CC
    // go (a pedal sweeping through 64 would fire them); knobs already learned on it stay -- they are what it drives.
    if (expressionLearnArmed >= 0)
    {
        const int pedal = expressionLearnArmed;
        expressionLearnArmed = -1;
        expressionPedals.assignCc (pedal, ccNumber); // first, so freeCcForLearning keeps the knobs on this CC
        freeCcForLearning (ccNumber, true);
        expressionAuto[(size_t) pedal].reset();
        expressionLastRaw[(size_t) pedal] = ccValue;
        exppedal::save (expressionPedals);
        return;
    }

    // An expression pedal's value is calibrated and shaped once here; every knob learned on its CC gets that value.
    const int pedalIndex = expressionPedals.indexForCc (ccNumber);
    float pedalValue = -1.0f;
    if (pedalIndex >= 0)
    {
        const auto& pedal = expressionPedals.pedals[(size_t) pedalIndex];
        expressionLastRaw[(size_t) pedalIndex] = ccValue;
        if (expressionCalibrating == pedalIndex)
            expressionCalibrator.observe (ccValue);
        pedalValue = pedal.shape (ccValue);

        if (pedal.autoEngage && midiLearnArmedParam == nullptr
            && expressionAuto[(size_t) pedalIndex].onValue (pedalValue, juce::Time::getMillisecondCounter())
                   == exppedal::AutoEngage::Action::engage)
            setExpressionBlocksOn (pedalIndex, true);
    }

    // A scene armed for pedal learning takes the next stomp. learnStomps decides what a stomp is for all four pedal
    // learns below: a momentary switch's release (a low value right after its press) must not bind a second, useless
    // CC, but a latching switch (M-Vave Chocolate) sends 0 on every other stomp, often the learning one.
    if (sceneMidiArmed != scenemidi::noAction)
    {
        if (learnStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
        {
            freeCcForLearning (ccNumber);
            if (sceneMidi.bind (ccNumber, sceneMidiArmed))
            {
                sceneMidi.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()); // the learning stomp must not also switch scene
                scenemidi::save (sceneMidi);
            }
            sceneMidiArmed = scenemidi::noAction;
            refreshScenePedalDisplay();
        }
        return;
    }

    // The tuner screen's MIDI Learn button takes the next stomp (opens/closes the tuner from then on).
    if (tunerMidiArmed)
    {
        if (learnStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
        {
            freeCcForLearning (ccNumber);
            tunerSettings.cc = ccNumber;
            tunersettings::save (tunerSettings);
            tunerStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()); // the learning stomp must not also toggle
            tunerMidiArmed = false;
            refreshTunerOverlay();
        }
        return;
    }

    if (ccNumber == tunerSettings.cc)
    {
        if (tunerStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
            toggleTuner();
        return;
    }

    // Holding TAP in the footer arms this: the next stomp becomes the tap-tempo pedal.
    if (tapMidiArmed)
    {
        if (learnStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
        {
            freeCcForLearning (ccNumber);
            tunerSettings.tapCc = ccNumber;
            tunersettings::save (tunerSettings);
            tapStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()); // the learning stomp must not also tap
            tapMidiArmed = false;
            refreshTapPedal();
        }
        return;
    }

    if (ccNumber == tunerSettings.tapCc)
    {
        if (tapStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
            footerBar.pressTap();
        return;
    }

    // Same for a block armed for its on/off pedal.
    if (bypassPedalArmed != nullptr)
    {
        if (learnStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
        {
            freeCcForLearning (ccNumber);
            for (auto it = bypassPedals.begin(); it != bypassPedals.end();)
                it = it->second == bypassPedalArmed ? bypassPedals.erase (it) : std::next (it);
            bypassPedals[ccNumber] = bypassPedalArmed;
            bypassStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()); // the learning stomp must not also toggle
            bypassPedalArmed = nullptr;
        }
        return;
    }

    // A knob armed for MIDI Learn takes priority over an existing binding
    // on the same CC -- the next CC message received while armed is what
    // gets learned, even if that CC number was already bound to something
    // else (re-learning a CC onto a new parameter implicitly un-learns it
    // from the old one, since a CC can only ever drive one parameter).
    if (midiLearnArmedParam != nullptr)
    {
        freeCcForLearning (ccNumber, true);

        for (auto it = midiCcBindings.begin(); it != midiCcBindings.end(); )
            it = it->second == midiLearnArmedParam ? midiCcBindings.erase (it) : std::next (it);

        midiCcBindings.emplace (ccNumber, midiLearnArmedParam);
        midiLearnArmedParam = nullptr;
        return;
    }

    if (const int scene = sceneMidi.targetFor (ccNumber, ccValue, currentSnapshot, juce::Time::getMillisecondCounter(), snapshotCount); scene >= 0)
    {
        selectSnapshot (scene);
        return;
    }
    if (sceneMidi.hasCc (ccNumber))
        return; // a scene pedal's release/repeat never drives a knob

    if (const auto pedal = bypassPedals.find (ccNumber); pedal != bypassPedals.end())
    {
        if (bypassStomps.isPress (ccNumber, ccValue, juce::Time::getMillisecondCounter()))
            toggleBypassPedal (pedal->second);
        return; // likewise for an on/off pedal
    }

    // CC values are 0-127; convert through the parameter's own
    // NormalisableRange (not a plain linear map) so a log-skewed
    // parameter like a delay Time knob still sweeps musically under CC
    // control instead of spending most of the CC's range on one extreme.
    const float normalised = pedalValue >= 0.0f ? pedalValue : (float) ccValue / 127.0f;
    for (auto [it, end] = midiCcBindings.equal_range (ccNumber); it != end; ++it)
        *it->second = it->second->getNormalisableRange().convertFrom0to1 (normalised);
}

void MainComponent::clearMidiBindingsFor (EffectProcessor* processor)
{
    if (processor == nullptr)
        return;

    if (bypassPedalArmed == processor)
        bypassPedalArmed = nullptr;
    for (auto it = bypassPedals.begin(); it != bypassPedals.end();)
        it = it->second == processor ? bypassPedals.erase (it) : std::next (it);
    for (auto& tile : liveTiles)
        if (tile.kind == livetiles::Kind::pedal && tile.pedal == processor)
            tile = { livetiles::Kind::none, 0, nullptr };

    auto* group = processor->getParameters();
    if (group == nullptr)
        return;

    for (auto* p : group->getParameters (true))
    {
        auto* floatParam = dynamic_cast<juce::AudioParameterFloat*> (p);
        if (floatParam == nullptr)
            continue;

        if (midiLearnArmedParam == floatParam)
            midiLearnArmedParam = nullptr;

        for (auto it = midiCcBindings.begin(); it != midiCcBindings.end(); )
            it = it->second == floatParam ? midiCcBindings.erase (it) : std::next (it);
    }
}

void MainComponent::savePresetAs (const juce::String& name)
{
    // Reuse the existing number on a resave (same name = same slot, not a
    // new one) -- see PresetManager::numberForExistingPreset()'s comment.
    const int existingNumber = presets.numberForExistingPreset (name);
    const int number = existingNumber > 0 ? existingNumber : presets.nextAvailableNumber();

    auto xml = buildPresetXml();
    xml->setAttribute ("number", number);
    // buildPresetXml() only captures the sound -- carry the organisational
    // metadata (tags, bank slot, setlists) forward from the file being
    // overwritten, or a resave silently drops everything the browser set up.
    // Check presetExists, not the number: an unnumbered preset file (e.g.
    // one saved before numbering existed) still holds metadata worth keeping.
    if (presets.presetExists (name))
        if (auto existing = presets.loadPreset (name))
            presetmeta::copyOrganisation (*existing, *xml);
    presets.savePreset (name, *xml);

    currentPresetName = name;
    currentPresetNumber = number;
    capturePresetBaseline();
    updatePresetDisplay();
}

void MainComponent::quickSavePreset()
{
    if (currentPresetName.isEmpty())
    {
        showPresetsPanel(); // nothing loaded yet: it needs a name first
        return;
    }

    savePresetAs (currentPresetName);
    presetDirty = false; // the periodic check would only notice in up to 500 ms
    updatePresetDisplay();
    presetSaveButton.flashTick();
}

void MainComponent::updatePresetDisplay()
{
    presetBadge.setNumber (currentPresetNumber);
    presetBadge.setSnapshotIndex (currentSnapshot);
    snapshotBar.setCount (snapshotCount);
    snapshotBar.setCurrent (currentSnapshot);

    std::array<juce::String, snapshotxml::maxSnapshots> names;
    std::array<juce::Colour, snapshotxml::maxSnapshots> colours;
    for (int i = 0; i < snapshotxml::maxSnapshots; ++i)
    {
        names[(size_t) i] = snapshots[(size_t) i].name;
        colours[(size_t) i] = snapshots[(size_t) i].colour.isNotEmpty() ? juce::Colour::fromString (snapshots[(size_t) i].colour)
                                                                       : juce::Colours::transparentBlack;
    }
    snapshotBar.setLabels (names, colours);

    juce::String subtitle;
    if (currentPresetName.isNotEmpty())
    {
        for (const auto& entry : presetLibrary.entries())
            if (entry.name == currentPresetName)
            {
                juce::StringArray parts;
                if (entry.bankSlot.bank >= 0)
                    parts.add ("Bank " + juce::String (entry.bankSlot.bank + 1));
                juce::StringArray setlists;
                for (const auto& member : entry.setlists)
                    setlists.add ("'" + member.name + "'");
                if (setlists.size() > 0)
                    parts.add ("Setlist " + setlists.joinIntoString (", "));
                subtitle = parts.joinIntoString (" - ");
                break;
            }
    }

    juce::String presetName = currentPresetName.isNotEmpty()
                                  ? currentPresetName + (presetDirty ? " *" : juce::String())
                                  : "No preset loaded";
    presetBadge.setPresetText (presetName, subtitle);
    presetSaveButton.setLit (currentPresetName.isNotEmpty() && presetDirty);
    presetSaveButton.repaint(); // its lit colour is the scene accent, which may just have changed
    applySnapshotAccent();
    resized(); // snapshotCount can change the scene strip's width
    refreshLiveOverlay();
}

std::unique_ptr<juce::XmlElement> MainComponent::buildPresetXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Preset");
    midilearnxml::BlockGroups savedBlockGroups; // one per <Block> written, in order -- what a binding's "block" indexes
    bypasspedal::Blocks savedBlocks;

    for (int i = 0; i < (int) chain.size(); ++i)
    {
        auto& p = chain[(size_t) i];
        const auto key = registry.keyForDisplayName (p->getName());
        if (key.isEmpty())
            continue; // shouldn't happen -- every chain block was created via the registry

        auto* blockXml = xml->createNewChildElement ("Block");
        blockXml->setAttribute ("key", key);
        blockXml->setAttribute ("bypassed", p->isBypassed());
        // `blocks[i]` is `chain[i]`'s UI counterpart -- always true, they're
        // kept in lockstep everywhere (see AGENTS.md). gridSlot is its grid
        // cell, which can be sparse now (not necessarily == i) -- see
        // EffectBlockComponent::gridSlot's comment.
        blockXml->setAttribute ("gridSlot", blocks[i]->gridSlot);
        blockXml->addChildElement (p->getState().release());
        savedBlockGroups.push_back (p->getParameters());
        savedBlocks.push_back (p.get());
    }

    midilearnxml::write (*xml, midiCcBindings, savedBlockGroups);
    bypasspedal::write (*xml, bypassPedals, savedBlocks);
    livetiles::write (*xml, liveTiles, savedBlocks);

    // Snapshots (docs/PresetsAndSnapshots.md, stage 3): the current slot's
    // stored copy is refreshed from the LIVE chain here -- a knob edit only
    // lives in the current snapshot until a switch or a save, so capturing
    // it inline is what lets a save persist the latest edits AND keeps
    // isPresetDirty() seeing them against the baseline.
    auto snapshotsToWrite = snapshots;
    auto& currentToWrite = snapshotsToWrite[(size_t) currentSnapshot];
    currentToWrite.blocks.resize (chain.size());
    for (int i = 0; i < (int) chain.size(); ++i)
        currentToWrite.blocks[(size_t) i] = snapshotxml::captureBlock (*chain[(size_t) i]);
    snapshotxml::write (*xml, snapshotsToWrite, currentSnapshot, snapshotCount);

    // The FULL per-row routing (device I/O, splits, merges), not just a
    // single global in/out pair -- see the class-level bug this fixes:
    // presets used to only restore row 0's device input/output, silently
    // discarding every other row's routing entirely, INCLUDING the split/
    // merge configurations Phase 5's SignalGraph rewrite exists to run
    // (see Source/Engine/AGENTS.md). A saved 3-row merge preset used to
    // reload as three disconnected, silent rows.
    auto* routingXml = xml->createNewChildElement ("Routing");
    for (int row = 0; row < numRows; ++row)
    {
        const auto& r = rowRouting[(size_t) row];
        auto* rowXml = routingXml->createNewChildElement ("Row");
        rowXml->setAttribute ("index", row);
        rowXml->setAttribute ("inputChannel", r.inputChannel);
        // The first output also goes in the legacy attributes, so an older
        // build still loads the row onto its main output.
        rowXml->setAttribute ("toDevice", r.toDevice());
        rowXml->setAttribute ("deviceOutputPair", r.toDevice() ? r.deviceOutputs.front().pairStart : 0);
        for (const auto& out : r.deviceOutputs)
        {
            auto* outXml = rowXml->createNewChildElement ("Output");
            outXml->setAttribute ("pair", out.pairStart);
            outXml->setAttribute ("channels", OutputRoute::channelsToString (out.channels));
            outXml->setAttribute ("gainDb", RouteEditorCard::dbFromGain (out.gain));
            outXml->setAttribute ("pan", out.pan);
            outXml->setAttribute ("invert", out.invert);
            if (out.filter.active())
            {
                outXml->setAttribute ("filter", RouteFilter::typeToString (out.filter.type));
                outXml->setAttribute ("filterHz", out.filter.freqHz);
            }
        }

        int toRowsMask = 0;
        for (int target = 0; target < numRows; ++target)
            if (r.toRows[(size_t) target])
                toRowsMask |= (1 << target);
        rowXml->setAttribute ("toRowsMask", toRowsMask);

        // A link's mix, only when it is not the plain sum (toRowsMask alone
        // still describes the topology, for older builds too).
        for (int target = 0; target < numRows; ++target)
        {
            const auto& link = r.rowLinks[(size_t) target];
            if (! r.toRows[(size_t) target] || link == LaneLink {})
                continue;
            auto* linkXml = rowXml->createNewChildElement ("Link");
            linkXml->setAttribute ("target", target);
            linkXml->setAttribute ("gainDb", RouteEditorCard::dbFromGain (link.gain));
            linkXml->setAttribute ("invert", link.invert);
            linkXml->setAttribute ("map", LaneLink::mapToString (link.map));
            if (link.filter.active())
            {
                linkXml->setAttribute ("filter", RouteFilter::typeToString (link.filter.type));
                linkXml->setAttribute ("filterHz", link.filter.freqHz);
            }
        }
    }

    return xml;
}

void MainComponent::applyPresetXml (const juce::XmlElement& xml)
{
    // Preset spillover (docs/PresetsAndSnapshots.md, stage 5): capture the
    // outgoing chain's processors per lane and its routing BEFORE tearing
    // down -- the trail-capable ones get a Spillover::Unit below and keep
    // ringing on silence, the rest die with the switch as always.
    const auto outgoingRouting = rowRouting;
    std::array<Spillover::LaneSpec, SignalGraph::numLanes> spillLanes;
    std::vector<std::pair<int, int>> spillConnections;
    const auto graveyardMark = graveyard.size();

    // Same lane grouping rebuildSignalGraph() uses: blocks are sorted by
    // gridSlot and row == gridSlot / chainColumns, so an out-of-range slot
    // simply lands on no lane.
    for (auto* block : blocks)
    {
        const int row = block->gridSlot / chainColumns;
        if (row >= 0 && row < numRows)
            spillLanes[(size_t) row].processors.push_back (&block->processor);
    }

    for (int lane = 0; lane < numRows; ++lane)
    {
        spillLanes[(size_t) lane].writesDeviceOutput = outgoingRouting[(size_t) lane].toDevice();
        // The tail keeps ringing out of the outputs its row had, not whatever the new preset routes that lane to.
        spillLanes[(size_t) lane].outputRoutes = outgoingRouting[(size_t) lane].deviceOutputs;
        spillLanes[(size_t) lane].linksTo = outgoingRouting[(size_t) lane].rowLinks;
        for (int target = lane + 1; target < numRows; ++target)
            if (outgoingRouting[(size_t) lane].toRows[(size_t) target])
                spillConnections.push_back ({ lane, target });
    }

    // Tear the current chain down the same way removeEffect() would, one
    // block at a time, so nothing bypasses the graveyard/DeferredReclaimer
    // discipline (rebuildSignalGraph()/layoutChain() re-run every
    // iteration -- wasteful but this only ever happens from a menu tap,
    // never the audio thread).
    while (! blocks.isEmpty())
        removeEffect (&blocks[0]->processor);

    // The teardown retired every outgoing processor into the graveyard,
    // which frees them ~600 ms from now -- nowhere near a reverb tail's
    // lifetime. The trail-capable ones move on into a spill unit (handed
    // to the audio engine, which rings them out on silence in parallel
    // with the new chain); the rest go back to the normal graveyard
    // lifecycle -- retired graphs from the teardown may still point at
    // them for up to the DeferredReclaimer margin.
    std::vector<std::unique_ptr<EffectProcessor>> outgoing;
    for (auto it = graveyard.begin() + (std::ptrdiff_t) graveyardMark; it != graveyard.end(); ++it)
        outgoing.push_back (std::move (it->processor));

    if (auto unit = Spillover::build (spillLanes, spillConnections, outgoing))
        audioEngine.addSpillover (std::move (unit));

    for (auto& processor : outgoing)
        if (processor != nullptr)
            graveyard.push_back ({ std::move (processor), juce::Time::getMillisecondCounter() });

    midilearnxml::BlockGroups loadedBlockGroups; // one per <Block> element, nullptr where it was skipped
    bypasspedal::Blocks loadedBlocks;
    bypassPedalArmed = nullptr; // the blocks it pointed at are going away

    for (int i = 0; i < xml.getNumChildElements(); ++i)
    {
        auto* blockXml = xml.getChildElement (i);
        if (blockXml->getTagName() != "Block")
            continue;

        const auto blockKey = blockXml->getStringAttribute ("key");
        auto processor = registry.create (blockKey);
        loadedBlockGroups.push_back (processor != nullptr ? processor->getParameters() : nullptr);
        loadedBlocks.push_back (processor.get());
        if (processor == nullptr)
            continue; // an unknown key (e.g. a preset from a future build) -- skip, don't fail the whole load

        if (auto* stateXml = blockXml->getChildByName ("EffectState"))
            processor->setState (*stateXml);
        processor->setBypassed (blockXml->getBoolAttribute ("bypassed", false));

        auto* raw = processor.get();
        chain.push_back (std::move (processor));

        auto block = std::make_unique<EffectBlockComponent> (*raw, registry.categoryColour (registry.categoryForKey (blockKey)));
        // Falls back to `blocks.size()` (this block's about-to-be array
        // index) for presets saved before gridSlot existed -- same
        // contiguous layout they always had.
        block->gridSlot = blockXml->getIntAttribute ("gridSlot", blocks.size());
        block->onClicked = [this, raw] { selectBlock (selectedProcessor == raw ? nullptr : raw); };
        block->onDragEnded = [this] (EffectBlockComponent& b) { handleBlockDragEnded (b); };
    block->onLongPressed = [this, raw] { showBypassPedalMenu (raw); };
        chainContainer.addAndMakeVisible (*block);
        blocks.add (block.release());
    }

    for (auto& r : rowRouting)
        r = RowRouting {};

    if (auto* routingXml = xml.getChildByName ("Routing"))
    {
        // Current format: every row's full routing, splits/merges included.
        // The engine's global input/pair (meters, tuner, the fallback when no
        // row is routed) follow the FIRST fed row -- deterministic, instead of
        // whichever row the XML happened to list last.
        bool globalInputSet = false, globalOutputSet = false;
        for (auto* rowXml : routingXml->getChildIterator())
        {
            const int row = rowXml->getIntAttribute ("index", -1);
            if (row < 0 || row >= numRows)
                continue; // a future build with more rows than this one understands -- skip, don't fail the load

            auto& r = rowRouting[(size_t) row];
            r.inputChannel = rowXml->getIntAttribute ("inputChannel", -1);
            // <Output> children (2026-11-20, any number per row); a row
            // without them is the older single-output form.
            r.deviceOutputs.clear();
            for (auto* outXml : rowXml->getChildWithTagNameIterator ("Output"))
            {
                const int pair = outXml->getIntAttribute ("pair", -1);
                if (pair < 0 || pair % 2 != 0)
                    continue;
                OutputRoute out { pair, OutputRoute::channelsFromString (outXml->getStringAttribute ("channels", "stereo")) };
                out.gain = RouteEditorCard::gainFromDb ((float) outXml->getDoubleAttribute ("gainDb", 0.0));
                out.pan = juce::jlimit (-1.0f, 1.0f, (float) outXml->getDoubleAttribute ("pan", 0.0));
                out.invert = outXml->getBoolAttribute ("invert", false);
                out.filter = readRouteFilter (*outXml);
                r.toggleDeviceOutput (out);
            }
            if (rowXml->getChildByName ("Output") == nullptr && rowXml->getBoolAttribute ("toDevice", false))
                r.deviceOutputs.push_back ({ rowXml->getIntAttribute ("deviceOutputPair", 0),
                                             OutputRoute::channelsFromString (rowXml->getStringAttribute ("deviceOutputChannels", "stereo")) });

            const int toRowsMask = rowXml->getIntAttribute ("toRowsMask", 0);
            for (int target = 0; target < numRows; ++target)
                r.toRows[(size_t) target] = (toRowsMask & (1 << target)) != 0;

            for (auto* linkXml : rowXml->getChildWithTagNameIterator ("Link"))
            {
                const int target = linkXml->getIntAttribute ("target", -1);
                if (target <= row || target >= numRows || ! r.toRows[(size_t) target])
                    continue;
                r.rowLinks[(size_t) target] = { RouteEditorCard::gainFromDb ((float) linkXml->getDoubleAttribute ("gainDb", 0.0)),
                                                linkXml->getBoolAttribute ("invert", false),
                                                LaneLink::mapFromString (linkXml->getStringAttribute ("map", "stereo")),
                                                readRouteFilter (*linkXml) };
            }

            if (r.inputChannel >= 0 && ! globalInputSet)
            {
                audioEngine.setInputChannel (r.inputChannel);
                globalInputSet = true;
            }
            if (r.toDevice() && ! globalOutputSet)
            {
                audioEngine.setOutputChannelPair (r.deviceOutputs.front().pairStart);
                globalOutputSet = true;
            }
        }
    }
    else if (auto* ioXml = xml.getChildByName ("IO"))
    {
        // Older preset format (saved before per-row routing existed): just
        // row 0 wired straight device-in to device-out, same behaviour
        // those presets always had.
        const int inCh = ioXml->getIntAttribute ("inputChannel", 0);
        const int outPair = ioXml->getIntAttribute ("outputPairStart", 0);
        audioEngine.setInputChannel (inCh);
        audioEngine.setOutputChannelPair (outPair);
        rowRouting[0].inputChannel = inCh;
        rowRouting[0].deviceOutputs = { { outPair, OutputRoute::Channels::stereo } };
    }

    // Per-preset, like a hardware pedalboard's controller assignments: a preset saved without any leaves none active.
    midiCcBindings = midilearnxml::read (xml, loadedBlockGroups);
    bypassPedals = bypasspedal::read (xml, loadedBlocks);
    liveTiles = livetiles::read (xml, loadedBlocks);

    // Snapshots: read them if the file has them (current = whichever was
    // live at save time), else default every slot to the just-loaded state
    // -- a preset saved before this feature loads identically to how it
    // always did, as a single-state preset.
    int savedCurrent = 0, savedCount = 1;
    if (! snapshotxml::read (xml, snapshots, savedCurrent, &savedCount))
        snapshots = {};

    // Snapshot block entries are indexed by the SAVED <Block> order, so
    // any blocks this build couldn't create (unknown keys skipped above,
    // nullptr in loadedBlockGroups) must be dropped from every snapshot
    // first -- otherwise each entry after a skipped block would apply its
    // bypass/params to the wrong live block.
    std::vector<size_t> loadedSavedIndices;
    for (size_t i = 0; i < loadedBlockGroups.size(); ++i)
        if (loadedBlockGroups[i] != nullptr)
            loadedSavedIndices.push_back (i);

    for (auto& snapshot : snapshots)
    {
        std::vector<snapshotxml::BlockSnapshot> aligned;
        aligned.reserve (loadedSavedIndices.size());
        for (const size_t saved : loadedSavedIndices)
        {
            if (saved < snapshot.blocks.size())
            {
                aligned.push_back (std::move (snapshot.blocks[saved]));
            }
            else
            {
                // The XML never stored this position -- an old preset with
                // no <Snapshots> at all (every entry lands here) or a slot
                // saved with fewer blocks. Seed it from the live chain:
                // the "single-state" default where switching onto it
                // changes nothing.
                aligned.push_back (snapshotxml::captureBlock (*chain[aligned.size()]));
            }
        }
        snapshot.blocks = std::move (aligned);
    }

    normaliseSnapshots();
    currentSnapshot = savedCurrent;
    snapshotCount = savedCount;

    refreshRowEndpoints();
    rebuildSignalGraph();
    layoutChain();
}

void MainComponent::pollUndoHistory()
{
    // Every 4th tick (200 ms): building the preset XML walks the whole chain, cheap at this rate.
    if (++undoPollCounter < 4)
        return;
    undoPollCounter = 0;
    if (auto live = buildPresetXml())
        undoHistory.noteState (*live);
    undoButton.setEnabled (undoHistory.canUndo());
    redoButton.setEnabled (undoHistory.canRedo());
}

void MainComponent::restoreUndoState (const juce::XmlElement& target)
{
    // A knob / bypass-only step is written straight into the live processors (what the knobs themselves do): no chain
    // rebuild, so amps keep their state and nothing pops. Anything structural (blocks, routing, snapshots, MIDI Learn)
    // goes through the full preset path.
    const auto structureOf = [] (const juce::XmlElement& xml)
    {
        auto copy = std::make_unique<juce::XmlElement> (xml);
        copy->deleteAllChildElementsWithTagName ("Snapshots");
        for (auto* block : copy->getChildWithTagNameIterator ("Block"))
        {
            block->removeAttribute ("bypassed");
            block->deleteAllChildElements();
        }
        return copy;
    };
    auto live = buildPresetXml();
    const bool sameSnapshots = [&]
    {
        auto* a = live->getChildByName ("Snapshots");
        auto* b = target.getChildByName ("Snapshots");
        if (a == nullptr || b == nullptr)
            return a == b;
        // The current slot mirrors the live knobs; only the other slots and the selection matter here.
        auto ca = std::make_unique<juce::XmlElement> (*a), cb = std::make_unique<juce::XmlElement> (*b);
        if (ca->getIntAttribute ("current") != cb->getIntAttribute ("current"))
            return false;
        const int current = ca->getIntAttribute ("current");
        int i = 0;
        for (auto* s : ca->getChildWithTagNameIterator ("Snapshot"))
            if (i++ == current) { s->deleteAllChildElements(); break; }
        i = 0;
        for (auto* s : cb->getChildWithTagNameIterator ("Snapshot"))
            if (i++ == current) { s->deleteAllChildElements(); break; }
        return ca->isEquivalentTo (cb.get(), false);
    }();

    if (sameSnapshots && structureOf (*live)->isEquivalentTo (structureOf (target).get(), false))
    {
        int i = 0;
        for (auto* block : target.getChildWithTagNameIterator ("Block"))
        {
            if (i >= (int) chain.size())
                break;
            auto& fx = chain[(size_t) i++];
            fx->setBypassed (block->getBoolAttribute ("bypassed"));
            if (auto* state = block->getChildByName ("EffectState"))
                for (auto* param : fx->getParameters()->getParameters (true))
                    if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (param))
                        if (state->hasAttribute (f->paramID))
                            *f = (float) state->getDoubleAttribute (f->paramID);
        }
    }
    else
    {
        applyPresetXml (target);
    }
    if (auto now = buildPresetXml())
        undoHistory.adopt (*now);
    undoButton.setEnabled (undoHistory.canUndo());
    redoButton.setEnabled (undoHistory.canRedo());
    updatePresetDisplay();
}

void MainComponent::restoreStateXml (const juce::XmlElement& xml)
{
    applyPresetXml (xml);
    if (auto now = buildPresetXml())
        undoHistory.adopt (*now);
    undoButton.setEnabled (undoHistory.canUndo());
    redoButton.setEnabled (undoHistory.canRedo());
    updatePresetDisplay();
}

void MainComponent::timerCallback()
{
    refreshBypassPedalDisplay();

    if (linkBanner != nullptr && expressionLinkMode >= 0)
    {
        const auto status = expressionPedalStatus (expressionLinkMode);
        const auto pedalName = "EXP " + juce::String (expressionLinkMode + 1);
        linkBanner->setText ("Linking knobs to " + pedalName + (status.drives.isNotEmpty() ? "  -  " + status.drives : juce::String()),
                             selectedProcessor == nullptr
                                 ? juce::String ("Tap a block on the grid, then tap the knobs this pedal should move.")
                                 : "Tap a knob to link or unlink it. Open other blocks on the grid to add theirs. Move the pedal to try it.");
    }

    for (int i = 0; i < exppedal::numPedals; ++i)
    {
        const auto& pedal = expressionPedals.pedals[(size_t) i];
        if (pedal.isAssigned() && pedal.autoEngage
            && expressionAuto[(size_t) i].tick (juce::Time::getMillisecondCounter(), pedal.autoOffMs)
                   == exppedal::AutoEngage::Action::disengage)
            setExpressionBlocksOn (i, false);
    }
    pollUndoHistory();

    // Re-derive device liveness every tick rather than latching it from
    // start()/rate-switch results -- a mid-session unplug, a start() that
    // returned true with no device left open, or a failed rate switch that
    // then recovered all reduce to the same question: is a device open now.
    const bool deviceOk = audioEngine.isAudioAvailable();
    if (deviceOk != audioDeviceOk)
    {
        audioDeviceOk = deviceOk;
        retryAudioButton.setVisible (! audioDeviceOk); // Retry only exists while there's nothing to retry against
        resized();
    }

    cpuPill.setCpu (audioDeviceOk ? (float) audioEngine.getCurrentCpuUsage() : 0.0f, audioDeviceOk);
    if (platform::hasBoardSettings && ++connectionPollCounter >= 40) // every ~2 s, two cheap sysfs reads (no process is started)
    {
        connectionPollCounter = 0;
        wifiConnected = readWifiConnected();
        bluetoothConnected = readBluetoothConnected();
        wifiButton.setLit (wifiConnected);
        bluetoothButton.setLit (bluetoothConnected);
    }
    if (tempPill.isVisible() && ++tempPollCounter >= 20) // every ~1 s: a sysfs read, nothing to hurry
    {
        tempPollCounter = 0;
        tempPill.setCelsius (readHottestZoneCelsius());
    }

    footerBar.setLevels (audioEngine.getInputLevel(), audioEngine.getOutputLevel());

    // The Live card mirrors FooterBar's tap tempo (the only BPM owner) -- see LiveOverlay.h.
    if (liveOverlay != nullptr)
        liveOverlay->setBpm (footerBar.getBpm());

    // BPM-synced time parameters (ms/BPM-subdivision toggle -- see
    // EffectProcessor::updateTempoSyncedParams()) recomputed here, at the
    // same 50ms rate as everything else on this timer, whether or not
    // tap-tempo just changed -- cheap (a no-op unless a processor actually
    // has a synced binding) and keeps every synced knob tracking BPM live.
    const auto bpm = footerBar.getBpm();
    for (auto* block : blocks)
    {
        block->processor.updateTempoSyncedParams (bpm);
        block->refreshIconVariant();
    }

    const auto now = juce::Time::getMillisecondCounter();
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(),
                                      [now] (const RetiredProcessor& r) { return now - r.retiredAtMs >= 600; }),
                      graveyard.end());

    parameterPanel.refresh();

    // Dropout counter: a block that took longer than its audio is an audible pop. Logged every ~10 s, only when there
    // was one, with the peak-hold CPU reading -- the number to look at when "an effect makes it crackle".
    overBudgetAccum += audioEngine.takeOverBudgetBlocks();
    audioEngine.serviceClickCapture (performanceModeFile().getSiblingFile ("clicks"));
    {
        const auto c = audioEngine.takeClickStats();
        clickInAccum += c.inClicks;
        clickOutAccum += c.outClicks;
        clickLateAccum += c.outClicksInLateBlocks;
        clickBiggest = juce::jmax (clickBiggest, c.outBiggest);
    }
    if (++audioStatTicks >= 200)
    {
        audioStatTicks = 0;
        // Where a pop is born: in the input (cable, interface), in a late block (dropout), or in the processing itself
        // (output clicks with a clean input and no late block -- a model/solver jump), with the chain playing at the time.
        if (clickOutAccum > 0 || clickInAccum > 0)
        {
            juce::StringArray names;
            for (auto* block : blocks)
                names.add (block->processor.getName());
            juce::Logger::writeToLog ("Clicks: out " + juce::String (clickOutAccum) + " (" + juce::String (clickLateAccum)
                                      + " in late blocks, biggest jump " + juce::String (clickBiggest, 3) + "), in "
                                      + juce::String (clickInAccum) + "; chain: " + names.joinIntoString (" > "));
        }
        clickInAccum = clickOutAccum = clickLateAccum = 0;
        clickBiggest = 0.0f;
        if (overBudgetAccum > 0)
            juce::Logger::writeToLog ("AudioStats: " + juce::String (overBudgetAccum) + " block(s) over budget in ~10 s; "
                                      "avg " + juce::String (audioEngine.getCurrentCpuUsage() * 100.0, 0) + "%, peak "
                                      + juce::String (audioEngine.getPeakCpuUsage() * 100.0, 0) + "% of the block time");
        overBudgetAccum = 0;
    }

    // Debounced master-bus save: knob drags and node drags fire dozens of edits a second -- one write, ~500 ms
    // after the last change, is plenty for a file read once per launch.
    if (masterBusSaveCountdown > 0 && --masterBusSaveCountdown == 0)
        masterbus::saveState ({ audioEngine.getMasterGainDb(), audioEngine.getMasterEqBands(), audioEngine.isOutputLimiterEnabled(),
                                savedOutputMakeupDb, audioEngine.getLowVolumeDb() });

    if (--ticksUntilDirtyCheck <= 0)
    {
        ticksUntilDirtyCheck = dirtyCheckIntervalTicks;
        if (const bool dirty = isPresetDirty(); dirty != presetDirty)
        {
            presetDirty = dirty;
            updatePresetDisplay();
        }
    }
}

void MainComponent::IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = theme::current();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);

    if (! statusOnly)
    {
        g.setColour (down ? t.raisedHigh : t.raised);
        g.fillRoundedRectangle (bounds, t.smallRadius);
        g.setColour (t.line);
        g.drawRoundedRectangle (bounds, t.smallRadius, 1.0f);
        if (highlighted && isEnabled())
        {
            g.setColour (t.lineStrong.withAlpha (0.6f));
            g.drawRoundedRectangle (bounds.reduced (1.0f), t.smallRadius, 1.0f);
        }
    }

    juce::Colour ink = (glyph == Glyph::chevronLeft || glyph == Glyph::chevronRight) ? t.textMuted : t.text;
    if (! statusOnly && (lit || tick))
    {
        ink = OpenGuitarMultiFxLookAndFeel::getAppAccentColour();
        g.setColour (ink);
        g.drawRoundedRectangle (bounds.reduced (1.0f), t.smallRadius, 2.0f);
    }
    if (statusOnly)
        ink = lit ? OpenGuitarMultiFxLookAndFeel::getAppAccentColour() : t.textDim.withAlpha (0.55f);
    if (! isEnabled())
        ink = ink.withAlpha (0.45f);
    g.setColour (ink);

    const auto c = bounds.getCentre();
    const float arm = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.22f;
    const juce::PathStrokeType stroke (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path path;

    if (tick)
    {
        path.startNewSubPath (c.x - arm * 0.8f, c.y);
        path.lineTo (c.x - arm * 0.2f, c.y + arm * 0.6f);
        path.lineTo (c.x + arm * 0.9f, c.y - arm * 0.6f);
        g.strokePath (path, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    switch (glyph)
    {
        case Glyph::save:
        {
            // Floppy disk: body with the top-right corner cut, shutter on top, label below.
            const float h = arm * 1.05f;
            path.startNewSubPath (c.x - h, c.y - h);
            path.lineTo (c.x + h * 0.55f, c.y - h);
            path.lineTo (c.x + h, c.y - h * 0.55f);
            path.lineTo (c.x + h, c.y + h);
            path.lineTo (c.x - h, c.y + h);
            path.closeSubPath();
            path.addRectangle (c.x - h * 0.5f, c.y - h, h * 0.9f, h * 0.6f);
            path.addRoundedRectangle (c.x - h * 0.6f, c.y + h * 0.15f, h * 1.2f, h * 0.85f, 1.5f);
            break;
        }
        case Glyph::chevronLeft:
            path.startNewSubPath (c.x + arm * 0.55f, c.y - arm);
            path.lineTo (c.x - arm * 0.55f, c.y);
            path.lineTo (c.x + arm * 0.55f, c.y + arm);
            break;
        case Glyph::chevronRight:
            path.startNewSubPath (c.x - arm * 0.55f, c.y - arm);
            path.lineTo (c.x + arm * 0.55f, c.y);
            path.lineTo (c.x - arm * 0.55f, c.y + arm);
            break;
        case Glyph::undo:
            path.startNewSubPath (c.x + arm * 0.7f, c.y);
            path.lineTo (c.x - arm * 0.7f, c.y);
            path.startNewSubPath (c.x - arm * 0.2f, c.y - arm * 0.7f);
            path.lineTo (c.x - arm * 0.7f, c.y);
            path.lineTo (c.x - arm * 0.2f, c.y + arm * 0.7f);
            break;
        case Glyph::redo:
            path.startNewSubPath (c.x - arm * 0.7f, c.y);
            path.lineTo (c.x + arm * 0.7f, c.y);
            path.startNewSubPath (c.x + arm * 0.2f, c.y - arm * 0.7f);
            path.lineTo (c.x + arm * 0.7f, c.y);
            path.lineTo (c.x + arm * 0.2f, c.y + arm * 0.7f);
            break;
        case Glyph::live:
            for (int row = 0; row < 2; ++row)
                for (int col = 0; col < 2; ++col)
                {
                    const float x = c.x - arm * 0.9f + (float) col * arm * 1.05f;
                    const float y = c.y - arm * 0.9f + (float) row * arm * 1.05f;
                    g.fillRoundedRectangle (juce::Rectangle<float> (x, y, arm * 0.85f, arm * 0.85f), 3.0f);
                }
            return;
        case Glyph::wifi:
        {
            const juce::Point<float> origin (c.x, c.y + arm * 1.15f);
            for (int ring = 1; ring <= 3; ++ring)
                path.addCentredArc (origin.x, origin.y, arm * 0.8f * (float) ring, arm * 0.8f * (float) ring, 0.0f,
                                    -juce::MathConstants<float>::pi * 0.28f, juce::MathConstants<float>::pi * 0.28f, true);
            g.fillEllipse (origin.x - arm * 0.17f, origin.y - arm * 0.17f, arm * 0.34f, arm * 0.34f);
            break;
        }
        case Glyph::bluetooth:
            path.startNewSubPath (c.x - arm * 0.8f, c.y - arm * 0.65f);
            path.lineTo (c.x + arm * 0.8f, c.y + arm * 0.65f);
            path.lineTo (c.x, c.y + arm * 1.25f);
            path.lineTo (c.x, c.y - arm * 1.25f);
            path.lineTo (c.x + arm * 0.8f, c.y - arm * 0.65f);
            path.lineTo (c.x - arm * 0.8f, c.y + arm * 0.65f);
            break;
    }

    g.strokePath (path, stroke);
}

void MainComponent::IconButton::flashTick()
{
    tick = true;
    repaint();
    juce::Timer::callAfterDelay (1200, [safe = juce::Component::SafePointer<IconButton> (this)]
    {
        if (safe != nullptr)
        {
            safe->tick = false;
            safe->repaint();
        }
    });
}

void MainComponent::CpuPill::setCpu (float average01, bool deviceOk)
{
    if (ok != deviceOk)
    {
        ok = deviceOk;
        repaint();
    }

    // The reading arrives every 50 ms and always wobbles; drawing every change (and easing it at 60 fps) cost a whole GPU
    // frame each time -- ~20 frames a second on an idle screen. The number is a gauge to glance at: twice a second, no easing.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastFrameMs < 500.0)
        return;
    lastFrameMs = now;

    cpu = juce::jlimit (0.0f, 1.0f, average01);
    const int percent = juce::roundToInt (cpu * 100.0f), barPx = juce::roundToInt (cpu * (float) juce::jmax (1, getWidth() - 24));
    if (percent != shownPercent || barPx != shownBarPx)
    {
        shownPercent = percent;
        shownBarPx = barPx;
        repaint();
    }
}

void MainComponent::CpuPill::paint (juce::Graphics& g)
{
    const auto& t = theme::current();
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (t.raised);
    g.fillRoundedRectangle (bounds, t.smallRadius);
    g.setColour (t.line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), t.smallRadius, 1.0f);

    if (! ok)
    {
        g.setColour (juce::Colours::orange);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("NO AUDIO DEVICE", bounds.toNearestInt(), juce::Justification::centred);
        return;
    }

    auto textArea = bounds.reduced (12.0f, 10.0f);
    g.setColour (t.textMuted);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("CPU", textArea.removeFromLeft (28.0f).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (t.text);
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawText (juce::String (juce::roundToInt (cpu * 100.0f)) + "%", textArea.toNearestInt(),
                juce::Justification::centredLeft);

    const auto bar = juce::Rectangle<float> (bounds.getX() + 12.0f, bounds.getBottom() - 11.0f,
                                             bounds.getWidth() - 24.0f, 3.0f);
    g.setColour (t.raisedHigh);
    g.fillRoundedRectangle (bar, 1.5f);
    g.setColour (juce::Colour (0xff3bd68a));
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * cpu), 1.5f);
}

void MainComponent::openWifiCard()
{
    auto card = std::make_unique<WifiCard>();
    card->onPopOverlay = [this] { overlayHost.popOverlay(); };
    overlayHost.pushOverlay (std::move (card));
}

void MainComponent::openBluetoothCard()
{
    auto card = std::make_unique<BluetoothCard>();
    card->onPopOverlay = [this] { overlayHost.popOverlay(); };
    overlayHost.pushOverlay (std::move (card));
}

bool MainComponent::readWifiConnected()
{
   #if JUCE_LINUX
    // A wireless interface whose link is up (associated to an access point).
    for (const auto& iface : juce::File ("/sys/class/net").findChildFiles (juce::File::findDirectories, false))
        if (iface.getChildFile ("wireless").isDirectory() && iface.getChildFile ("operstate").loadFileAsString().trim() == "up")
            return true;
   #endif
    return false;
}

bool MainComponent::readBluetoothConnected()
{
   #if JUCE_LINUX
    // BlueZ exposes every live connection as /sys/class/bluetooth/hciN:<handle>.
    for (const auto& entry : juce::File ("/sys/class/bluetooth").findChildFiles (juce::File::findFilesAndDirectories, false))
        if (entry.getFileName().containsChar (':'))
            return true;
   #endif
    return false;
}

juce::File MainComponent::systemMonitorFile() { return systemMonitorFile_(); }

void MainComponent::setSystemMonitorShown (bool shown)
{
    systemMonitor.setRunning (shown);
    systemMonitorFile().getParentDirectory().createDirectory();
    systemMonitorFile().replaceWithText (shown ? "on" : "off");
    resized();
}

float MainComponent::readHottestZoneCelsius()
{
    float hottest = 0.0f;
   #if JUCE_LINUX
    for (int zone = 0; zone < 8; ++zone)
    {
        const juce::File f ("/sys/class/thermal/thermal_zone" + juce::String (zone) + "/temp");
        if (f.existsAsFile())
            hottest = juce::jmax (hottest, (float) f.loadFileAsString().trim().getIntValue() / 1000.0f);
    }
   #endif
    return hottest;
}

void MainComponent::TempPill::setCelsius (float c)
{
    if (std::abs (c - celsius) < 0.5f)
        return;
    celsius = c;
    repaint();
}

void MainComponent::TempPill::paint (juce::Graphics& g)
{
    const auto& t = theme::current();
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (t.raised);
    g.fillRoundedRectangle (bounds, t.smallRadius);
    g.setColour (t.line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), t.smallRadius, 1.0f);

    const auto colour = celsius >= 95.0f ? juce::Colour (0xffff4d6a) : celsius >= 85.0f ? juce::Colour (0xffffb020) : juce::Colour (0xff3bd68a);
    auto textArea = bounds.reduced (12.0f, 10.0f);
    g.setColour (t.textMuted);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("TEMP", textArea.removeFromLeft (34.0f).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (celsius >= 85.0f ? colour : t.text);
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawText (juce::String (juce::roundToInt (celsius)) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")), textArea.toNearestInt(),
                juce::Justification::centredLeft);

    const auto bar = juce::Rectangle<float> (bounds.getX() + 12.0f, bounds.getBottom() - 11.0f, bounds.getWidth() - 24.0f, 3.0f);
    g.setColour (t.raisedHigh);
    g.fillRoundedRectangle (bar, 1.5f);
    g.setColour (colour);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, (celsius - 40.0f) / 65.0f)), 1.5f); // 40..105 C
}

void MainComponent::GearButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = theme::current();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? t.raisedHigh : t.raised);
    g.fillRoundedRectangle (bounds, t.smallRadius);
    g.setColour (t.line);
    g.drawRoundedRectangle (bounds, t.smallRadius, 1.0f);
    if (highlighted && isEnabled())
    {
        g.setColour (t.lineStrong.withAlpha (0.6f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), t.smallRadius, 1.0f);
    }

    const auto centre = bounds.getCentre();
    const float ringR = bounds.getWidth() * 0.21f;
    const float toothLen = bounds.getWidth() * 0.13f;
    const float stroke = bounds.getWidth() * 0.055f;
    g.setColour ((down ? t.text : t.text.withAlpha (0.9f)));

    for (int i = 0; i < 8; ++i)
    {
        const float angle = (float) i * juce::MathConstants<float>::pi / 4.0f;
        const auto dir = juce::Point<float> (std::cos (angle), std::sin (angle));
        g.drawLine ({ centre + dir * ringR, centre + dir * (ringR + toothLen) }, stroke);
    }
    g.drawEllipse (juce::Rectangle<float> (ringR * 2.0f, ringR * 2.0f).withCentre (centre), stroke);
    g.fillEllipse (juce::Rectangle<float> (stroke * 1.4f, stroke * 1.4f).withCentre (centre));
}

void MainComponent::resized()
{
    overlayHost.setBounds (getLocalBounds());
    if (linkBanner != nullptr)
        linkBanner->setBounds (getLocalBounds().removeFromTop (76).reduced (gridSide, 8));

    auto area = getLocalBounds();

    // Prototype bands: .tb 76px, .grid top 88 / bottom 96, .ft 84px.
    footerBar.setBounds (juce::Rectangle<int> (0, getHeight() - footerHeight, getWidth(), footerHeight));

    const int topY = 10;
    const int controlH = 56;
    int x = gridSide;
    presetPrevButton.setBounds (x, topY, 48, controlH);
    x += 48 + 12;
    presetBadge.setBounds (x, topY, 248, controlH);
    x += 248 + 8;
    presetSaveButton.setBounds (x, topY, 48, controlH);
    x += 48 + 12;
    presetNextButton.setBounds (x, topY, 48, controlH);
    x += 48 + 12;

    // Right-side icons are placed first so the snapshot strip gets whatever
    // room is actually left between them and the chevron -- the strip scales
    // its cells down when it can't have the full prototype width.
    int rightX = getWidth() - gridSide;
    auto placeRight = [&] (juce::Component& c, int w, int h)
    {
        rightX -= w;
        c.setBounds (rightX, topY + (controlH - h) / 2, w, h);
        rightX -= 12;
    };
    placeRight (settingsButton, touch::minTapTarget, touch::minTapTarget);
    systemMonitor.setBounds (juce::Rectangle<int> (getWidth() - gridSide - SystemMonitor::preferredWidth,
                                                   topY + controlH + 14, SystemMonitor::preferredWidth, SystemMonitor::preferredHeight));
    systemMonitor.toFront (false);
    placeRight (cpuPill, 108, 52);
    if (tempPill.isVisible())
        placeRight (tempPill, 108, 52);
    if (retryAudioButton.isVisible())
        placeRight (retryAudioButton, 72, touch::minTapTarget);
    placeRight (liveButton, touch::minTapTarget, touch::minTapTarget);
    if (wifiButton.isVisible())
    {
        // The two status icons share one narrow column, Wi-Fi above Bluetooth.
        constexpr int iconSize = 24, iconGap = 4, columnWidth = 26;
        rightX -= columnWidth;
        const int columnTop = topY + (controlH - (2 * iconSize + iconGap)) / 2;
        wifiButton.setBounds (rightX + (columnWidth - iconSize) / 2, columnTop, iconSize, iconSize);
        bluetoothButton.setBounds (rightX + (columnWidth - iconSize) / 2, columnTop + iconSize + iconGap, iconSize, iconSize);
        rightX -= 12;
    }
    placeRight (redoButton, touch::minTapTarget, touch::minTapTarget);
    placeRight (undoButton, touch::minTapTarget, touch::minTapTarget);

    const int snapWidth = juce::jmin (snapshotBar.getPreferredWidth(),
                                      juce::jmax (0, rightX - 12 - x - 6));
    const int snapY = juce::jmax (2, topY + (controlH - snapshotBar.getPreferredHeight()) / 2);
    snapshotBar.setBounds (x + 6, snapY, snapWidth, snapshotBar.getPreferredHeight());

    area = getLocalBounds().withTrimmedLeft (gridSide).withTrimmedRight (gridSide)
              .withTrimmedTop (gridTop).withTrimmedBottom (gridBottom);

    // `area` now spans the FULL space between the top bar and the footer.
    // The chain always fills ALL of it -- the parameter drawer, when open,
    // OVERLAYS on top of the bottom portion instead of shrinking this area
    // any more, per user request 2026-09-10 ("a aba que tem os knobs...
    // vai sobrepor as linhas").
    //
    // Tiles are SQUARE (blockWidth == blockHeight) sized so exactly
    // chainColumns (8) fit the available width, per user request
    // 2026-09-10 ("ele tem q ser quadrados n retangulos"). Almost always
    // more vertical room than 4 square tiles need, though -- rather than
    // stretch them into rectangles again, that leftover becomes rowGap
    // between rows instead ("n tem problema se tiver espaço entre eles"),
    // so the 4-row BLOCK as a whole still spans the full height even
    // though the individual tiles stay a sensible size.
    // A thin desktop-style strip, not touch::minTapTarget -- that made it
    // comically thick (user report 2026-09-12, "bizarramente grossa"). The
    // real reason it looked unusable before wasn't its width at all:
    // layoutChain() was erasing its own scroll range out from under it (see
    // drawerScrollPadding's comment) -- fixed separately, so this can be a
    // sane width. Declared here (before chainContentWidth) rather than down
    // by its own setBounds() call so the two can't drift out of sync again
    // the way they did when this used to be a separate literal there --
    // that's the exact bug behind "o 8 bloco ta cortando".
    const int scrollBarWidth = 14;
    blockWidth = 108;
    blockHeight = 108;
    rowGap = 42;

    auto chainRow = area;
    chainRowTop = chainRow.getY() + chainTopPadding;

    chainScrollBar.setBounds (juce::Rectangle<int> (getWidth() - scrollBarWidth, area.getY(), scrollBarWidth, area.getHeight()));
    leftGutterColumn = chainRow.removeFromLeft (ioWidth + cableLane);
    rightGutterColumn = chainRow.removeFromRight (ioWidth + cableLane);
    chainViewport.setBounds (chainRow);
    layoutChain();

    // The detail drawer only exists once a block is selected. Its height
    // fits whatever the current processor actually needs (so a 1-2 knob
    // pedal never scrolls), floored at enough for one knob row and capped
    // at ~45% of the window -- it used to just always fill a quarter
    // of the window regardless of content, which either clipped a
    // knob-heavy processor or left a tiny 1-2 knob one scrolling for no
    // reason. See AGENT.md's UI/UX Design Philosophy: a drawer, never a
    // permanent desktop-style panel -- and now, per the OVERLAY change
    // above, positioned over the bottom of the SAME area the chain just
    // used rather than carved out of it beforehand.
    int panelHeight = 0;
    if (selectedProcessor != nullptr)
    {
        constexpr int floorForOneKnobRow = 240; // one unified button row + exactly one row of knobs
        const int cap = juce::jmax ((int) (getHeight() * 0.45f), floorForOneKnobRow);
        const int preferred = parameterPanel.getPreferredContentHeight (area.getWidth());
        panelHeight = juce::jmin (area.getHeight(), juce::jmin (preferred, cap));
    }
    parameterPanel.setBounds (area.removeFromBottom (panelHeight));
    parameterPanel.setVisible (panelHeight > 0);

    // The drawer covers the bottom panelHeight px of the SAME chain area it
    // overlays (see above) without shrinking chainViewport's own bounds --
    // so without this, any row underneath it would just be permanently
    // hidden with no way to reach it. Recording it here (ALWAYS, not just
    // when panelHeight > 0 -- closing the drawer has to clear it back to 0
    // just as reliably) and re-running layoutChain() lets it bake the
    // padding into chainContainer's height itself, so the padding survives
    // every later re-layout, including the ones triggered BY scrolling
    // (chainViewport.onScrolled -> layoutChain()) -- see the member's
    // comment for the loop that was silently erasing it before. Per user
    // request 2026-09-11 ("quando abrir tipo o tab por cima... coloca em
    // ver um scrollbar").
    drawerScrollPadding = panelHeight;
    layoutChain();

    if (panelHeight > 0)
    {
        // Overlays the chain -- must paint after it, see chainViewport's add
        // order. chainScrollBar deliberately stays BEHIND this: the drawer
        // covering its lower portion (down where "Remove" etc. sit) is
        // correct z-order for an overlay, not a bug -- the part of the bar
        // above the drawer is still there to drag. An earlier pass brought
        // the scrollbar in FRONT of the drawer instead, which visibly
        // covered the drawer's own buttons (user report 2026-09-12, "ela ta
        // por cima do botao remove").
        parameterPanel.toFront (false);

        // Auto-scroll the just-selected block into the part of the
        // viewport the drawer DOESN'T cover -- selecting a block on row 3
        // or 4 is exactly what opens the drawer that can then hide it, so
        // making the user manually scroll to see what they just selected
        // would be circular. Per user request 2026-09-12 ("se for pra
        // editar um efeito dessas linhas, tem que ser automatico o
        // scroll").
        for (auto* block : blocks)
        {
            if (&block->processor != selectedProcessor)
                continue;

            const int visibleHeight = chainViewport.getHeight() - panelHeight;
            const int currentTop = chainViewport.getViewPositionY();
            int target = currentTop;

            if (block->getBottom() > currentTop + visibleHeight)
                target = block->getBottom() - visibleHeight;
            if (block->getY() < target)
                target = block->getY();

            target = juce::jlimit (0, juce::jmax (0, chainContainer.getHeight() - chainViewport.getHeight()), target);
            chainViewport.setViewPosition (chainViewport.getViewPositionX(), target);
            break;
        }
    }

    // Closing the drawer shrinks chainContainer back down (the padding
    // above only applies while panelHeight > 0), but the viewport's
    // current scroll position doesn't necessarily snap back to 0 on its
    // own in the same call -- left stale for one frame, getViewPositionY()
    // in paint()'s connector code would read a leftover non-zero offset
    // against content that no longer has anywhere for it to point,
    // visibly detaching the connector from the rows it's supposed to
    // touch. Explicitly clamped here so it's never stale. Fixed 2026-09-11
    // ("lado direito ali ainda ta bugado").
    chainViewport.setViewPosition (chainViewport.getViewPositionX(),
                                    juce::jlimit (0, juce::jmax (0, chainContainer.getHeight() - chainViewport.getHeight()),
                                                  chainViewport.getViewPositionY()));
    syncChainScrollBar();
}

void MainComponent::syncChainScrollBar()
{
    const int contentHeight = chainContainer.getHeight();
    const int visibleHeight = juce::jmax (1, chainViewport.getMaximumVisibleHeight());

    chainScrollBar.setRangeLimits (0.0, (double) juce::jmax (contentHeight, visibleHeight), juce::dontSendNotification);
    chainScrollBar.setCurrentRange ((double) chainViewport.getViewPositionY(), (double) visibleHeight,
                                     juce::dontSendNotification); // never notify back -- this IS the response to a move
    chainScrollBar.setVisible (contentHeight > visibleHeight);
}

void MainComponent::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &chainScrollBar)
        chainViewport.setViewPosition (chainViewport.getViewPositionX(), (int) newRangeStart);
}

void MainComponent::paint (juce::Graphics& g)
{
    const auto& t = theme::current();
    g.fillAll (t.background);

    const auto topBar = juce::Rectangle<float> (0.0f, 0.0f, (float) getWidth(), (float) topBarHeight);
    if (t.blockStyle == theme::BlockStyle::glow)
    {
        juce::ColourGradient topBarGradient (t.surface.darker (0.25f), 0.0f, 0.0f,
                                              t.background, 0.0f, (float) topBarHeight, false);
        g.setGradientFill (topBarGradient);
        g.fillRect (topBar);
    }
    else if (t.blockStyle == theme::BlockStyle::topStripe)
    {
        g.setColour (t.surface);
        g.fillRect (topBar);
    }
    g.setColour (t.line);
    g.drawLine (0.0f, (float) topBarHeight - 0.5f, (float) getWidth(), (float) topBarHeight - 0.5f, 1.0f);

    // Prototype .lane .lab: "LINE n" in 10 px dim caps, letter-spaced, just above each row's input tile.
    {
        g.setColour (t.textDim);
        g.setFont (juce::Font (juce::FontOptions (10.0f)).withExtraKerningFactor (0.1f));
        for (int row = 0; row < numRows; ++row)
        {
            const auto& tile = rowInputBlocks[(size_t) row];
            if (! tile.isVisible())
                continue;
            const int rowTop = tile.getBounds().getCentreY() - blockHeight / 2;
            const int labelY = juce::jmin (tile.getY() - 22, rowTop - 2);
            if (labelY < topBarHeight + 2)
                continue;
            g.drawText ("LINE " + juce::String (row + 1), tile.getX(), labelY, 120, 12, juce::Justification::centredLeft);
        }
    }

    // Cable-lane stubs: the prototype's .wire runs left:96/right:96, i.e.
    // THROUGH the 22px lanes, touching each endpoint tile. ChainContainer's
    // seam line starts at the viewport's edge, so paint the two 22px stubs
    // here -- the gutters live outside the scrollable viewport.
    g.setColour (t.lineStrong);
    for (int row = 0; row < numRows; ++row)
    {
        const auto& inTile = rowInputBlocks[(size_t) row];
        const auto& outTile = rowOutputBlocks[(size_t) row];
        if (! inTile.isVisible() || ! outTile.isVisible())
            continue;
        const float y = (float) inTile.getBounds().getCentreY();
        g.drawLine ((float) inTile.getRight(), y, (float) chainViewport.getX(), y, 2.0f);
        g.drawLine ((float) chainViewport.getRight(), y, (float) outTile.getX(), y, 2.0f);
    }

    // Inter-row connectors: every row before the last occupied one connects
    // to the start of the next with ONE continuous line -- down through the
    // right gutter, across through ChainContainer's own seam line (drawn in
    // its paint(), same Y, spanning its full width so the two halves meet
    // exactly at its edges), then down into the left gutter -- rather than
    // two disconnected glyphs. Per user correction 2026-09-10 ("as linhas
    // se conectarem do final com o início da próxima"). Built as ONE Path
    // per side with a rounded corner at the bend (PathStrokeType::curved
    // plus an explicit quadraticTo) rather than two separate drawLine()
    // calls -- those left a visible notch at the joint (flat line caps
    // don't overlap cleanly at a right angle) and read as sharp/square
    // rather than the rounded look asked for -- per user correction
    // 2026-09-11 ("falta fechar a linha, tamos com um gap ali... deixa
    // mais redondo"). Same white-at-30% line language as ChainContainer's
    // own lines throughout.
    g.setColour (theme::current().lineStrong);

    // No inset needed any more: the scrollbar lives at the window's right
    // edge (chainScrollBar), not on top of the viewport's own, so nothing
    // overlaps the connector's rightmost reach.
    const float rightEdge = (float) chainViewport.getRight();
    const float leftEdge = (float) chainViewport.getX();
    constexpr float cornerRadius = 10.0f;

    // The rows themselves live inside chainViewport and move when it's
    // scrolled (see resized()'s comment on the drawer-open scroll
    // padding); these stub coordinates are absolute/unscrolled, so the
    // current scroll position has to be subtracted to stay lined up with
    // wherever the content actually is right now -- kept in sync via
    // visibleAreaChanged() triggering a repaint(). Fixed 2026-09-11 (was
    // the cause of a small but real gap between the stub and the row it's
    // supposed to touch whenever the chain had scrolled at all).
    const int scrollOffset = chainViewport.getViewPositionY();

    // One connector per row that feeds another row -- NOT one per pair of
    // consecutive rows. Rows are independent until explicitly linked (user
    // decision 2026-09-11: "some -- só conecta o que eu escolher"), so a
    // link can also skip rows or run upwards, and two adjacent rows with no
    // link between them correctly show nothing.
    for (int row = 0; row < numRows; ++row)
    {
        const auto& routing = rowRouting[(size_t) row];

        for (int target = 0; target < numRows; ++target)
        {
        if (! routing.toRows[(size_t) target])
            continue;

        const auto rowCentreY = [this, scrollOffset] (int r)
        {
            return (float) chainRowTop + (float) r * (float) (blockHeight + rowGap)
                    + (float) blockHeight * 0.5f - (float) scrollOffset;
        };

        const float fromY = rowCentreY (row);
        const float toY = rowCentreY (target);
        const float bendDir = toY > fromY ? 1.0f : -1.0f; // links can run upwards too

        // Cross in the GAP immediately beyond the source row, never at the
        // midpoint between the two rows -- for a link that skips a row the
        // midpoint lands exactly on the skipped row's own signal line, which
        // read as the connector being superimposed on it (user report
        // 2026-09-11: "ele fica sobreposto com a linha normal").
        const float crossY = fromY + bendDir * ((float) blockHeight * 0.5f + (float) rowGap * 0.5f);

        // Out of the source row's right end, around through the right
        // gutter, across (ChainContainer draws that middle span), then down
        // the left gutter and into the target row's left end.
        const float rightX = (float) rightGutterColumn.getRight() - cableLane * 0.5f;
        juce::Path rightSide;
        rightSide.startNewSubPath (rightEdge, fromY);
        rightSide.lineTo (rightX - cornerRadius, fromY);
        rightSide.quadraticTo (rightX, fromY, rightX, fromY + cornerRadius * bendDir);
        rightSide.lineTo (rightX, crossY - cornerRadius * bendDir);
        rightSide.quadraticTo (rightX, crossY, rightX - cornerRadius, crossY);
        rightSide.lineTo (rightEdge, crossY);
        g.strokePath (rightSide, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float leftX = (float) leftGutterColumn.getX() + cableLane * 0.5f;
        juce::Path leftSide;
        leftSide.startNewSubPath (leftEdge, crossY);
        leftSide.lineTo (leftX + cornerRadius, crossY);
        leftSide.quadraticTo (leftX, crossY, leftX, crossY + cornerRadius * bendDir);
        leftSide.lineTo (leftX, toY - cornerRadius * bendDir);
        leftSide.quadraticTo (leftX, toY, leftX + cornerRadius, toY);
        leftSide.lineTo (leftEdge, toY);
        g.strokePath (leftSide, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
}

} // namespace openguitarmultifx
