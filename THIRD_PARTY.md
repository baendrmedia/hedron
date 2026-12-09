# Third-party code and data in Hedron

Hedron itself is licensed under the GNU Affero General Public License, version 3 (`LICENSE`).
Built into it, or used to build it:

| What | Licence | Where its licence text is |
|---|---|---|
| JUCE 9 (the framework) | AGPL-3.0-only (JUCE's open source option) | JUCE's `LICENSE.md` |
| Libraries JUCE bundles: zlib, HarfBuzz, SheenBidi, LunaSVG, PlutoVG, libpng, jpeglib, libwebp, FLAC, libogg, libvorbis, Opus, VST3 SDK, LV2, AudioUnitSDK, CHOC, QuickJS, reaper-sdk and others | Zlib, MIT, Apache-2.0, libpng-2.0, IJG, BSD-3-Clause, ISC | JUCE's `JUCE.spdx.json` and each library's folder in JUCE's `modules` |
| Steinberg ASIO SDK 2.3.4 (Windows only) | GPL-3.0-only (Steinberg's GPL option) | `third_party/ASIOSDK/LICENSE.txt` |
| VT323 and Share Tech Mono (fonts) | SIL Open Font License 1.1 | `Resources/fonts/*-OFL.txt` |
| Open Fixture Library (the built-in fixture list) | MIT | `LICENSE.txt` inside `Resources/fixture-library.zip` |

GPLv3 code may be combined with AGPLv3 code (section 13 of both licences); the combined app is distributed under the
AGPLv3.

ASIO is a registered trademark of Steinberg Media Technologies GmbH.
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
VST is a registered trademark of Steinberg Media Technologies GmbH.
