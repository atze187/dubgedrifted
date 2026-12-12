# Host test checklist (Task 24)

For a human in a real host. The automated build, tests, Steinberg validator and pluginval (level 5) do not replace
any of this. Items marked **[human]** cannot be done or judged by a script. Host: Ableton Live on Windows first;
macOS and Linux only when a host test there exists (until then they are CI-only, as the README says).

Prepare: a build from the commit to be released, the bundle copied to `C:\Program Files\Common Files\VST3`, plugins
rescanned, an empty Live set at 48 kHz with a buffer of 256 samples. Add Dubgedrifted on a MIDI track.

## 1. Basic function in Live

- [ ] **[human]** The plugin loads without an error dialog and shows the editor at its start size (1200 x 760).
- [ ] **[human]** An AUTO preset (for example *Frozen Horizon*) makes sound by itself as soon as the transport runs,
      without MIDI.
- [ ] **[human]** Change the preset several times while playing: it fades out (about 50 ms), then the new sound fades
      in, with no click and no stuck sound. Also change the preset quickly several times in a row.
- [ ] **[human]** Drag the effect blocks into another order (Edit view). The sound changes at the moment of dropping,
      the reverb and delay tails continue, no loud click.
- [ ] **[human]** Create a matrix slot (group A, slot 1: for example LFO 1 to Filter Cutoff, amount 50 %). The cutoff
      stripe on the slider moves.
- [ ] **[human]** Record automation of the amount of slot 1 (arm automation, move the amount while playing), play it
      back. The amount of slot 1 follows the automation lane. (Only the amounts of slots 1 to 8 are host parameters.)
- [ ] **[human]** Save the Live set, close Live, reopen: the preset, the effect order, the matrix slots of all four
      groups, group names (rename tab B by double-click first), the bypass states and the seed are restored.
- [ ] **[human]** Switch between the Edit and the Performance view. The Performance view shows spectrum, spectrogram,
      vector scope and the modulation strip; closing the editor stops the display work.

## 2. Bounce reproducibility (seed)

The engine runs freely from the load or the host's prepare and is not restarted at the transport start (ledger R20),
and the random seed is drawn when a preset is loaded, not when the host restores a project. Two renders of the same
region are therefore bit-identical only if both start from a freshly loaded or freshly prepared plugin. Whether Live
prepares the plugin again before an export is exactly what this section finds out. A mismatch between a bounce and
a realtime pass that did not start from a fresh load or prepare is **expected behaviour, not a failure of the seed**.

- [ ] **[human]** Load a preset with *Random seed on load* off (the factory presets). Right after loading, with the
      transport at the start of the region, export the audio of a 20 s region (Live: Export Audio/Video, 48 kHz, 24 bit
      WAV, no dither, normalize off) to `a.wav`.
- [ ] **[human]** Reload the project (so that the plugin is created anew), do not play anything, and export the same
      region to `b.wav` with the same settings. Both bounces start from a freshly loaded plugin.
- [ ] Compare in a shell: `fc /b a.wav b.wav`. Expected: `FC: no differences encountered`. (The comparison itself can
      be scripted, the export cannot.)
- [ ] **[human]** Note whether a second export in the same session (without reloading) matches `a.wav`. If it does not,
      Live does not re-prepare the plugin before an export; that is the free-running engine, not a bug. Write the
      result in the report (it decides whether a restart at the transport start is wanted later).
- [ ] **[human]** Random seed on load: with the switch on, reopen the project twice: the seed (and the sound) stays the
      same; load the preset again from the preset bar: a new seed.
- [ ] If the files of the two fresh exports differ: note the preset, the first differing byte offset and whether
      tempo-synced LFOs or host lock were in use (host lock follows the transport position).

## 3. CPU

- [ ] **[human]** Find the most expensive factory preset: the cost is not listed anywhere, so try the presets with
      Shimmer, long reverb decay and many active slots (Shimmer Spaces, Dub Atmospheres) and keep the one with the
      highest meter value. Load it at 48 kHz and a buffer of 256 samples.
- [ ] **[human]** Read the load from Live's CPU meter (and the plugin's own CPU meter in the header) with all four
      oscillators sounding. Budget: below 10 % of one core. Write down the preset name and the value.
- [ ] If the budget is exceeded: create a profile and open a task before the release (spec 7.3).
- [ ] The CI step "CPU budget" (engine only, 1 s for 10 s of audio) is informational. Its measurement on the last run
      can be read in the CI log.

## 4. Things the automatic snapshots could not show

- [ ] **[human]** Dialogs: open SAVE AS and New bank (and the name dialog for renaming, import and export of a bank
      ZIP). They render completely (nothing cut off, tab order sensible), accept input, and cancel properly. Saving
      under the name "Factory" is refused; saving to the factory bank is not possible.
- [ ] **[human]** Unsaved-change guard: change a slider on a loaded preset, then switch preset: the question appears;
      answering Save on a factory preset opens SAVE AS and the pending load follows.
- [ ] **[human]** Resize the window to the minimum, 900 x 560: nothing overlaps (oscillator strips, slider captions,
      matrix rows, preset bar) and nothing is unreachable. Check both views.
- [ ] **[human]** Resize to the maximum, 1800 x 1400: the layout stays tidy. In the Performance view check the empty
      space (known polish debt: about 150 px of air between the modulation strip and the controls at 1200 x 760).
- [ ] **[human]** Hosts that scale the window by DPI (Live on a 4K screen at 150 %): text and cells stay sharp.

## 5. Behaviour to confirm or accept

- [ ] **[human]** Held notes at a preset switch: hold a MIDI note on an MIDI or BOTH oscillator, change the preset.
      The note is dropped (this is documented); releasing and pressing the key plays the new preset normally.
- [ ] **[human]** Freeze: in *Frozen Horizon* press Freeze with the Performance-view switch and hold the tail for a
      minute. The tail holds (the damping colour is flattened by design), no growth, no hum. Switching Freeze off lets
      the reverb decay normally. Check that switching a preset while frozen does not leave a frozen tail behind.
- [ ] **[human]** Saturator at heavy drive (Texture block, Saturation amount high, drive up, high notes): listen for
      aliasing (inharmonic metallic partials). The first-order ADAA is not guaranteed alias-free at heavy drive. If it
      is too aliased, 2x oversampling around the saturator only is the prepared option (ledger R14).
- [ ] **[human]** Bitcrush rate modulation sounds smooth; the aliasing of the bitcrusher is intended.
- [ ] **[human]** Tempo-synced LFO: with Sync on, a matrix slot targeting that LFO's Rate has no effect (documented).
      Change the Live tempo while playing: the LFO follows.
- [ ] **[human]** Tail behaviour (`getTailLengthSeconds` is 0, spec 7): play a note on a preset with a long reverb
      (Frozen Horizon, Shimmer Spaces), stop the transport and see whether the tail rings out or is cut off. Also:
      does Live suspend the track when no notes come in? If the tail is cut, note it; the fix (reporting an infinite
      tail) is prepared.
- [ ] **[human]** Pitch wheel feel: with a MIDI or BOTH oscillator sounding, move the pitch wheel fully up and down:
      +-2 semitones, smooth, no zipper noise, no click when the wheel snaps back to centre. An AUTO oscillator does not
      move. The one factory preset that routes the wheel through the matrix sends it to the filter cutoff, so it does not bend twice.
- [ ] **[human]** Tooltips: rest the mouse on a slider for about 0.7 s: the tooltip shows the parameter name and the
      value, and follows the value while the slider moves. Also check one in the preset bar and one on a matrix slot.
- [ ] **[human]** Slider handling: double-click resets to the default, the mouse wheel changes the value. Shift fine-drag
      is **not implemented** (backlog): note whether its absence bothers.

## 6. Listening pass of the 24 factory presets

- [ ] **[human]** Go through all 24 presets (next/previous buttons) at a normal listening level, each for at least a
      minute, at least once from a cold start and once after a long play. For each: level comparable to the others, no
      clipping or limiter pumping, no click at the start, evolves audibly, name and category fit.
- [ ] **[human]** Note presets that are too loud, too quiet, static, harsh, or that start with a pop. File them for
      the factory bank tool (`tools/make_factory_bank/FactoryPresets.cpp`).
- [ ] **[human]** Rhythmic Motion presets: check the tempo sync at 70, 120 and 160 BPM.

## 7. Release

- [ ] The GitHub remote exists, the CI run of the release commit is green on all three platforms.
- [ ] **[human]** Tag `v0.1.0` and watch the release workflow (the tag is not created by the agent).
- [ ] **[human]** Download each archive from the release: it contains the bundle, `LICENSE` and `README.md`. The macOS
      bundle starts after removing the quarantine flag, if a Mac is at hand; otherwise the release notes keep
      "untested" for macOS and Linux.

## Diagnose: DD_TRACE_UI=1

Opt-in trace for host problems that do not reproduce here (for example "a slider takes only one change"). Off by
default: without the variable the plugin writes nothing and behaves exactly as before.

1. Close the host. Set the variable for the host process, then start the host from that same place:
   - PowerShell: `$env:DD_TRACE_UI = "1"; & "C:\Path\To\VSTHost.exe"`
   - cmd: `set DD_TRACE_UI=1` and then start the host from that window,
   - or permanently: Settings > System > About > Advanced system settings > Environment Variables > New (user
     variable `DD_TRACE_UI` = `1`), then restart the host. Remove it again afterwards.
2. Load Dubgedrifted, open the editor, reproduce the problem (for example move each Performance slider twice).
3. The log is appended to `%TEMP%\dubgedrifted-ui-trace.log` (open it with `explorer %TEMP%`). Delete the file before
   the run for a clean trace.
4. Send back that file and the host's name and version. Each line is `<ms timestamp> [<thread>] <event>`: a header with
   plugin version, host and process id, then parameter gestures (begin/end) and value changes, slider drag start/end
   and mouse down/up (with the component that received them), `setStateInformation`, `loadPreset`, `prepareToPlay`,
   and editor created/destroyed. Parameter changes the host delivers on its audio thread are not logged.
