#pragma once

/**
    Which build this is, decided at compile time by CMake (OGMFX_PLATFORM_BOARD / OGMFX_PLATFORM_PLUGIN; neither =
    desktop), so each build only carries the settings that mean something there:

      board   -- the aarch64 device image (Radxa Cubie A7S): Wi-Fi/Bluetooth, the fast-core Performance/Send modes,
                 the slow-core clock + system monitor + temperature, the board updater, and everything below.
      desktop -- the standalone app on a PC: the audio interface / sample rate / buffer, and everything below.
      plugin  -- the VST3/AU: the DAW owns the device, so only the sound/look/control settings (theme, quality,
                 TONE3000, MIDI Learn, expression pedals, about).

    Runtime switches that already exist (OGMFX_KIOSK, OGMFX_AUDIO_CPUS, RawMidiInput::isNeeded) still apply inside a
    build; this only decides what a build offers at all.
*/
namespace openguitarmultifx::platform
{

enum class Kind { board, desktop, plugin };

#if defined (OGMFX_PLATFORM_PLUGIN)
inline constexpr Kind kind = Kind::plugin;
#elif defined (OGMFX_PLATFORM_BOARD)
inline constexpr Kind kind = Kind::board;
#else
inline constexpr Kind kind = Kind::desktop;
#endif

inline constexpr bool isBoard = kind == Kind::board;
inline constexpr bool isPlugin = kind == Kind::plugin;

/** Wi-Fi / Bluetooth screens and top-bar indicators, the fast-core Performance and Send modes, the slow-core clock,
    the system monitor and temperature pill, the in-app updater. */
inline constexpr bool hasBoardSettings = isBoard;
/** Choosing the audio device's sample rate / buffer size (the plugin's host decides those). */
inline constexpr bool ownsAudioDevice = ! isPlugin;

inline const char* name() noexcept
{
    return isBoard ? "board" : isPlugin ? "plugin" : "desktop";
}

} // namespace openguitarmultifx::platform
