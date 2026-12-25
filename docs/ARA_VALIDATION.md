# Experimental ARA integration

ARA is **disabled by default**. The optional build connects JUCE's ARA factory,
scans accessible mono or stereo sources, archives analysis per audio
modification, and reads source audio for playback. The editor's **ARA selection**
button imports the first selected region into the existing timeline editor.

## Build

Use the tagged ARA SDK 2.2.0 and its API and library submodules.

```sh
git clone --branch releases/2.2.0 --depth 1 https://github.com/Celemony/ARA_SDK.git third_party/ARA_SDK
git -C third_party/ARA_SDK submodule update --init --depth 1 ARA_API ARA_Library
cmake -S . -B build-ara -DMXTUNE_ENABLE_ARA=ON -DMXTUNE_ARA_SDK_DIR=/absolute/path/to/third_party/ARA_SDK -DMXTUNE_BUILD_TESTS=ON -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build-ara --config Release --parallel
ctest --test-dir build-ara -C Release --output-on-failure --no-tests=error
```

Add the platform dependency options from [Building](BUILDING.md). JUCE 8 currently documents SDK 2.2.0 for compatibility. The SDK is
Apache-2.0 licensed. Check the companion plugin format's licensing terms before
redistribution.

## Current limitations

- ARA is experimental and has not been validated in a DAW.
- The source scan runs synchronously on the model thread when the host enables
  sample access. Long sources can delay the host.
- The analysis limit is ten minutes, with mono or stereo input at 8–192 kHz.
- Playback supports un-stretched regions. Source-rate conversion uses linear
  interpolation. Reader underruns or unavailable sources can produce silence.
- Pitch edits currently live on the plugin's timeline. Moving or duplicating a
  host region does not move its edits with it. Per-modification edit storage and
  rendering remain unfinished.
- The host and plugin state must both be restored for a session. Analysis is
  archived per modification; note edits remain in the plugin state.

Keep ARA disabled in release builds until the remaining edit mapping and host
validation work is complete.

## Host validation

Test with a supported ARA host and record the host version, OS, sample rate,
buffer size, plugin format, and results.

| Scenario | Expected check |
|---|---|
| Load and unload | Factory loads, editor opens, and removing the instance is safe. |
| Source scan | Selecting a region imports a complete contour without playing it. |
| Playback | Original audio and corrections play at the correct timeline position. |
| Rate and channels | Check mono, stereo, 44.1/48/96 kHz and mismatched source rates. |
| Seeks and loops | Playback resumes at the requested position without persistent artifacts. |
| Region changes | Trim, move, duplicate, and remove regions; record edit mapping limitations. |
| Session restore | Reopen a saved session and verify contour and note state. |
| Non-ARA fallback | Ordinary VST3/AU insertion retains real-time correction and tracking. |

Logic Pro and Studio One are primary targets. Test Reaper where ARA support is
available. Host testing is pending.
