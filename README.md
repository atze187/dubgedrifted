# Dubgedrifted

*Infinite evolving atmospheres.* A paraphonic VST3 instrument for generative drones, soundscapes and slowly changing
textures. It runs on its own, can be played purely by MIDI, or both at once.

- **Four oscillators** (sine, triangle, saw, square, noise), each set to **AUTO** (always runs, ignores MIDI),
  **MIDI** (played by notes, shaped by the global envelope) or **BOTH** (always runs, a held note replaces the fixed
  pitch). Paraphonic: one shared signal chain behind the four oscillators.
- **Modulation:** four LFOs with *relative randomness* (rate, depth and shape drift as slow random walks around the set
  values), four drift sources, two random sources (sample and hold or smoothed), one AHDSR envelope and MIDI sources
  (note, velocity, release velocity, aftertouch, mod wheel, pitch bend, eight MIDI-learn CC slots).
- **Mod matrix** with 32 slots in four named groups (tabs A to D plus an overview tab). Each slot has a source, a
  target, a bipolar amount, an optional amount modulator and a source polarity. The amounts of the eight slots of
  group A are host-automatable.
- **Effect chain** with four blocks in a freely orderable sequence (drag and drop, 24 orders), each with a bypass:
  Filter (state-variable, lowpass to notch), Texture (saturation, resonator and bitcrusher), Dub Delay (tape delay with
  host sync) and Reverb + Shimmer (parallel, with a **Freeze** switch for the reverb). A limiter always sits at the end.
- **Two views:** the Edit view (oscillators, effects, modulation, matrix) and the Performance view (spectrum,
  spectrogram, vector scope, the active modulation sources and a few live controls).
- **Presets and banks:** 24 factory presets in a read-only bank in six categories (Atmospheres, Drones, Dub
  Atmospheres, Shimmer Spaces, Rhythmic Motion, Experimental), user banks with save, save as, category and tag filters,
  search, next/previous, a warning for unsaved changes and ZIP import and export. Every preset stores a fixed seed, so
  the same preset sounds the same each time it is loaded and prepared (or it can draw a new seed each time a preset is
  loaded). The engine runs freely and is not restarted at the transport start, so two renders match only when both
  start right after loading or preparing the plugin (see Known behaviour).

The plugin has a stereo output and no audio input, so hosts list it as an instrument (put it on a MIDI track).

## Install

Download the archive for your platform from the releases page and copy `Dubgedrifted.vst3` to your VST3 folder:

| Platform | Folder |
|---|---|
| Windows | `C:\Program Files\Common Files\VST3` |
| macOS | `~/Library/Audio/Plug-Ins/VST3` |
| Linux | `~/.vst3` |

Then rescan plugins in your host. The macOS bundle is ad-hoc signed, not notarized: remove the quarantine flag with
`xattr -cr ~/Library/Audio/Plug-Ins/VST3/Dubgedrifted.vst3`. User banks are stored in
`Documents/Dubgedrifted/Presets`.

## Known behaviour

- A preset switch fades the output out over about 50 ms, restarts the engine at the silent point and fades the new
  sound in. The restart also ends held MIDI notes: they are dropped, not replayed.
- Factory presets load with **Freeze off**. To hold a reverb tail (for example in *Frozen Horizon* or *Frozen Choir*),
  switch Freeze on yourself.
- The seed is drawn when a **preset is loaded** ("random seed on load"), not when the host restores a session: a
  saved project keeps its seed. The engine runs freely from the load or the host's prepare, and does not restart at
  the transport start. A bounce therefore equals a realtime pass only if both start right after loading (or after
  the host re-prepared the plugin before the export, which depends on the host).
- To use a hardware controller as a modulation source, open the **CC** tab of the modulation panel, click **Learn** on
  one of the eight slots and move the control; then pick `CC 1` to `CC 8` (the slot, not the MIDI number) as the source
  of a matrix slot. **Cancel** stops a running learn, **Clear** frees the slot. CC 0, 1 (mod wheel), 120 and 123 cannot
  be learned. The assignments are saved with the project and with presets.
- The pitch wheel bends MIDI and BOTH oscillators by +-2 semitones (BOTH only while a note is held). AUTO oscillators
  ignore it. Pitch bend is also a matrix source.
- Hover a slider for its name and value (tooltip). Double-click resets a slider to its default and the mouse wheel
  works; there is no Shift fine-drag yet.
- The plugin reports an infinite tail, because Freeze holds the reverb indefinitely and the delay can self-oscillate.
  A host therefore should not cut the tail or suspend the plugin on silence; hosts that render "until the tail ends"
  need a fixed render length.
- A tempo-synced LFO ignores the matrix target "Rate" of that LFO: with Sync on, the rate comes from the note value
  and the host tempo.
- The oscillator readout of the played note does not show MIDI note 0.
- There is no undo, and the matrix is assigned through slots only (no dragging onto controls).

## Known limitations

- macOS and Linux builds are only built, unit-tested and validated in CI until a test in a real host on these
  platforms has happened. Windows is the only platform that has been run by hand.
- No NKS support. NKS is planned after version 1; the presets already carry a category, tags and a parameter-page
  field as preparation.
- Only VST3 (no AU, CLAP or AAX).

## Build

JUCE 8.0.15 and Catch2 are fetched by CMake on the first configure. CMake 3.25 or newer and Git are required. On
Windows:

    powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1 all

`build.ps1` also has `configure`, `build`, `test` and `validate` (Steinberg VST3 validator and pluginval at
strictness level 5; pluginval has to be placed in `tools/bin/pluginval.exe`). The plugin ends up in
`build\plugin\Dubgedrifted_artefacts\Release\VST3\Dubgedrifted.vst3`. Prerequisites for macOS and Linux, the CMake
presets, the CPU budget test and the factory bank generator are described in [docs/building.md](docs/building.md).

The design decisions are in [docs/spec.md](docs/spec.md) (German). A checklist for the test in a real host is in
[docs/host-test-checklist.md](docs/host-test-checklist.md).

## License

AGPL-3.0, see `LICENSE`.
