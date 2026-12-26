# Audio quality roadmap

The goal is reliable, natural vocal correction and precise editing. Comparisons
with other editors require level-matched listening on specific recordings.
The project board is linked from the [README](../README.md).

## Real-time correction

Implemented

- Confidence-aware correction fades toward neutral over 20 ms of detector time.
- Stereo channels use a shared pitch reference with independent shifter state.
- Regression tests cover detector rates, shifters, bypass, state, and correction.
- Drift Correction and Vibrato Preservation are independent, opt-in controls.
  Both default to zero and are appended to the host parameter list.
- Parameter changes are handed to the audio thread at block boundaries.
  Detector and shifter instances are prepared outside processing.

Still needed

- Continue the concurrency audit beyond the parameter handoff, including editor
  timeline mutations, state restoration, and ARA. See
  [developer notes](DEVELOPER_NOTES.md#threading-limitations).
- Measure latency, CPU use, artifacts, and pitch error on licensed vocal material.
- Compare sustained vowels, consonants, breath sounds, and large shifts through
  level-matched, randomized listening tests.

## Editing and analysis

Implemented

- Background file analysis imports a whole mono or stereo clip into the editor
  at the playhead. The timeline limit is ten minutes.
- Offline scans share the live detector and collect transient markers.
  Snap Key uses those markers to split repeated notes.
- Selected notes show an estimated vibrato rate and depth when the contour
  contains enough confident voiced frames.
- The editor uses a shared theme, alternating pitch rows, and a status display.
- An optional experimental ARA build provides source scanning, analysis
  archives, region selection import, and source playback. See
  [ARA validation](ARA_VALIDATION.md) for limitations.

Still needed

- Validate ARA loading, playback, selection, restoration, and host behavior in
  supported DAWs. Complete per-modification edit persistence and playback
  mapping before enabling ARA in release builds.
- Add independent audio timing, duration, and formant editing with undo and
  session persistence. Moving a pitch-note boundary currently edits the
  correction region and does not stretch the underlying audio.
- Evaluate formant preservation and sibilant handling on recordings.

## Polyphonic research

Evaluate multi-pitch separation on licensed material before committing to
polyphonic note editing. Report separation errors and artifacts alongside pitch
accuracy.

## Acceptance

Use synthetic signals for repeatable numerical tests and recordings with
permission for listening tests. Document the host, sample rate, latency,
material, and baseline settings. Keep regression tests and released-state
fixtures passing on every platform.
