# Developer notes

## Architecture

- `src/mx_tune.cpp` coordinates pitch detection, correction, stereo shifting,
  and detection-only scans. Separate engine instances are required for
  background scans.
- `src/manual_tune.cpp` stores the pitch contour and editable correction
  regions, handles snapping, and maintains note undo and redo history.
- `src/pitch_motion.h` separates slow movement and vibrato for the optional
  pitch-motion controls. Zero settings preserve instantaneous correction.
- `src/voiced_correction.h` fades correction on unvoiced detector frames.
- `src/vocal_analysis.h` contains offline transient and vibrato analysis.
- `src/plugin/OfflineAnalysis.cpp` reads audio files for the background import
  workflow. The editor applies validated results at the captured playhead.
- `src/plugin/PluginProcessor.cpp` implements host parameters, audio processing,
  MIDI handling, and session serialization.
- `src/plugin/PluginGui.cpp`, `SettingGui.cpp`, and `MXTuneTheme.h` implement
  the editor and shared appearance.
- `src/plugin/ARAIntegration.cpp` is compiled only for the experimental ARA
  option. See [ARA validation](ARA_VALIDATION.md).

The detector and shifter implementations are selected through the processor's
settings. Aubio supplies YIN detection, and the project also includes a legacy
detector. Shifters include the legacy engine, SoundTouch, Rubber Band, and SMB.
FFTW and platform resampling libraries support the DSP dependencies.

## State compatibility

Keep existing host parameter indices and normalized ranges stable. Append new
parameters, supply defaults when reading older state, and test against
`tests/fixtures/state-v2.0.1.b64`. The current state uses a JUCE ValueTree
stream and still accepts the older JSON format. Transient markers are optional
in the state and absent from older sessions.

The current manual tune storage uses a millisecond timeline with a ten-minute
limit. Do not share a scan engine with the live audio thread. File analysis
runs in a worker and applies results with processing suspended.

## Threading limitations

The host may call `parameterValueChanged()` on the audio thread. It currently
takes `_mtx` and updates the DSP engine directly, while `processBlock()` reads
the engine without that mutex. Concurrent automation can therefore race with
processing, and the callback can block. Algorithm changes can also allocate
or destroy DSP objects. This remains open in [issue #5](https://github.com/alexander-shch/MXTune-reborn/issues/5).

When changing this code, keep parameter publication nonblocking and apply DSP
changes under a consistent ownership scheme. Prepare expensive algorithm changes
off the audio thread and test concurrent automation and processing. The editor,
manual timeline, state restoration, and ARA paths also need a separate audit
before claiming the entire plugin is thread-safe. Suspending processing alone
does not establish that an already running callback has completed.

## Continuous integration

The PR workflow builds and tests Linux, macOS, and Windows. The release workflow
builds platform bundles from the selected tag or commit. Both cache JUCE,
Catch2, and compiler outputs. macOS caches Homebrew downloads, while Windows
caches vcpkg packages, binaries, and downloads. Windows PR builds also cache
the optional ARA SDK and verify the VST3 runtime DLLs. Release packaging verifies
the Windows bundle before creating the archive. Cache visibility depends on the
GitHub branch and cache eviction can require a cold build.

## Release procedure

1. Update `VERSION` and the changelog, then run the test suite.
2. Commit the release changes and create the matching `v<version>` tag.
3. Push the commit and tag after the branch checks pass.
4. Monitor the release workflow and inspect the generated archives on each
   platform. Test installation in a DAW before announcing the release.

ARA is disabled by default and requires separate host validation before a
release can enable it.
