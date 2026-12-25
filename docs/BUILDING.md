# Building MXTune from Source

Install CMake 4.0 or newer, Git, and a C++17 compiler. The plugin also requires JUCE 8 and the audio libraries listed below. CI uses JUCE 8.0.12.

## JUCE

From the repository root, place JUCE in the directory expected by CMake.

```sh
git clone --branch 8.0.12 --depth 1 https://github.com/juce-framework/JUCE.git third_party/JUCE
```

To reuse an existing JUCE checkout, pass the following option to the configure command, replacing the path with your checkout location.

```sh
-DMXTUNE_JUCE_SOURCE_DIR=/path/to/JUCE
```

## Windows

Install Visual Studio Build Tools with the C++ desktop workload and use vcpkg with the x64-windows triplet. Set VCPKG_ROOT to your vcpkg directory, then run in a Visual Studio developer PowerShell.

```powershell
vcpkg install fftw3 'aubio[core]' soundtouch rubberband libsamplerate --triplet x64-windows
cmake -S . -B build -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

## macOS

Install Xcode command line tools, Ninja, and the Homebrew dependencies.

```sh
brew install cmake ninja pkg-config fftw aubio sound-touch rubberband
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)" -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

## Linux

Install the C++ toolchain, Ninja, pkg-config, FFTW3, Aubio, SoundTouch, Rubber Band, libsamplerate and the JUCE Linux GUI/audio development dependencies. The PR build workflow lists the Ubuntu package names.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --parallel
```

Built bundles are under `build/MXTune_artefacts`. The copy option defaults to ON and may require permission to write to the system plugin directory. Runtime audio libraries must be available to the host when dynamically linked.

## Tests

Run the standalone DSP tests without building the plugin. The test configuration downloads Catch2 3.7.1 on first configure.

```sh
cmake -S tests -B build-tests
cmake --build build-tests --parallel
ctest --test-dir build-tests --output-on-failure
```

Alternatively, configure the plugin with `-DMXTUNE_BUILD_TESTS=ON` to include the tests in the same build.

The plugin build also runs the processor integration tests, including host parameter
ordering, saved-state restoration, legacy JSON, stereo and bypass behavior, detector
sample rates, MIDI timing, and all four shifters. Signal tests check pitch movement
and automatic correction. The checked-in `tests/fixtures/state-v2.0.1.b64` was
captured from the 2.0.1 processor and should remain unchanged when updating the
serializer.

```sh
cmake -S . -B build -DMXTUNE_BUILD_TESTS=ON -DMXTUNE_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

The PR and release workflows run these tests on Linux, macOS, and Windows before
packaging. The standalone command above remains available for quick DSP-only checks.

## GitHub Actions caching

The workflows cache JUCE and Catch2 sources, Homebrew downloads, Windows vcpkg
packages and archives, and compiler outputs. Windows package caches are keyed by
the vcpkg revision and MSVC toolset. The PR workflow also runs on pushes to
`master` to populate caches that future pull requests can reuse. GitHub restricts
cache visibility by branch, so the first run after a cache change or eviction
can still take longer.
