# Troubleshooting

## Plugin fails to load

Rescan the plugin in your DAW and clear its failed-scan cache if the host offers
that option. Check that the plugin format matches the host and that the entire
bundle was installed.

On macOS, inspect the Audio Unit with

```sh
auval -v aufx MxTu MxTn
codesign --verify --deep --strict "/Library/Audio/Plug-Ins/Components/MXTune.component"
```

If Gatekeeper blocks a trusted installation, review the entry in System
Settings > Privacy & Security. Release bundles use ad-hoc signing.

On Linux, inspect missing libraries with `ldd` on the binary inside the
`.vst3/Contents/x86_64-linux/` directory. Install the matching runtime
packages for FFTW, Aubio, SoundTouch, Rubber Band, and libsamplerate using
your distribution's package manager.

On Windows, verify the host and plugin are both 64-bit. Local builds linked
against dynamic vcpkg libraries should contain the matching runtime DLLs in
`MXTune.vst3/Contents/x86_64-win/` beside `MXTune.vst3`. Install the entire
bundle. If the DLLs are missing, rebuild with the vcpkg toolchain and check
the build output. See [Building](BUILDING.md).

## No pitch contour

Enable Track and play the audio, or use Import audio. Check detector frequency
range, gate, and confidence threshold in Settings. Breathy, noisy, or polyphonic
signals may not produce a reliable fundamental.

## Imported clip is misaligned

Import audio uses the playhead position at file selection. Align the DAW audio
with that position before editing. Import replaces pitch data in the selected
range and disables Track so live detection does not overwrite the imported data.
The current editor accepts mono or stereo files at 8–192 kHz within the
10-minute timeline.

## ARA selection is unavailable

Standard release builds have ARA disabled. Experimental builds require an ARA
capable host and a supported selected region. See
[ARA validation](ARA_VALIDATION.md) for known limitations.
