# MXTune

MXTune is an open-source VST3 and Audio Unit pitch correction plugin. It supports
real-time scale correction, MIDI-driven notes, and a graphical pitch editor.

## Install

Download the platform archive from the [latest release](https://github.com/alexander-shch/MXTune-reborn/releases/latest).

| Platform | Install |
|---|---|
| Windows | Move `MXTune.vst3` to `C:\Program Files\Common Files\VST3\`. |
| macOS | Move `MXTune.vst3` to `/Library/Audio/Plug-Ins/VST3/` and `MXTune.component` to `/Library/Audio/Plug-Ins/Components/`. |
| Linux | Move `MXTune.vst3` to `~/.vst3/` or your host's VST3 directory. |

Rescan plugins in your DAW. See [Troubleshooting](docs/TROUBLESHOOTING.md) for
runtime dependencies and scan failures.

## Use

1. Insert MXTune on a vocal track and choose the key and scale.
2. Enable Auto Pitch for real-time correction. Adjust Amount and Smooth to taste.
3. Enable Track and play the audio to display its pitch contour.
4. Use Snap Key to create editable notes, or drag in the pitch grid to add them.

Settings includes detector and shifter selection, reference tuning, and the
**Drift Correction** and **Vibrato Preservation** controls. Both new controls
default to zero to preserve the previous correction behavior. Select a note
to see an estimated vibrato rate and depth when enough voiced data is available.

**Import audio** analyzes a mono or stereo file in the background and places its
contour at the playhead position captured when the file is selected. It replaces
pitch data in that range and turns Track off. The source audio on the DAW track
must be aligned with the imported file. Use Snap Key to create editable notes.
The current editor timeline supports up to ten minutes.

### Navigation

| Input | Action |
|---|---|
| Alt + mouse wheel | Zoom time |
| Ctrl + mouse wheel | Zoom pitch |
| Mouse wheel or W / S | Move vertically |
| Shift + mouse wheel or A / D | Move horizontally |
| Left drag | Add or edit a note |
| Right click | Delete a note |

## Development

- [Build and test](docs/BUILDING.md)
- [Architecture and release notes](docs/DEVELOPER_NOTES.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Quality roadmap](docs/QUALITY_ROADMAP.md)
- [Experimental ARA integration and validation](docs/ARA_VALIDATION.md)
- [Changelog](CHANGELOG.md)

The [project board](https://github.com/users/alexander-shch/projects/7) tracks
broader project work. The repository roadmap records implementation status and
remaining validation.

## Credits

The core algorithm derives from [Liu An Lin's MXTune](https://github.com/liuanlin-mx/MXTune),
[Autotalent](http://web.mit.edu/tbaran/www/autotalent.html), and TalentedHack.
The macOS build structure builds on work by [Hammond95](https://github.com/Hammond95).
JUCE is available under GPLv3 or a commercial license. See [JUCE](https://juce.com)
for its licensing terms.
