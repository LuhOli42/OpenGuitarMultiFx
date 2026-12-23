# Guitar-TECHS DI excerpts

Source: https://zenodo.org/records/14963133 and https://guitar-techs.github.io/
Authors: Hegel Pedroza, Wallace Abreu, Ryan M. Corey, Iran R. Roman.
License: Creative Commons Attribution 4.0 International,
https://creativecommons.org/licenses/by/4.0/ . No endorsement implied.

Both excerpts are direct-input recordings from the project's P1 Ibanez PF300,
bridge pickup, recorded through an Audient iD14. They are 48 kHz, mono,
24-bit PCM. Absolute input-voltage calibration, guitar-volume setting, and
normalization at source are unknown; these files are validation inputs, not
physical reference measurements.

| Local file | Original archive entry | Extracted interval | Original ZIP CRC-32 | Local SHA-256 |
|---|---|---:|---|---|
| `p1-palm-mute-0-4s.wav` | `P1_techniques.zip`: `P1_techniques/audio/directinput/directinput_PalmMute.wav` | 0–4 s | `d2aa6b90` | `d225ea67f96c9ef8ed33468131a2690d469e8cc54ae5708d2d6c70f33f6ab124` |
| `p1-set1-aug-0-4s.wav` | `P1_chords.zip`: `P1_chords/audio/directinput/directinput_Set1_aug.wav` | 0–4 s | `b441e01e` | `5f1143b437d64fb3f8f94acd37e999185e369d75cc5d805d5deb38e2e6d7bd58` |

The original ZIP entries were CRC-checked after extraction. The WAV files were
trimmed to the listed intervals with FFmpeg, then rewritten as plain PCM WAVs
to remove ancillary metadata; sample rate, bit depth, channel count, and sample
gain were preserved. No additional
normalization or resampling was applied. These excerpts broaden technique
coverage but cannot establish pickup-to-ADC gain or pedal/amp breakup accuracy.
