# Components inside the bundled usvfs binaries

FO4IDE ships the upstream `usvfs` release `v0.5.7.2` unmodified. The list below is that tag's `vcpkg.json`
dependency list, for the licence review. Licence names are those each project publishes; the texts have not
been compared against the exact versions vcpkg resolved.

| Component | Licence | Licence file |
|-----------|---------|--------------|
| usvfs | GPL-3.0-or-later | https://github.com/ModOrganizer2/usvfs/blob/v0.5.7.2/LICENSE |
| Boost (algorithm, any, dll, filesystem, format, interprocess, locale, multi-index, thread, predef, headers) | BSL-1.0 | https://www.boost.org/LICENSE_1_0.txt |
| spdlog | MIT | https://github.com/gabime/spdlog/blob/v1.x/LICENSE |
| fmt (pulled in by spdlog) | MIT | https://github.com/fmtlib/fmt/blob/master/LICENSE |
| AsmJit | Zlib | https://github.com/asmjit/asmjit/blob/master/LICENSE.md |
| udis86 | BSD-2-Clause | https://github.com/vmt/udis86/blob/master/LICENSE |

## udis86 License (BSD-2-Clause)

Copyright (c) 2002-2012, Vivek Thampi
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
