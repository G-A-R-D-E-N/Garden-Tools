# Third-party notices

FO4RecordEditor is distributed under the **GNU General Public License v3.0** (see [LICENSE](LICENSE)).

Radicle's NIF reader carries code copied from **G-A-R-D-E-N/commonlibf4** (GPL-3.0-or-later, see
below). GPL-3.0 is a copyleft license: a program that includes GPL-3.0 code and is then distributed
to anyone else must itself be distributed under GPL-3.0, with its source made available to the
people who receive it. That applies whether it is published publicly or handed to one person
privately.

So: when you send this package to someone, you also owe them the source. Publishing this repository
is how that obligation is satisfied; there is no separate location to also track.

Historical: builds published before the vendored library was removed linked a patched copy of **Mutagen**
(GPL-3.0). Its source, including the patches, is in this repository's history before the commit that
deleted `PluginEditTool/Mutagen`; the current tree no longer contains or links it.

## Components

| Component | License | Used for |
|---|---|---|
| [G-A-R-D-E-N/commonlibf4](https://github.com/G-A-R-D-E-N/commonlibf4) | GPL-3.0-or-later, with the Fallout 4 modding exceptions | Shader-property flags and material ids, `NiAlphaProperty` accessors, BSX flags and the BSGraphics vertex-descriptor bit helpers, copied into Radicle's NIF reader at commit `22b0dbd` and adapted to its namespaces and style. |
| Radicle (this repository, `Radicle/`) | GPL-3.0 | The editor's backend, built as `radicle.dll`. It carries nlohmann/json, zlib, hkxpack, bcdec, NifSkope WW, the FFmpeg WMA decoder port and xEdit data; see [Radicle/THIRD_PARTY_NOTICES.md](Radicle/THIRD_PARTY_NOTICES.md). |
| [bcdec.h](https://github.com/iOrange/bcdec) | MIT / Unlicense (dual) | BC1-BC7 block decoding. The managed C# copy was removed; the decoder now lives in Radicle (C++). |
| [spdlog](https://github.com/gabime/spdlog) v1.17.0 | MIT | Native logging. Fetched at configure time (`native/cmake/Dependencies.cmake`). Its LICENSE notes that it depends on fmt (MIT, https://github.com/fmtlib/fmt). |
| [reproc](https://github.com/DaanDeMeyer/reproc) v14.2.7 | MIT | Native process I/O (reproc++). Fetched at configure time (`native/cmake/Dependencies.cmake`). |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) v0.51.0 | MIT | Native HTTP transport (`FO4IDE_BUILD_HTTP`, on by default). Fetched at configure time (`native/cmake/Dependencies.cmake`). |
| [Lua](https://www.lua.org/) 5.4 | MIT | Script runtime, compiled into the Rust host by the `mlua` crate's vendored build. |
| [mlua](https://github.com/mlua-rs/mlua) 0.11 | MIT | Rust bindings for Lua. |
| [vst3](https://github.com/coupler-rs/vst3-rs) 0.3.0 (crates.io) | MIT OR Apache-2.0 | Rust bindings for the VST 3 API, used to run VST3 effects in the voice studio. Licence text below. |
| [com-scrape-types](https://github.com/coupler-rs/vst3-rs) 0.1.1 (crates.io) | MIT OR Apache-2.0 | COM pointer and class support for `vst3`. Licence text below. |
| [CMU Pronouncing Dictionary](https://github.com/cmusphinx/cmudict) at commit `74790861f652b15e4ac49015a90074ad62a27690` | BSD 2-Clause | Default word pronunciations for LIP generation, compiled into the Rust host unchanged. Licence text below and in `data/cmudict/LICENSE`. |
| [WebView2](https://developer.microsoft.com/microsoft-edge/webview2/) | Microsoft proprietary, redistributable | Hosts the editor's web UI. |
| [ffmpeg](https://ffmpeg.org/) ([BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds) win64-lgpl static build) | LGPL-3.0 | Decodes/transcodes audio (and video's audio track) for the `audio_*` tools. Run as a separate process, not linked -- see below. Shipped as `tools\audio\ffmpeg.exe` when the build fetches its pin. |
| Microsoft Visual C++ runtime DLLs (`vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140*.dll`, `concrt140.dll`) | Microsoft, unmodified redistributable | Shipped beside `FO4RecordEditor.exe` (app-local deployment) under the Visual Studio redistributable terms, so no separate Visual C++ Redistributable install is needed. The Universal CRT comes with Windows 10 and later. |
| xWMAEncode.exe (Microsoft, classic DirectX SDK, 2009) | Microsoft, unmodified redistributable | Encodes/decodes Fallout 4's xWMA (`.xwm`) format for the `audio_*` tools. |
| BmlFuzEncode.exe / BmlFuzDecode.exe (BowmoreLover) | Freely redistributed alongside Yakitori Audio Converter | Packs/splits the `.fuz` voice container (xwm + lip) for the `audio_*` tools. |

### usvfs (virtual file system)

`tools\usvfs\` holds `usvfs_x64.dll`, `usvfs_x86.dll` and the two proxy executables from the upstream
ModOrganizer2 release `v0.5.7.2`, unmodified, under **GPL-3.0-or-later**. Corresponding source:
<https://github.com/ModOrganizer2/usvfs/tree/a50d84c64c9244f80dc67e9fe7af209bfe514d5b>. The URL and SHA256 are
in `tools/bundled-tools.json`; the libraries linked into those binaries and their licence files are listed in
`licenses/usvfs-dependencies.md`, shipped beside them.

### ffmpeg source

The pinned ffmpeg is the BtbN `win64-lgpl` build `n9.0.2-39-g7adfbe40dc` from the autobuild tag
`autobuild-2026-10-31-12-59` (https://github.com/BtbN/FFmpeg-Builds/releases/tag/autobuild-2026-10-31-12-59),
recorded with its URL and SHA256 in `tools/bundled-tools.json`. It is built from FFmpeg commit
`7adfbe40dcde598f93a6963d2f7b22cd75202ccc`.

Source for this build: https://github.com/FFmpeg/FFmpeg/tree/7adfbe40dcde598f93a6963d2f7b22cd75202ccc.
On request we provide the corresponding source.

### bcdec is a port, not a copy

The removed managed `BcnDecoder` was a C# port of bcdec.h v0.97 by Sergii Kudlai. It is the same
decoder Godot ships as `modules/bcdec`. Two things are carried across verbatim because they are
fixed spec data and cannot be derived: the 64 two-subset and 64 three-subset BC7 partition tables,
and the per-mode endpoint bit widths. BC6H (HDR) was not ported.

The port was checked against DirectXTex's own conversion of the same files, pixel for pixel, over
484 real mod textures covering every format: BC2, BC3, BC5, BC7 and the uncompressed layouts match
exactly, and BC1 and BC4 differ by at most 1 in the rounding of a rare interpolated value.

## Native library licence texts

These three libraries are compiled into the native editor. Their licence texts are copied from the
`LICENSE` files of the pinned source archives.

### spdlog (MIT)

Copyright (c) 2016 - present, Gabi Melman and spdlog contributors.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

spdlog's LICENSE adds that it depends on the fmt library (MIT, https://github.com/fmtlib/fmt, licence at
https://raw.githubusercontent.com/fmtlib/fmt/master/LICENSE). The fetched spdlog tree has no fmt licence
file, so the fmt text is not reproduced here.

### reproc (MIT)

Copyright (c) Daan De Meyer

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

### cpp-httplib (MIT)

Copyright (c) 2017 yhirose

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Web UI libraries (`web\dist`)

The editor's web UI bundles the runtime dependencies listed in `web/package.json`. Each licence below
is the `license` field of that package's `package.json`.

| Library | License | URL |
|---|---|---|
| @types/three | MIT | https://github.com/DefinitelyTyped/DefinitelyTyped/tree/master/types/three |
| lucide-react | ISC | https://github.com/lucide-icons/lucide |
| react | MIT | https://github.com/facebook/react |
| react-dom | MIT | https://github.com/facebook/react |
| react-markdown | MIT | https://github.com/remarkjs/react-markdown |
| react-router-dom | MIT | https://github.com/remix-run/react-router |
| remark-gfm | MIT | https://github.com/remarkjs/remark-gfm |
| three | MIT | https://github.com/mrdoob/three.js |

Full licence texts for the web libraries are in `web\dist\THIRD_PARTY_LICENSES.txt`.

## Offline Creation Kit Wiki mirror

`tools\ckwiki\fallout4\` bundles a static HTML mirror of the community-run Creation Kit Wiki
(creationkit.com/fallout4), used by `papyrus_function_lookup`/`papyrus_script_info` so those tools
work without a network call. It is **not** Bethesda content -- it's wiki text written by the FO4
modding community, originally packaged for reuse as a Nexus "Modder's Resource":

- **Title:** Offline Fallout 4 Creation Kit Wiki
- **Content by:** FO4 CK Wiki Editors
- **Mirror packaged by:** tondabayashi (Nexus Mods)
- **Version bundled:** 21.05.20 (matches this package's `tools\ckwiki\fallout4\` exactly)
- **Tags on the source page:** Modder's Resource, Non-Playable Resource, Utilities for Modders

## Audio tools (`tools\audio\`)

Three third-party executables back the `audio_*` tools, all run as **separate processes** the editor
shells out to (like texconv) -- none of them are linked into the editor, so none of the
"combined work" complexity of linking GPL code applies here.

- **ffmpeg** -- `tools\audio\ffmpeg.exe` is a static Windows build from
  [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds) (the `win64-lgpl` variant, which
  excludes GPL-only components like x264/x265 -- everything in it is LGPL-3.0 or more permissive).
  LGPL-3.0's source-availability obligation is satisfied by ffmpeg's own upstream source
  (ffmpeg.org) and BtbN's public, reproducible build scripts; nothing about this project modifies
  ffmpeg itself. Replaced the workspace's previous bundled copy, a 2012 nightly (`N-36890`) with
  13 years of unpatched codec parsers -- see the Code Notes entry for that decision. When the build fetches
  its pin from `PluginEditTool/tools/bundled-tools.json`, the zip gets this exact build, checked by
  SHA256 before packaging. The source it was built from is FFmpeg commit
  `7adfbe40dcde598f93a6963d2f7b22cd75202ccc`, built with `--enable-version3`; the license text is
  `COPYING.LGPLv3` at that commit, shipped as `tools\audio\LICENSE-ffmpeg.txt`. An `ffmpeg.exe`
  supplied through `FO4IDE_AUDIO_TOOLS_DIR` is not this build and is not covered here. The library
  list compiled into this build is in BtbN's build scripts at the pinned tag (`variants/win64-lgpl.sh`,
  `variants/defaults-lgpl.sh`, `scripts.d/`).
- **xWMAEncode.exe** -- Microsoft's own tool from the classic DirectX SDK (June 2010 era; this build
  reports itself as "build 9.29.1962.0", copyright 2009). Not open-source, but it is the *only* tool
  that reads/writes Fallout 4's proprietary xWMA format, and it has been freely redistributed by
  essentially every FO4/Skyrim audio-conversion modding tool for over a decade (JohnB's Skyrim Audio
  Converter, BowmoreLover's Yakitori Audio Converter, Backporter's SSE/FO4 Sound-Music Converter,
  and the raw batch-file tools in this workspace's `Tools\Audio Converter\` all bundle the identical
  binary) -- there is no indication Microsoft has ever objected to this, and no alternative exists.
- **BmlFuzEncode.exe / BmlFuzDecode.exe** -- small command-line tools by BowmoreLover, distributed
  alongside Yakitori Audio Converter on Nexus Mods, that pack/split the `.fuz` voice container
  (an xwm audio stream + a `.lip` lip-sync file). Freely redistributed the same way as the tools
  above; no separate license file ships with them.

## Lua (`FO4RecordEditor.exe`)

The scripting engine embeds Lua 5.4 (https://www.lua.org/), fetched at build time and linked into the
executable.

    Copyright (C) 1994-2025 Lua.org, PUC-Rio.

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
    associated documentation files (the "Software"), to deal in the Software without restriction,
    including without limitation the rights to use, copy, modify, merge, publish, distribute,
    sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
    furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or
    substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
    NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
    NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
    DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

### Lua 5.4 (MIT)

Copyright (C) 1994-2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

### mlua (MIT)

From https://github.com/mlua-rs/mlua/blob/v0.11.6/LICENSE.

Copyright (c) 2019-2021 A. Orlenko
Copyright (c) 2017 rlua

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## CMU Pronouncing Dictionary (BSD 2-Clause)

    Copyright (C) 1993-2015 Carnegie Mellon University. All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions
    are met:

    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.
       The contents of this file are deemed to be source code.

    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in
       the documentation and/or other materials provided with the
       distribution.

    This work was supported in part by funding from the Defense Advanced
    Research Projects Agency, the Office of Naval Research and the National
    Science Foundation of the United States of America, and by member
    companies of the Carnegie Mellon Sphinx Speech Consortium. We acknowledge
    the contributions of many volunteers to the expansion and improvement of
    this dictionary.

    THIS SOFTWARE IS PROVIDED BY CARNEGIE MELLON UNIVERSITY ``AS IS'' AND
    ANY EXPRESSED OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
    THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
    PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL CARNEGIE MELLON UNIVERSITY
    NOR ITS EMPLOYEES BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## VST 3 bindings: vst3 0.3.0 and com-scrape-types 0.1.1 (MIT)

Taken under the MIT option of "MIT OR Apache-2.0". The upstream licence file carries no copyright line; the
crate's listed author and repository are at https://github.com/coupler-rs/vst3-rs. The bindings are generated
from Steinberg's VST 3 API headers, whose licence has not been reviewed here. VST is a trademark of Steinberg
Media Technologies GmbH. No third-party plugin is shipped; the editor only loads plugins already installed in
the computer's VST3 folders.

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
    associated documentation files (the "Software"), to deal in the Software without restriction,
    including without limitation the rights to use, copy, modify, merge, publish, distribute,
    sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
    furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or
    substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
    NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
    NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
    DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
    OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## What is not here

This package contains **no Bethesda assets** -- no game files, no vanilla scripts, no Creation Kit
binaries. `compile_papyrus` calls the Creation Kit's own `PapyrusCompiler.exe` from your local
install; it is not redistributable and is not included.

The xEdit program is not bundled. Radicle does compile in data derived from xEdit definitions; see
[Radicle/THIRD_PARTY_NOTICES.md](Radicle/THIRD_PARTY_NOTICES.md).

`Archive2.exe` and `PapyrusCompiler.exe` are Bethesda's and come with the Creation Kit. The editor
detects them in your Fallout 4 install and does not ship them.
