# Building Hedron

Hedron is JUCE 9 C++ built with CMake (JUCE is fetched automatically, needs internet on the first configure).
It produces a VST3 plugin and a standalone app. Needs CMake 3.22+ and a C++20 compiler.

## macOS

```sh
cmake -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --parallel 4
./build/HedronTests_artefacts/Release/HedronTests
```

Outputs are in `build/Hedron_artefacts/Release/` (`VST3`, `AU`, `Standalone`). Add `-DSL_COPY_AFTER_BUILD=ON` to copy
the plugins into your user plugin folders and the app to `~/Applications`.

## Windows (Visual Studio 2022)

```bat
cmake -B build -A x64
cmake --build build --config Release --parallel 4
build\HedronTests_artefacts\Release\HedronTests.exe
```

Outputs: `build\Hedron_artefacts\Release\VST3\Hedron.vst3` and `...\Standalone\Hedron.exe`.

### ASIO

ASIO is needed for audio interfaces and digital mixers. Steinberg's ASIO SDK 2.3.4 is in `third_party/ASIOSDK`
(its `common` and `host` folders, `LICENSE.txt`, `README.md`), used under its GPLv3 option, which fits Hedron's
AGPLv3. CMake finds it there by itself, adds `common` to the include path and defines `JUCE_ASIO=1`; the configure
step prints `Hedron: ASIO enabled`. `-DHEDRON_ASIO_SDK_DIR=<folder>` points it at another copy.

## Linux (Ubuntu 22.04 / Debian)

```sh
sudo apt-get install -y ninja-build libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libxi-dev \
  libgl1-mesa-dev libcurl4-openssl-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
./build/HedronTests_artefacts/Release/HedronTests
```

Outputs: `build/Hedron_artefacts/Release/VST3/Hedron.vst3` and `build/Hedron_artefacts/Release/Standalone/Hedron`. The standalone
uses ALSA and JACK (`JUCE_JACK=1`). No WebKit is needed (`JUCE_WEB_BROWSER=0`). CI builds on 22.04 so the binary
runs on distributions with glibc 2.35 or newer.

## What CI produces

`.github/workflows/build.yml` (`gh workflow run Build --ref <branch>`, or push a `v*` tag) builds three jobs, runs
`HedronTests` in each, and uploads one artifact per OS:

| Artifact | Contents |
|---|---|
| `Hedron-Windows` | `Hedron.vst3`, `Hedron.exe` (ASIO enabled) + extras |
| `Hedron-macOS` | `Hedron.vst3`, `Hedron.component`, `Hedron.app` + extras |
| `Hedron-Linux` | `Hedron.vst3`, `Hedron` (standalone) + extras |

Extras (all three): show example, box setup, songs, README, manual (html and md), note names, REAPER Lua script,
starter project. `tools/release/publish.sh` makes a build: the source snapshot in the public repository (tag `build-<n>`), CI there
(free for public repositories; artifacts kept one day), and the Windows and macOS zips in `~/Desktop/Hedron/Builds/Build <n>`
for the shop (`tools/release/shop-url.txt`). After the zips are on the shop and the product is published,
`tools/release/announce.sh <n>` makes the release on `baendrmedia/hedron-releases`: what's new (from the commits, or
`tools/release/notes-<n>.md` if there is one), `Get it: <shop>`, the source link and the ASIO notices, no zips. Every
installed Hedron's update check then offers the build and opens the shop page. Linux is not published yet.
The Windows job builds with the ASIO SDK in `third_party/ASIOSDK`.

## Licences

Hedron is AGPLv3 (`LICENSE`); what's built in and under which licence is in `THIRD_PARTY.md`.

**ASIO:** the SDK is dual licensed, Steinberg's proprietary licence or GPLv3 (`third_party/ASIOSDK/LICENSE.txt`).
Hedron uses the GPLv3 option, so the SDK files Hedron compiles in are part of its source and nothing has to be signed.
The trademark rules apply either way (the SDK's *Usage Guidelines*): the ASIO Compatible logo (official, unaltered)
with "ASIO is a registered trademark of Steinberg Media Technologies GmbH." and "ASIO is a trademark of Steinberg
Media Technologies GmbH, registered in Europe and other countries" in the About box, the manual and every web page
offering the build, and the ® on the first "ASIO" in the manual. Hedron does this in About Hedron (`AboutBox` in
Source/AppMain.cpp, `kAsioNotice` in Source/AppLogic.h, logo `Resources/asio-compatible.png`), the end of the manual,
the release notes (`tools/release/publish.sh`) and the releases repository's README
(`tools/release/releases-readme.md`). "ASIO" must not be part of the product or company name.

**JUCE:** JUCE 9 under its AGPLv3 option: no fee, no splash screen; the app must stay AGPLv3. The About box says
so, with the copyright, no warranty and where the source is (AGPLv3 section 5 d).

**Public source:** development happens in the private repository; `tools/release/export-public.sh` copies the
source without the band's own material (plans, rehearsal notes, the band's songs) into the public repository as one
snapshot per published build.
