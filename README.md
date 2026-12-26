# Voice Changer

[![Buy Me a Coffee](https://img.shields.io/badge/Buy_Me_a_Coffee-support-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/mauriciosarr)

Changes your voice live, with 20 male and 20 female voices that sound like people, 80 monsters and robots, presets of your own, and recording of the raw sound to change again later. What it does and why is in [spec.md](spec.md).

![The panel](docs/panel.png)

## Start it with Guix

```
./start.scm
```

It pulls the newest version, builds into `./output` when something changed, and starts the app. `./start.scm --rebuild` builds from nothing; arguments after `--` go to the program. To install it instead: `guix package -f guix.scm`.

## Build it with CMake

Needs a C++20 compiler, CMake 3.16, SDL2 and OpenGL (Debian: `libsdl2-dev libgl-dev`).

```
cmake -S . -B build
cmake --build build -j
./build/voice-changer
```

Choose your microphone and headphones under *Sound devices*, then turn on *Listen*. If *Clip* lights up under *Microphone*, turn the microphone down in your system's sound settings. The *Guide* on the right explains the rest, and *Recordings* plays back what you recorded.

## Test

```
ctest --test-dir build --output-on-failure
```

Add `-DVC_SANITIZE=address,undefined` or `-DVC_SANITIZE=thread` to the first CMake command for a checked build, and `-DVC_WERROR=ON` to fail on warnings.

## Without a sound card

```
./build/voice-changer-render --in me.wav --out narrator.wav --preset Narrator
```

That is also the way to try the presets on a recording of your own voice: the raw file the app saves works as `--in`.

```
for p in "Big Guy" "Everyday Woman"; do ./build/voice-changer-render --in raw.wav --out "$p.wav" --preset "$p"; done
```

How different two recordings sound, 0 to 10 (more files give a table of every pair):

```
./build/voice-changer-compare raw.wav "Big Guy.wav"
```

## License

GPL-3.0-or-later. Vendored libraries and the Inter font keep their own licenses; see [third_party](third_party/README.md).
