# Building MXTune

## Requirements

Use CMake 4.0 or newer, Git, a C++17 compiler, JUCE 8, and the audio libraries
below. CI uses JUCE 8.0.12. Clone it into the default location or set
`MXTUNE_JUCE_SOURCE_DIR` to an existing checkout.

```sh
git clone --branch 8.0.12 --depth 1 https://github.com/juce-framework/JUCE.git third_party/JUCE
```

## Windows

Install the Visual Studio C++ desktop workload and vcpkg. In a Visual Studio
developer PowerShell, set `VCPKG_ROOT` to the vcpkg directory.

```powershell
vcpkg install fftw3 'aubio[core]' soundtouch rubberband libsamplerate --triplet x64-windows
cmake -S . -B build -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

The x64-windows triplet links dynamically. CMake copies the matching vcpkg
runtime DLLs beside the VST3 binary. Debug and Release builds use their
respective vcpkg directories. CI checks the packaged Windows bundle for the
required audio libraries.

## macOS

Install Xcode command line tools and Homebrew dependencies.

```sh
brew install cmake ninja pkg-config fftw aubio sound-touch rubberband
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)" -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

The release workflow bundles and signs dependent libraries. Local builds can
still depend on your Homebrew installation.

## Linux

Install the C++ toolchain, Ninja, pkg-config, FFTW3, Aubio, SoundTouch, Rubber
Band, libsamplerate, and the JUCE GUI/audio development packages. The PR
workflow lists the Ubuntu package names.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

Bundles are in `build/MXTune_artefacts`. The copy option defaults to ON and may
write to system plugin directories. Disable it for reproducible local builds.

## Tests

Run standalone DSP tests without building the plugin.

```sh
cmake -S tests -B build-tests
cmake --build build-tests --parallel
ctest --test-dir build-tests --output-on-failure --no-tests=error
```

Or include the processor, state, file analysis, and signal regression tests.

```sh
cmake -S . -B build -DMXTUNE_BUILD_TESTS=ON -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

Windows plugin builds also need the vcpkg toolchain arguments above. Catch2
3.7.1 is fetched on first configuration. For an existing checkout, pass
`-DFETCHCONTENT_SOURCE_DIR_CATCH2=/path/to/Catch2`.

Tests include host parameter ordering, legacy JSON and binary state restoration,
stereo and bypass processing, detector sample rates, MIDI timing, shifters,
pitch motion, transient detection, and audio import. The
`tests/fixtures/state-v2.0.1.b64` fixture is a released state and should remain
unchanged.

## Experimental ARA

ARA is disabled by default. See [ARA validation](ARA_VALIDATION.md) for SDK setup,
known limitations, and the host test matrix.

## GitHub Actions caching

The workflows cache JUCE and Catch2 sources, the Windows ARA SDK, Homebrew
downloads, Windows vcpkg packages and archives, and compiler outputs. Windows
PR builds enable the experimental ARA target for compilation and regression tests.
Release builds keep ARA disabled by default. The PR workflow also runs on
pushes to `master` to populate caches available to subsequent PRs. Cache
visibility is branch-scoped, and eviction or a dependency change can require a
cold build.
