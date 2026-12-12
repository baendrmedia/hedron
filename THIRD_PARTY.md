# Third-party code and data in Hedron

Hedron itself is licensed under the GNU Affero General Public License, version 3 (`LICENSE`).
Built into it, or used to build it:

| What | Licence | Where its licence text is |
|---|---|---|
| JUCE 9 (the framework) | AGPL-3.0-only (JUCE's open source option) | JUCE's `LICENSE.md` |
| Libraries JUCE bundles: zlib, HarfBuzz, SheenBidi, LunaSVG, PlutoVG, libpng, jpeglib, libwebp, FLAC, libogg, libvorbis, Opus, VST3 SDK, LV2, AudioUnitSDK, CHOC, QuickJS, reaper-sdk and others | Zlib, MIT, Apache-2.0, libpng-2.0, IJG, BSD-3-Clause, ISC | JUCE's `JUCE.spdx.json` and each library's folder in JUCE's `modules` |
| Steinberg ASIO SDK 2.3.4 (Windows only) | GPL-3.0-only (Steinberg's GPL option) | `third_party/ASIOSDK/LICENSE.txt` |
| VT323, Share Tech Mono and Fira Sans (fonts) | SIL Open Font License 1.1 | `Resources/fonts/*-OFL.txt` |
| Spleen by Frederic Cambus (the CRT look's bitmap font, as bit rows in `Source/TubeFont.h`) | BSD-2-Clause | `Resources/fonts/Spleen-LICENSE.txt` |
| Open Fixture Library (the built-in fixture list) | MIT | `LICENSE.txt` inside `Resources/fixture-library.zip` |
| The demo's two songs: "Whispers in the Void" by Post Void, "MAGA Quark" by Banshee (`Resources/demo/*.mp3`) | All rights reserved by the bands | `Resources/demo/NOTICE.txt` |

The demo songs (`Resources/demo`: "Whispers in the Void" by Post Void, "MAGA Quark" by Banshee) are the bands' own,
all rights reserved, included only as Hedron's demo; they are not under the AGPLv3 (`Resources/demo/README.md`).

The demo's songs are not part of Hedron's code and not under the AGPLv3 or any open licence: the bands lend them to
Hedron's demo only. They may be played in Hedron's demo and passed on with Hedron unchanged, nothing else (no other use,
no copies or changes on their own).

GPLv3 code may be combined with AGPLv3 code (section 13 of both licences); the combined app is distributed under the
AGPLv3.

ASIO is a registered trademark of Steinberg Media Technologies GmbH.
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
VST is a registered trademark of Steinberg Media Technologies GmbH.

## The band on the 3D stage (Resources/band.bin)

The figures and how they move are made from Adobe Mixamo's *Y Bot* and its animations *Guitar Playing* (two), *Playing
Drums* and *Singing*, reduced and put in Hedron's own format by `tools/band/bake.py`. Adobe lets them be used royalty free
in personal and commercial projects (<https://helpx.adobe.com/creative-cloud/faq/mixamo-faq.html>); they are Adobe's, not
under Hedron's licence, and not to be passed on as figures or animations on their own. Hedron builds without this file
too, with plain figures.
