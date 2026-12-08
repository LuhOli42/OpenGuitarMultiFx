# VST3 / AU plugin

The whole app -- chain, presets, snapshots, settings -- as a plugin (`Source/Plugin/`). One `MainComponent` per plugin
instance, owned by the `PluginProcessor` and created with it, so closing the plugin window never stops the sound; the
editor only shows it, scaled from its fixed 1280x850 layout to whatever size the window is dragged to.

| | |
|---|---|
| Formats | VST3 on Linux / macOS / Windows, AU on macOS |
| Buses | mono or stereo in, stereo (or mono) out |
| MIDI in | CC + Program Change from the host, same handling as a MIDI port (MIDI Learn, preset switching) |
| State | the DAW project stores the rig as preset XML (`MainComponent::createStateXml`) |
| Audio device | the host's -- Settings shows "set by the host"; sample rate / buffer size come from the DAW |
| Presets | shared with the standalone app (same `OpenGuitarMultiFx/presets` folder) |

Builds: `.github/workflows/plugins.yml` (PRs, main, by hand, and every release -- the zips are attached to the GitHub
release). Locally on Linux the plugin is built with the app by `scripts/build.sh`:
`build/OpenGuitarMultiFxPlugin_artefacts/Release/VST3/OpenGuitarMultiFx.vst3` -> copy to `~/.vst3/`.

Installing:
- Linux: unzip into `~/.vst3/`.
- Windows: unzip into `C:\Program Files\Common Files\VST3\`.
- macOS: unzip the VST3 into `~/Library/Audio/Plug-Ins/VST3/` (AU: `~/Library/Audio/Plug-Ins/Components/`). The build is
  not signed or notarized, so clear the quarantine flag once:
  `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/OpenGuitarMultiFx.vst3`.

Plugin codes (`Ogmf` / `Ogfx` in CMakeLists.txt) are what a saved DAW project uses to find the plugin again: never
change them.

Not yet: tempo sync from the host transport, plugin parameters for host automation (MIDI Learn covers control for now),
signed/notarized macOS builds.
