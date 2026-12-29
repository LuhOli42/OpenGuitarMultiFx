#pragma once

#include "ChainContainer.h"
#include "EffectBlockComponent.h"
#include "EffectBuildPool.h"
#include "FooterBar.h"
#include "RowEndpointBlock.h"
#include "OverlayHost.h"
#include "ParameterPanel.h"
#include "PresetBadge.h"
#include "BypassPedalXml.h"
#include "ExpressionPedal.h"
#include "MidiSettingsPages.h"
#include "TunerSettings.h"
#include "LiveTilesXml.h"
#include "RawMidiInput.h"
#include "BleMidiInput.h"
#include "SystemMonitor.h"
#include "NetworkCards.h"
#include "SceneMidi.h"
#include "SnapshotBar.h"
#include "LiveOverlay.h"
#include "TunerOverlay.h"
#include "UndoHistory.h"
#include "SnapshotPresetXml.h"
#include "../EffectRegistry.h"
#include "EffectProbeStore.h"
#include "../Engine/AudioEngine.h"
#include "../Presets/PresetManager.h"
#include "../Presets/PresetLibrary.h"
#include "../Tone3000/Tone3000Manager.h"
#include "../Updater/AppUpdater.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace openguitarmultifx
{

/** Plain juce::Viewport, plus a callback for when it scrolls --
    visibleAreaChanged() is a virtual on Viewport itself (not a separate
    Listener interface), so this exists purely to expose it as a
    std::function MainComponent can hook without inheriting from Viewport
    itself. Used to keep the gutter connector stubs MainComponent::paint()
    draws (absolute-coordinate lines that touch the chain's rows) in sync
    whenever the chain viewport scrolls -- see resized()'s comment on why
    it can scroll at all (drawer-open padding) and the bug that motivated
    this, fixed 2026-09-11. */
class AddEffectBrowserDialog;
class Tone3000Panel;
class MasterEqDialog;
class PresetBrowserDialog;

class ChainViewport : public juce::Viewport
{
public:
    std::function<void()> onScrolled;
    void visibleAreaChanged (const juce::Rectangle<int>&) override { if (onScrolled) onScrolled(); }
};

/**
    Dev-facing chain builder: add any registered effect, in any order, as
    many as you like (Quad Cortex's Grid is the reference point, minus
    presets and split/merge -- those come later). This is the first thing
    in the project that lets you SEE the chain instead of just trusting
    that AudioEngine/SignalGraph work from test output.

    Ownership: MainComponent is the one persistent owner of every
    EffectProcessor for as long as it's in the chain (`chain`). SignalGraph
    itself only ever holds non-owning pointers into that -- see
    SignalGraph.h for why. Removing a block moves it into `graveyard`
    instead of destroying it immediately: the just-superseded SignalGraph
    might still be mid-use on the audio thread for a moment, and that old
    graph still points at this processor.
*/
class MainComponent : public juce::Component,
                       private juce::Timer,
                       private juce::ScrollBar::Listener,
                       private juce::MidiInputCallback
{
public:
    /** Four rows, fixed -- the Quad Cortex Grid reference this follows is a
        fixed grid, and every row now has its own routing endpoints, so this
        is a real capacity rather than just "how many we draw". */
    static constexpr int numRows = 4;

    /** `hostedInPlugin`: the VST3/AU build -- the DAW owns the audio device and MIDI ports (see
        AudioEngine::setHosted), so no device is opened and no MIDI input is enumerated here. */
    explicit MainComponent (bool hostedInPlugin = false);
    ~MainComponent() override;

    /** The plugin's AudioProcessor drives the engine's hosted entry points (hostPrepare/hostProcess). */
    AudioEngine& getAudioEngine() noexcept { return audioEngine; }

    /** Plugin state (getStateInformation / setStateInformation): the whole rig as preset XML. Message thread. */
    std::unique_ptr<juce::XmlElement> createStateXml() const { return buildPresetXml(); }
    void restoreStateXml (const juce::XmlElement& xml);

    /** MIDI from the host, already moved off the audio thread by the plugin -- same handling as a MIDI port. */
    void handleHostMidi (const juce::MidiMessage& message) { handleMidiMessage (message, false); }

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** `--window-snapshot <file> <screen>` hook: opens one overlay screen
        (presets | tuner | eq | settings | live) before the off-screen render. */
    void openOverlayForSnapshot (const juce::String& screen);

private:
    /** targetGridSlot is a grid cell (row*chainColumns+col), not an array
        index -- see EffectBlockComponent::gridSlot's comment. < 0 (the
        default) means "no preference, append after the highest occupied
        slot". */
    /** `cabSelection` >= 0 writes the processor's `*_cab` page-2 selector before
        the block goes live (the add-effect browser's 'Amp'/'Amp + Cab' rows);
        -1 leaves the parameter's own default. */
    void addEffect (const juce::String& registryName, int targetGridSlot = -1, int cabSelection = -1,
                    std::unique_ptr<EffectProcessor> ready = nullptr);
    /** Builds and prepares the processor on a worker thread (the amps and circuit models take long on the slow cores), then
        hands it to addEffect() on the message thread, so the UI keeps animating meanwhile. */
    void addEffectAsync (const juce::String& registryName, int targetGridSlot, int cabSelection);
    void removeEffect (EffectProcessor* processor);
    void handleBlockDragEnded (EffectBlockComponent& block);
    void selectBlock (EffectProcessor* processor);
    void rebuildSignalGraph();
    void layoutChain();
    void showAddEffectMenu (int targetGridSlot = -1);
    void showSettingsPanel();

    /** Applies (and saves) a rendering quality: the distortion pedals already in the chain are rebuilt at the new
        oversampling, keeping their knob values and bypass state. */
    void applyRenderQuality (EffectRegistry::OversamplingQuality quality);
    void showPresetsPanel();
    void showTuner();
    /** Footswitch / tap: opens the tuner, or closes it when it is already up. */
    void toggleTuner();
    void refreshTunerOverlay();
    /** Silences the output while the tuner is open (and gives the volume back after). */
    void applyTunerMute (bool mute);
    void showMasterEq();
    /** Stage-mode screen (redesign card 6): giant preset, TUNER/BPM and the
        eight scene tiles -- see LiveOverlay.h. Opened from the top bar's
        LIVE button. */
    void showLive();
    /** Pushes the live preset/scene/BPM state into the Live card, when one
        is open -- called from updatePresetDisplay() (every snapshot/preset
        change) and timerCallback() (BPM). */
    void refreshLiveOverlay();
    /** Stage screen, EDIT mode: pick what one of the eight big buttons does (a scene, one effect on/off, or nothing). */
    void showLiveTileMenu (int slot);
    void pressLiveTile (int slot);
    std::unique_ptr<juce::XmlElement> buildPresetXml() const;
    void applyPresetXml (const juce::XmlElement& xml);
    /** Saves under `name`, reusing its existing number if `name` is already a
        saved preset (a resave, not a new slot) or assigning the next free
        one otherwise. Updates currentPresetName/Number and the top bar either way. */
    void savePresetAs (const juce::String& name);
    /** The one real "load this preset and make it live" path -- both the
        preset list dialog and an incoming MIDI Program Change call this,
        rather than each having its own copy of load->apply->update-display. */
    void loadPresetByName (const juce::String& name);
    /** Previous/next preset for the top-bar chevrons -- wraps through the library by preset number. */
    void stepPresetBy (int delta);
    void updatePresetDisplay();
    /** The loaded preset's state as it was right after loading/saving it -- what isPresetDirty() compares against.
        Taken from buildPresetXml(), not from the file, so it reflects exactly what this build would write. */
    void capturePresetBaseline();
    /** True when a preset is loaded and the chain no longer matches its baseline (any knob, bypass, block, routing
        or MIDI Learn change). Shown as " *" after the preset name. */
    bool isPresetDirty() const;
    /** Loads `name`, first asking Save / Discard / Cancel if the current preset has unsaved changes. Only for the
        on-screen browser: a MIDI Program Change discards silently, like a hardware pedalboard does on stage.
        `onLoaded` (optional) fires only once the target is actually loaded -- which can be on the ChoiceCard's
        callback, not this call, when the prompt shows. */
    void loadPresetAskingToSave (const juce::String& name, std::function<void()> onLoaded = nullptr);

    /** The preset browser's 'New' button (moved off the top bar into the
        browser's tab row per user request 2026-10-12): back to a clean board
        (empty chain, the launch default routing, fresh snapshots, no name)
        without deleting effects one by one. Asks Save / Discard / Cancel
        first when the loaded preset has unsaved changes, like
        loadPresetAskingToSave(). `onReset` (optional) fires only once the
        board is actually cleared -- immediately when there's nothing to
        save, or inside the prompt's Save/Discard path; never on Cancel. */
    void newPresetAskingToSave (std::function<void()> onReset = nullptr);
    void newPreset();

    /** Recalls snapshot `index` (0-7 = A-H) on the live chain: stores the
        live param/bypass state into the OUTGOING snapshot first (the doc's
        Recall semantics -- an edit stays in the snapshot it was made in),
        then writes the incoming snapshot's params + bypass flags into the
        SAME processors. The SignalGraph is never rebuilt, so the switch is
        gapless and bypass changes ride processWithBypass()'s crossfade +
        trails (docs/PresetsAndSnapshots.md). */
    void selectSnapshot (int index);
    /** Captures the live chain into `snapshots[currentSnapshot]` -- where
        unsaved knob edits live until the preset is saved or discarded. */
    void storeCurrentSnapshot();
    /** Press-and-hold menu of snapshot `index` on the A-H bar: Rename..., Colour, Copy to A-H. Names and colours are
        part of the preset (a change marks it unsaved); copying overwrites only the target's knobs/bypass, it keeps the
        target's own name and colour. */
    void showSnapshotMenu (int index);
    void showSnapshotEditor (int index, int newFromScene);
    /** Pedal -> scene (docs/PresetsAndSnapshots.md, "Footswitch"): learn or clear the footswitch CC for scene
        `action` (0-7, or scenemidi::nextScene / previousScene). Learning arms the action; the next CC press on any
        MIDI input is bound to it. Global, saved in scene_midi.xml -- not part of a preset. */
    void toggleScenePedal (int action);
    /** Pedal -> effect on/off (BypassPedalXml.h): press and hold a block on the grid for its footswitch menu. The
        learned CC flips that block's bypass on every stomp. Per preset. */
    void showBypassPedalMenu (EffectProcessor* processor);
    void toggleBypassPedal (EffectProcessor* processor);
    void refreshBypassPedalDisplay();
    /** A CC drives one thing -- scene, effect on/off or knob. Called before a CC is learned onto any of them.
        An expression pedal's CC survives a knob being learned on it (that is how a knob gets onto the pedal), but not
        a footswitch-type binding. */
    void freeCcForLearning (int cc, bool learningKnob = false);
    /** Settings -> MIDI: every learned assignment, and removing one. */
    std::vector<MidiMappingRow> describeMidiMappings() const;
    void removeMidiMapping (const MidiMappingRow& row);
    /** "Wah", or "Delay #2" when the chain holds more than one block of that name. */
    juce::String describeBlock (const EffectProcessor* processor) const;
    EffectProcessor* processorOwning (const juce::AudioParameterFloat* param) const;
    /** Settings -> Expression. */
    ExpressionPedalStatus expressionPedalStatus (int index) const;
    void toggleExpressionLearn (int index);
    void toggleExpressionCalibration (int index);
    /** Auto-engage: switches every block with a knob learned on pedal `index`'s CC on or off. */
    void setExpressionBlocksOn (int index, bool on);
    void cancelOtherLearning();
    /** Links/unlinks `param` to expression pedal `pedal` (a knob follows one controller, so its other bindings go). */
    void toggleExpressionLink (juce::AudioParameterFloat* param, int pedal);
    std::vector<ParameterPanel::PedalLink> pedalLinksFor (juce::AudioParameterFloat* param) const;
    /** "Link knobs" mode: Settings closes, the banner shows, the drawer's knobs get link chips. -1 = off. */
    void setExpressionLinkMode (int pedal);
    int expressionLinkMode = -1;
    class LinkBanner;
    std::unique_ptr<LinkBanner> linkBanner;
    void refreshScenePedalDisplay();
    void copySnapshot (int from, int to);
    /** "+" on the scene bar: a new scene after the last one, holding `source`'s values (the live scene by default --
        "carrega o valor da scene ai como default"), and switches to it. No-op when all eight are in use. */
    void addSnapshot (int source);
    /** Hold "+": pick which scene the new one copies. */
    void addSnapshotAndEdit (int source);
    /** Removes scene `index`; later scenes move up a letter (names and colours with them). The last scene stays. */
    void removeSnapshot (int index);
    juce::Colour colourOfSnapshot (int index) const;
    /** Pushes the live snapshot's colour everywhere it owns the accent: the
        LookAndFeel's app accent (knob fill, scrollbar thumb, button borders
        without a per-effect override, popup highlight, meter fill) and the
        FooterBar's colour strip -- user request 2026-10-12 ("a cor
        principal tbm pode estar atrelada ao snapshot q estarmos"). Called
        from updatePresetDisplay(), which already runs on every snapshot
        switch, colour edit and preset load. */
    void applySnapshotAccent();
    /** True when `param` of `processor` has a different value in any other snapshot than it has live now. */
    bool snapshotVaries (EffectProcessor* processor, juce::AudioParameterFloat* param) const;
    /** Re-fits every snapshot's block list to the chain's current size --
        pads missing entries from live state (new blocks, or slots an old
        preset never stored) and drops extras. Called after preset load and
        every structural chain edit. */
    void normaliseSnapshots();
    void closePresetCardsAndReopenList();
    static juce::File getModelsDirectory();
    static juce::File getPresetsDirectory();

    void timerCallback() override;

    /** MIDI thread -- never touches PresetManager/the chain directly, only
        hops to the message thread first. See MainComponent.cpp for why. */
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    /** Every MIDI input ends here; `bluetooth` = from BleMidiInput, so its CCs get their own keys (MidiSourceCc.h). */
    void handleMidiMessage (const juce::MidiMessage& message, bool bluetooth);

    /** Same "outlives the object" guard Tone3000Manager uses for its own
        callAsync callbacks: set false in the destructor, captured by value
        (not `this`) in the MIDI handler's callAsync lambda, checked before
        touching `this` -- a Program Change that arrived just before
        shutdown then simply does nothing instead of touching a
        half-destroyed MainComponent. */
    std::shared_ptr<std::atomic<bool>> aliveFlag = std::make_shared<std::atomic<bool>> (true);

    /** Where one row gets its audio from and where it sends it. Rows are
        INDEPENDENT by default -- nothing is connected until you pick it on
        the row's own endpoint tiles, per user decision 2026-09-11 ("some --
        só conecta o que eu escolher"). The old behaviour, where row N
        always implicitly flowed into row N+1, is gone. */
    struct RowRouting
    {
        int inputChannel = -1;   // device input channel feeding this row; -1 = unfed

        // A row's output can go to SEVERAL places at once -- that's a split
        // (user request 2026-09-11: "out 1 pra linha 2 e 3 ao mesmo tempo,
        // sinal splitado"). Destinations are independent toggles, not one
        // choice, so "device output AND line 3" is expressible too.
        //
        // Physical outputs: any number at once (an output split, 2026-11-20 --
        // the same row on Out 1/2 and Out 3/4). Each is a whole pair or only
        // its L / R channel (the row folded to mono) -- e.g. a guitar row on
        // Out 1 and a bass row on Out 2 of the same pair.
        std::vector<OutputRoute> deviceOutputs;
        std::array<bool, numRows> toRows {};
        std::array<LaneLink, numRows> rowLinks {};   // level/polarity/channel map of each toRows link (phase 3)

        bool toDevice() const { return ! deviceOutputs.empty(); }

        /** Adds the route, or removes it if it is already there. */
        void toggleDeviceOutput (OutputRoute route)
        {
            const auto it = std::find_if (deviceOutputs.begin(), deviceOutputs.end(),
                                          [&] (const OutputRoute& o) { return o.sameDestination (route); });
            if (it != deviceOutputs.end())
                deviceOutputs.erase (it);
            else
                deviceOutputs.push_back (route);
        }

        bool feedsAnything() const
        {
            if (toDevice())
                return true;
            for (const bool t : toRows)
                if (t)
                    return true;
            return false;
        }
    };

    void showRowInputMenu (int row);
    /** Every row currently sending its audio into `row` -- can be more than
        one (a merge, summed by SignalGraph; see Source/Engine/SignalGraph.h).
        Empty if nothing feeds it. */
    std::vector<int> feedersFor (int row) const;
    void showRowOutputMenu (int row);
    /** Level / polarity / balance / channel map of every destination of `row` (RouteEditorCard). */
    void showRowRouteEditor (int row);
    /** "Line 2, 3" / "Out 1/2 + Line 3" -- what a row's output tile shows. */
    juce::String describeRowDestinations (int row) const;
    /** "Line 1 + Line 2" -- what a row's input tile shows when fed by more
        than one other row (a merge). */
    juce::String describeRowFeeders (const std::vector<int>& feeders) const;
    juce::String describeRowFeedersDetail (const std::vector<int>& feeders) const;
    juce::String describeRowDestinationDetail (int row) const;
    void refreshRowEndpoints();

    void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override;
    /** Pushes the viewport's current scroll state into chainScrollBar (and
        hides it when there's nothing to scroll). Called whenever either the
        content size or the scroll position changes. */
    void syncChainScrollBar();

    EffectRegistry registry;
    EffectProbeStore probeStore; // before addEffectPool: the pool is joined first
    EffectBuildPool addEffectPool; // declared after `registry`: joined first on destruction
    AudioEngine audioEngine;
    Tone3000Manager tone3000;

    // Long-lived here (not inside the Settings card, which gets rebuilt on
    // every open) so a running check/download isn't orphaned when the
    // overlay closes.
    AppUpdater appUpdater { juce::JUCEApplication::getInstance() != nullptr
                                ? juce::JUCEApplication::getInstance()->getApplicationVersion()
                                : juce::String ("0.0.0-dev") };

    std::vector<std::unique_ptr<EffectProcessor>> chain;
    juce::OwnedArray<EffectBlockComponent> blocks;
    EffectProcessor* selectedProcessor = nullptr;

    struct RetiredProcessor
    {
        std::unique_ptr<EffectProcessor> processor;
        juce::uint32 retiredAtMs;
    };
    std::vector<RetiredProcessor> graveyard;

    // MIDI CC -> parameter mapping ("MIDI Learn"). An expression pedal is a
    // continuous CC source learned onto a knob here; its calibration/curve
    // (Settings -> Expression) is applied in handleMidiCc. Saved per preset
    // (MidiLearnPresetXml.h). Cleared per-parameter in
    // removeEffect() so a removed block can never leave a dangling
    // AudioParameterFloat* behind in either map.
    // A multimap: an expression pedal's CC can drive several knobs; any other CC drives one (learning replaces it).
    std::multimap<int, juce::AudioParameterFloat*> midiCcBindings;
    juce::AudioParameterFloat* midiLearnArmedParam = nullptr;
    void handleMidiCc (int ccNumber, int ccValue);
    exppedal::Settings expressionPedals;  // global, expression_pedals.xml
    std::array<exppedal::AutoEngage, exppedal::numPedals> expressionAuto;
    std::array<int, exppedal::numPedals> expressionLastRaw { -1, -1 };
    int expressionLearnArmed = -1;
    int expressionCalibrating = -1;
    exppedal::Calibrator expressionCalibrator;
    bypasspedal::Bindings bypassPedals;
    EffectProcessor* bypassPedalArmed = nullptr;
    scenemidi::StompDetector bypassStomps;
    scenemidi::Bindings sceneMidi;
    tunersettings::Settings tunerSettings;
    livetiles::Layout liveTiles = livetiles::defaultLayout(); // per preset (<LiveTiles>), see LiveTilesXml.h
    scenemidi::StompDetector tunerStomps;
    bool tunerMidiArmed = false;
    scenemidi::StompDetector tapStomps;
    scenemidi::StompDetector learnStomps;   // is this message the stomp an armed pedal learn should take
    bool tapMidiArmed = false;
    void refreshTapPedal();
    int audioStatTicks = 0;               // timerCallback ticks since the last AudioStats log line
    juce::uint32 overBudgetAccum = 0;
    juce::uint32 clickInAccum = 0, clickOutAccum = 0, clickLateAccum = 0;
    float clickBiggest = 0.0f;
    bool tunerMuted = false;
    float tunerSavedGainDb = 0.0f;
    TunerOverlay* tunerOverlay = nullptr; // non-owning: OverlayHost owns the card
    std::unique_ptr<RawMidiInput> rawMidi;   // only when the kernel has no ALSA sequencer (see RawMidiInput.h)
    std::unique_ptr<BleMidiInput> bleMidi;   // same condition: Bluetooth LE MIDI controllers via BlueZ (BleMidiInput.h)
    int sceneMidiArmed = scenemidi::noAction;
    void clearMidiBindingsFor (EffectProcessor* processor);

    // Chain tile size -- SQUARE (blockWidth == blockHeight always) and
    // derived fresh in every resized() call from the available width so
    // exactly chainColumns (8) fit across, not a fixed constant. Leftover
    // VERTICAL space (there's almost always more of it than 4 square tiles
    // need) becomes rowGap between rows instead of stretching the tiles
    // into rectangles -- see resized()'s comment for the maths. Per user
    // request 2026-09-10: "ele tem q ser quadrados n retangulos, n tem
    // problema se tiver espaço entre eles".
    int blockWidth = 122, blockHeight = 122;
    int rowGap = 8;

    // How many blocks fit per row -- a fixed policy now (8), not derived
    // from the window width the way it used to be (blockWidth is derived
    // FROM this instead, see above) -- a row that just kept growing
    // sideways with the window stopped reading as "one pedalboard row" per
    // user request 2026-09-10.
    int chainColumns = 8;

    // How many of the up-to-maxVisibleRows rows are actually occupied right
    // now (blocks + the add-tile) -- set by resized(), used to know which
    // row gets the real IN tile (always row 0) and which gets the real OUT
    // tile (always the last occupied row, not always row 0 the way a
    // single fixed-height IO gutter used to assume). Rows in between get a
    // "continues to next row" connector instead -- see paint().
    int chainUsedRows = 1;

    // The full-height gutter columns either side of the chain, and the Y
    // where row 0 starts -- captured in resized() (only changes when the
    // window itself resizes) and reused by every layoutChain() call
    // (block add/remove/drag, not just a real window resize) to reposition
    // IN/OUT and place the inter-row connector glyphs paint() draws.
    juce::Rectangle<int> leftGutterColumn, rightGutterColumn;
    int chainRowTop = 0;

    // How much extra height the open parameter drawer is currently adding
    // to chainContainer, ON TOP of what the rows themselves need -- that
    // extra room is the only thing that makes scrolling possible while the
    // drawer overlays the bottom rows. layoutChain() has to bake this in
    // every time it sets chainContainer's height, not just once right
    // after resized() computes it: layoutChain() also runs from
    // chainViewport.onScrolled (so dragging the scrollbar re-triggers it),
    // and if it recomputed height from the rows alone it would silently
    // erase this padding on the very first scroll -- which is exactly what
    // was making the scrollbar disappear the instant resized() finished
    // (user report 2026-09-12, screenshot showing no scrollbar at all).
    int drawerScrollPadding = 0;

    ChainViewport chainViewport;
    ChainContainer chainContainer;

    // The chain's scrollbar, pinned to the WINDOW's right edge rather than
    // the viewport's own (which sits well inside the window, left of the
    // IN/OUT gutter column -- a scrollbar floating in the middle of the
    // chain area, per user correction 2026-09-11 with an annotated
    // screenshot). The viewport's built-in bars are off; this one drives it
    // through the ScrollBar::Listener callback instead.
    juce::ScrollBar chainScrollBar { true };

    // One pair of endpoint tiles PER ROW, in the gutters either side of the
    // scrolling viewport: the left one picks which device input feeds that
    // row, the right one picks where the row goes -- a device output pair,
    // or another row (which is what draws the connector between them).
    // Replaced the single IN/OUT pair that used to sit on row 0 and the
    // last occupied row, per user request 2026-09-11 (an annotated
    // screenshot putting a "+" at both ends of every row).
    std::array<RowRouting, numRows> rowRouting;
    std::array<RowEndpointBlock, numRows> rowInputBlocks;
    std::array<RowEndpointBlock, numRows> rowOutputBlocks;

    // Tuner/BPM-tap/master-volume+EQ/IN-OUT-meters bar, always pinned at
    // the bottom -- see FooterBar.h.
    FooterBar footerBar;
    // >0 while a master-bus change (footer gain knob or EQ-band edit) is
    // waiting for its debounced save -- see timerCallback().
    int masterBusSaveCountdown = 0;
    float savedOutputMakeupDb = 0.0f; // master_bus.xml's makeupDb, written back as loaded (see the master-bus load)

    ParameterPanel parameterPanel;
    PresetManager presets { getPresetsDirectory() };
    // The browser's organisational view over the same presets directory
    // (tags, bank slots, setlists) -- see Source/Presets/PresetLibrary.h.
    // savePresetAs() carries its fields forward on every resave.
    PresetLibrary presetLibrary { getPresetsDirectory() };
    juce::String currentPresetName;   // empty = no preset loaded/saved since the last change
    int currentPresetNumber = 0;      // 0 = none yet; a real preset's number is always >= 1
    std::unique_ptr<juce::XmlElement> presetBaseline; // see capturePresetBaseline()
    bool presetDirty = false;         // last value shown in the title; refreshed every dirtyCheckIntervalTicks
    bool audioDeviceOk = true;        // false when the audio device failed to open; cpuLabel becomes a persistent warning
    int ticksUntilDirtyCheck = 0;
    static constexpr int dirtyCheckIntervalTicks = 10; // x 50ms timer: rebuilding the preset XML twice a second is plenty

    // presetBadge shows the prototype's .preset chip (number + snapshot letter,
    // name, bank/setlist subtitle). titleLabel is kept for the no-audio warning
    // path but is no longer part of the prototype top bar.
    PresetBadge presetBadge;
    juce::Label titleLabel { {}, "No preset loaded" };
    // Snapshots A-H of the live chain (docs/PresetsAndSnapshots.md, stage
    // 3): each stores every block's bypass + float params, kept in the same
    // chain order so `snapshots[i].blocks[j]` is chain[j]'s saved state in
    // snapshot i. All eight slots always exist; an old preset without a
    // <Snapshots> element loads as a single-state preset (every slot holding
    // the loaded values). Edits go into snapshots[currentSnapshot] on
    // switch/save -- see storeCurrentSnapshot().
    std::array<snapshotxml::Snapshot, snapshotxml::maxSnapshots> snapshots;
    int currentSnapshot = 0;
    // Scenes in use, A up to this letter (user request 2026-11-01: start with one, "+" adds up to eight). Slots past
    // it are ignored -- not recalled, not offered in menus -- and overwritten when "+" brings one back.
    int snapshotCount = 1;
    // The A-H recall strip next to the badge -- tap a letter to call
    // selectSnapshot(). This is the whole snapshot UI for stage 3; the
    // per-snapshot editor (names/colours/knob markers) is a later card.
    SnapshotBar snapshotBar;

    // Undo / Redo (user request 2026-11-01) over whole-board snapshots -- see UndoHistory. Polled from timerCallback().
    UndoHistory undoHistory;
    /** Prototype .ib/.chev chrome: raised cell, hairline border, drawn glyph. */
    class IconButton : public juce::Button
    {
    public:
        enum class Glyph { chevronLeft, chevronRight, undo, redo, live, wifi, bluetooth, save };
        explicit IconButton (Glyph glyphIn) : juce::Button ({}) , glyph (glyphIn) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

        /** A small, non-interactive status icon: no fill or border, dim until `lit`, then the app accent. */
        void setStatusOnly (bool statusOnlyIn) { statusOnly = statusOnlyIn; setInterceptsMouseClicks (! statusOnlyIn, ! statusOnlyIn); repaint(); }
        void setLit (bool litIn) { if (lit != litIn) { lit = litIn; repaint(); } }
        /** Draw a tick instead of the glyph for a moment (the save button's "saved" feedback). */
        void flashTick();
    private:
        Glyph glyph;
        bool statusOnly = false, lit = false, tick = false;
    };

    /** Prototype .cpu pill: "CPU 23%" plus the 3px load bar. */
    class CpuPill : public juce::Component
    {
    public:
        void setCpu (float average01, bool deviceOk);
        void paint (juce::Graphics& g) override;
    private:
        float cpu = 0.0f;       // drawn value, refreshed at most twice a second
        int shownPercent = -1, shownBarPx = -1;
        double lastFrameMs = 0.0;
        bool ok = true;
    };

    /** "TEMP 72°" plus a bar: the hottest thermal zone of the board (the Cubie has no heatsink, so this is the number to
        watch). Amber from 85 C, red from 95 C -- where the thermal guard starts capping the clocks. Hidden when the machine
        exposes no thermal zones (a desktop). */
    class TempPill : public juce::Component
    {
    public:
        void setCelsius (float c);
        void paint (juce::Graphics& g) override;
        std::function<void()> onTap; // toggles the live SystemMonitor
        void mouseUp (const juce::MouseEvent& e) override { if (touch::wasTap (e) && onTap) onTap(); }
    private:
        float celsius = 0.0f;
    };
    static float readHottestZoneCelsius();

    IconButton presetPrevButton { IconButton::Glyph::chevronLeft };
    IconButton presetNextButton { IconButton::Glyph::chevronRight };
    // One-tap resave of the loaded preset (user request 2026-11-18); accent-lit while there are unsaved changes.
    IconButton presetSaveButton { IconButton::Glyph::save };
    void quickSavePreset();
    IconButton undoButton { IconButton::Glyph::undo };
    IconButton redoButton { IconButton::Glyph::redo };
    int undoPollCounter = 0;
    void pollUndoHistory();
    void restoreUndoState (const juce::XmlElement& target);
    CpuPill cpuPill;
    TempPill tempPill;
    SystemMonitor systemMonitor;
    static juce::File systemMonitorFile();
    void setSystemMonitorShown (bool shown);
    bool wifiConnected = false, bluetoothConnected = false;
    int connectionPollCounter = 0;
    void openWifiCard();
    void openBluetoothCard();
    static bool readWifiConnected();
    static bool readBluetoothConnected();
    int tempPollCounter = 0;
    /** The retry action shown while no audio device is open -- see timerCallback()/resized(). */
    juce::TextButton retryAudioButton { "Retry" };

    /** Settings gear button, drawn (audit #93 item 6): the "..." glyph it
        replaced read as "more stuff", not "Settings", and leaned on a
        system-font glyph the final device build doesn't even have. Chrome
        (fill + accent border) still comes from the LookAndFeel's
        drawButtonBackground; only the cog mark is drawn on top. */
    class GearButton : public juce::Button
    {
    public:
        GearButton() : juce::Button ({}) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;
    };
    GearButton settingsButton;

    /** Top-bar LIVE button: opens the stage-mode LiveOverlay card. */
    IconButton liveButton { IconButton::Glyph::live };
    IconButton wifiButton { IconButton::Glyph::wifi };
    IconButton bluetoothButton { IconButton::Glyph::bluetooth };
    /** Non-owning: OverlayHost owns the card; nulled by its onDestroyed. */
    LiveOverlay* liveOverlay = nullptr;

    // Every popup that used to be a separate OS window (TONE3000 login,
    // search, installed-model list) is a card drawn on top of this window
    // instead -- see OverlayHost and AGENT.md's UI/UX Design Philosophy.
    OverlayHost overlayHost;
    // Cards built once and shown again (OverlayHost::pushPersistent): an open is a show, not a build + first paint.
    // Declared LAST so they are destroyed first, while the manager, updater, library and registry they use are alive.
    std::unique_ptr<Tone3000Panel> settingsPanel;
    std::unique_ptr<MasterEqDialog> masterEqDialog;
    std::unique_ptr<PresetBrowserDialog> presetBrowser;
    std::unique_ptr<AddEffectBrowserDialog> addEffectBrowser;
};

} // namespace openguitarmultifx
