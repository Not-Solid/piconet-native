# Third-party notices

The program no longer contains code derived from the Dolphin emulator (https://github.com/dolphin-emu/dolphin). It reads Dolphin's
own files and formats where a player has them (Dolphin.ini, GCPadNew.ini and its mapping expressions, `.gci` saves,
texture packs), and liblzma, Zstandard, xxHash and libusb below were taken from the copies in Dolphin's source tree
(`Externals`), under their own licences. Earlier versions held code derived from Dolphin (the sound mixer and queue,
the processor's reciprocal estimates, parts of the controller code); those parts were written anew from the game's own
code and data, public documentation and recorded behaviour.

## m-overlay

The controller pictures in `port/native/menu/art/m-overlay` are from m-overlay (https://github.com/bkacjios/m-overlay), its default
skin's art from `source/textures/buttons`; its layout and colours are followed in the code that draws them (the native program's input display, `port/native/menu/menu_inputs.c`, and its GameCube button glyphs). Only art and
layout are used, none of its program. Licence: MIT, Copyright (c) 2020 Bkacjios, in full in `port/native/menu/art/m-overlay/LICENSE.txt`:

    MIT License
    
    Copyright (c) 2020 Bkacjios
    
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

## Kenney Input Prompts

The button glyphs in `port/native/menu/art/kenney` are from Kenney's Input Prompts 1.5A (https://kenney.nl/assets/input-prompts,
by Kenney, www.kenney.nl), the "Double" (128 px) pictures of the Xbox Series, PlayStation Series, Nintendo Switch,
Nintendo Gamecube and Keyboard & Mouse sets, re-saved as 8-bit RGBA PNGs and otherwise unchanged. Licence: Creative
Commons Zero (CC0, http://creativecommons.org/publicdomain/zero/1.0/), in `port/native/menu/art/kenney/License.txt`. No
credit is required; it is given here.

## stb_image

The picture decoder for emblem imports (`port/native/menu/menu_emblem_import.c`, PNG and JPG only) is stb_image v2.30 by
Sean Barrett and contributors (https://github.com/nothings/stb), unchanged, from commit
013ac3beddff3dbffafd5177e7972067cd2b5083 (2024-05-31): `port/native/menu/third_party/stb_image.h`, sha256
594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3. Licence: the public domain (Unlicense) or MIT, at
your choice, Copyright (c) 2017 Sean Barrett, in full in `port/native/menu/third_party/stb_image-LICENSE` (sha256
bebfe904b14301657e4e5d655c811d51fd31b97c455b9cc2d8600d6bac6cff63).

## stb_truetype

The menu's fonts are made into its letters at the start (`port/native/menu/menu_font.c`) by stb_truetype 1.26 by Sean
Barrett and contributors (https://github.com/nothings/stb), slightly changed, in `port/native/menu/third_party/stb_truetype.h`.
Licence: MIT or the public domain (Unlicense), at your choice; taken under MIT, from the end of that file:

    ALTERNATIVE A - MIT License
    Copyright (c) 2017 Sean Barrett
    Permission is hereby granted, free of charge, to any person obtaining a copy of
    this software and associated documentation files (the "Software"), to deal in
    the Software without restriction, including without limitation the rights to
    use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
    of the Software, and to permit persons to whom the Software is furnished to do
    so, subject to the following conditions:
    The above copyright notice and this permission notice shall be included in all
    copies or substantial portions of the Software.
    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
    AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
    SOFTWARE.

## picojson

The program's JSON reader and writer (settings, modes, replays: `port/core`) is picojson by Cybozu Labs and Kazuho Oku
(https://github.com/kazuho/picojson), in `port/core/third_party/picojson/picojson.h`. Licence: BSD-2-Clause, from that file:

    Copyright 2009-2010 Cybozu Labs, Inc.
    Copyright 2011-2014 Kazuho Oku
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice,
       this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
    AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
    ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
    LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
    CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGE.

## SADIE II

The headphones' head-related filters (Options' Spatial audio, Headphones: `port/native/audio/src/render_hrtf.h`, used by
`port/native/audio/src/render.c`) are made from the SADIE II database's head-related impulse
responses (the University of York, https://zenodo.org/records/12092466; Armstrong, Thresh, Murphy, Kearney, "A
Perceptual Evaluation of Individual and Non-Individual HRTFs: A Case Study of the SADIE II Database", Applied Sciences
8(11) 2029, 2018, doi:10.3390/app8112029): dummy head D1 (Neumann KU100), its 48 kHz responses. Copyright 2018 the
University of York; licence: Apache License 2.0 (the database's `LICENSE`; its text is under "Apache License 2.0"
below). Changed from the measurements, in `render_hrtf.h`: 1,082 of the directions taken (15 rings of 72 azimuths and
the two poles), each ear's onset measured and the between-ears time difference kept apart (made left/right symmetric
and smoothed along each ring), diffuse-field equalised, made minimum phase, cut to 64 taps, stored as 16-bit integers
(`port/native/audio/tools/hrtf_grid.py` makes the table from the database's archive and says each change).

## profanity-list

The chat's "Hide swear words" (`port/native/net/chat_mask.cpp`) masks words picked from profanity-list
(https://github.com/dsojevic/profanity-list, its `en.json` at commit c279243), compiled into the program from
`port/native/net/chat_tables.inc`. Licence: MIT, from its `LICENSE` (the protocol's `LICENSE-profanity-list.txt`):

    MIT License

    Copyright (c) 2021 David Sojevic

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

## liblzma

Replays are packed with liblzma 5.2.4 from XZ Utils (https://tukaani.org/xz/), compiled into the Windows program from the
copy in Dolphin's source (`Externals/liblzma`; the Linux program uses the system's). liblzma is in the public domain.

    XZ Utils Licensing (from its COPYING):

    - liblzma is in the public domain.

    You can do whatever you want with the files that have been put into
    the public domain. If you find public domain legally problematic,
    take the previous sentence as a license grant. If you still find
    the lack of copyright legally problematic, you have too many
    lawyers.

## Zstandard and xxHash

The program's undo log (its rollback) packs its pages with Zstandard 1.5.8 (https://github.com/facebook/zstd) and
hashes them with xxHash 0.8.3 (https://github.com/Cyan4973/xxHash), both compiled into the program from the copies in
Dolphin's source (`Externals/zstd`, `Externals/xxhash`; the versions are their headers'). Zstandard is offered under
BSD or GPL-2.0 and taken here under its BSD licence. Their texts, from their `LICENSE` files:

    BSD License

    For Zstandard software

    Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.

    Redistribution and use in source and binary forms, with or without modification,
    are permitted provided that the following conditions are met:

     * Redistributions of source code must retain the above copyright notice, this
       list of conditions and the following disclaimer.

     * Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.

     * Neither the name Facebook, nor Meta, nor the names of its contributors may
       be used to endorse or promote products derived from this software without
       specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
    ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
    (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
    LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
    ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
    SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

    xxHash Library
    Copyright (c) 2012-2021 Yann Collet
    All rights reserved.

    BSD 2-Clause License (https://www.opensource.org/licenses/bsd-license.php)

    Redistribution and use in source and binary forms, with or without modification,
    are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright notice, this
      list of conditions and the following disclaimer in the documentation and/or
      other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
    ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
    (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
    LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
    ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
    SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## curl

The program's network link (online lobbies, races over the relay, and its updates: `port/native/net`) is built on
libcurl 8.23.0 (https://curl.se), compiled into the program from its release source, HTTP only (Schannel, the system's
own TLS, on Windows). Licence: the curl licence (MIT/X-style), from its `COPYING`:

    COPYRIGHT AND PERMISSION NOTICE

    Copyright (c) 1996 - 2026, Daniel Stenberg, <daniel@haxx.se>, and many
    contributors, see the THANKS file.

    All rights reserved.

    Permission to use, copy, modify, and distribute this software for any purpose
    with or without fee is hereby granted, provided that the above copyright
    notice and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF THIRD PARTY RIGHTS. IN
    NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
    DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
    OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE
    OR OTHER DEALINGS IN THE SOFTWARE.

    Except as contained in this notice, the name of a copyright holder shall not
    be used in advertising or otherwise to promote the sale, use or other dealings
    in this Software without prior written authorization of the copyright holder.

## Mbed TLS

The Linux program's TLS (under libcurl) is Mbed TLS 3.6.7 LTS (https://github.com/Mbed-TLS/mbedtls), compiled into the
program from its release source; the Windows program uses Schannel and holds none of it. Mbed TLS is offered under
Apache-2.0 OR GPL-2.0-or-later, at the user's choice; it is taken here under the Apache License, Version 2.0
(https://www.apache.org/licenses/LICENSE-2.0), whose text is in Mbed TLS's `LICENSE` in its source.
Copyright The Mbed TLS Contributors.

## Embree

The sound's acoustics bake (`port/native/audio/acoustics`) traces its rays with Embree 4.4.1
(https://github.com/RenderKit/embree), compiled into the program from its release source (triangles only, AVX2 only,
its own task system; `port/native/audio/third_party/embree/README.md`). Copyright 2009-2021 Intel Corporation.
Licence: Apache License, Version 2.0 (its text is under "Apache License 2.0" below, and in Embree's `LICENSE.txt`).
Of the third-party code Embree's `third-party-programs.txt` lists, none is in the units the program compiles: the
others are its tutorials', its GPU path's or the ARM build's (sse2neon, MIT).

## Velopack

The Windows package's installer and updater are Velopack 1.2.161's (https://velopack.io,
https://github.com/velopack/velopack), as `vpk` 1.2.161 packs them from its own `vendor` folder: the installer
(`Setup.exe`, from `setup_x64.exe`), the updater (`Update.exe`, in the package as `Squirrel.exe`, from
`update_x64.exe`) and the small program that starts Piconet from its shortcut (in the package as
`Piconet_ExecutionStub.exe`, from `stub_x64.exe`).
So is `velopack_libc.dll` beside the program: Velopack's C library 1.2.161 (the release's
`velopack_libc_1.2.161.zip`, its `lib/velopack_libc_win_x64_msvc.dll` under the name its import library gives it),
unchanged, through which the program looks for, downloads and hands over its updates. Licence of all of these: MIT,
Copyright (c) Velopack Ltd. All rights reserved.:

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

### velopack_libc.dll: the Rust crates

`velopack_libc.dll` is built by Velopack from Rust and holds, compiled in, the Rust standard library and these 61
packages from crates.io: 41 with the names and versions its own file names (read from the DLL), and 20 more (19
crates, getrandom in two versions) that the library's static form names by its symbols (`lib-static/`), in the
versions Velopack's own lock file pins at its 1.2.161 tag
(`https://raw.githubusercontent.com/velopack/velopack/refs/tags/1.2.161/Cargo.lock`; its checksums are those of the
packages fetched). Each notice below is from the crate's own package of that exact version on crates.io
(`https://static.crates.io/crates/NAME/NAME-VERSION.crate`, fetched 2026-11-17); the licence named in brackets is the
one its `Cargo.toml` states.

**Under the MIT licence: 52 packages.** Where a crate is offered under a choice of licences ("MIT OR Apache-2.0" and
the like), MIT is the one taken here. Each one's copyright lines, as its MIT licence file has them:

- **anyhow** 1.0.104 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the author
  David Tolnay
- **base64** 0.23.1 (MIT OR Apache-2.0): Copyright (c) 2025 Alice Maz, Marshall Pierce
- **block-buffer** 0.12.1 (MIT OR Apache-2.0): Copyright (c) 2018-2025 The RustCrypto Project Developers
- **bytes** 1.12.1 (MIT): Copyright (c) 2018 Carl Lerche
- **chacha20** 0.10.2 (MIT OR Apache-2.0): Copyright (c) 2019-2026 The RustCrypto Project Developers
- **crc32fast** 1.5.2 (MIT OR Apache-2.0): Copyright (c) 2018 Sam Rijs, Alex Crichton and contributors
- **digest** 0.11.3 (MIT OR Apache-2.0): Copyright (c) 2017-2025 RustCrypto Developers; Copyright (c) 2017 Artyom
  Pavlov
- **flate2** 1.1.10 (MIT OR Apache-2.0): Copyright (c) 2014-2026 Alex Crichton
- **form_urlencoded** 1.2.2 (MIT OR Apache-2.0): Copyright (c) 2013-2016 The rust-url developers
- **getrandom** 0.2.17 (MIT OR Apache-2.0): Copyright (c) 2018-2024 The rust-random Project Developers; Copyright (c)
  2014 The Rust Project Developers
- **getrandom** 0.4.3 (MIT OR Apache-2.0): Copyright (c) 2018-2026 The rust-random Project Developers; Copyright (c)
  2014 The Rust Project Developers
- **glob** 0.3.4 (MIT OR Apache-2.0): Copyright (c) 2014 The Rust Project Developers
- **hashbrown** 0.17.1 (MIT OR Apache-2.0): Copyright (c) 2016 Amanieu d'Antras
- **http** 1.5.0 (MIT OR Apache-2.0): Copyright (c) 2017 http-rs authors
- **httparse** 1.10.1 (MIT OR Apache-2.0): Copyright (c) 2015-2025 Sean McArthur
- **hybrid-array** 0.4.15 (MIT OR Apache-2.0): Copyright (c) 2022-2026 The RustCrypto Project Developers
- **idna** 1.1.0 (MIT OR Apache-2.0): Copyright (c) 2013-2025 The rust-url developers
- **indexmap** 2.14.2 (Apache-2.0 OR MIT): Copyright (c) 2016--2017
- **itoa** 1.0.18 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the author
  David Tolnay
- **lazy_static** 1.5.0 (MIT OR Apache-2.0): Copyright (c) 2010 The Rust Project Developers
- **log** 0.4.34 (MIT OR Apache-2.0): Copyright (c) 2014 The Rust Project Developers
- **log-panics** 2.1.0 (MIT/Apache-2.0): Copyright (c) 2016 The rust-log-panics Developers
- **memchr** 2.8.3 (Unlicense OR MIT): Copyright (c) 2015 Andrew Gallant
- **percent-encoding** 2.3.2 (MIT OR Apache-2.0): Copyright (c) 2013-2025 The rust-url developers
- **rand** 0.10.3 (MIT OR Apache-2.0): Copyright 2018 Developers of the Rand project; Copyright (c) 2014 The Rust
  Project Developers
- **rand_core** 0.10.1 (MIT OR Apache-2.0): Copyright (c) 2018-2026 The Rand Project Developers
- **rustc-demangle** 0.1.28 (MIT/Apache-2.0): Copyright (c) 2014 Alex Crichton
- **rustls** 0.23.45 (Apache-2.0 OR ISC OR MIT): Copyright (c) 2016 Joseph Birr-Pixton <jpixton@gmail.com>
- **rustls-pki-types** 1.15.1 (MIT OR Apache-2.0): Copyright (c) 2023 Dirkjan Ochtman <dirkjan@ochtman.nl>
- **semver** 1.0.28 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the author
  David Tolnay
- **serde** 1.0.229 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the authors
  Erick Tryzelaar and David Tolnay
- **serde_core** 1.0.229 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the
  authors Erick Tryzelaar and David Tolnay
- **serde_json** 1.0.151 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the
  authors Erick Tryzelaar and David Tolnay
- **sha1** 0.11.0 (MIT OR Apache-2.0): Copyright (c) 2016-2026 The RustCrypto Project Developers; Copyright (c) 2016
  Artyom Pavlov; Copyright (c) 2009-2013 Mozilla Foundation; Copyright (c) 2006-2009 Graydon Hoare
- **sha2** 0.11.0 (MIT OR Apache-2.0): Copyright (c) 2016-2026 The RustCrypto Project Developers; Copyright (c) 2016
  Artyom Pavlov; Copyright (c) 2009-2013 Mozilla Foundation; Copyright (c) 2006-2009 Graydon Hoare
- **simplelog** 0.12.2 (MIT OR Apache-2.0): Copyright (c) 2015 Victor Brekenfeld
- **smallvec** 1.16.1 (MIT OR Apache-2.0): Copyright (c) 2018 The Servo Project Developers
- **time** 0.3.55 (MIT OR Apache-2.0): Copyright (c) Jacob Pratt et al.
- **time-core** 0.1.9 (MIT OR Apache-2.0): Copyright (c) Jacob Pratt et al.
- **typenum** 1.20.1 (MIT OR Apache-2.0): Copyright (c) 2014 Paho Lurie-Gregg
- **ureq** 3.4.2 (MIT OR Apache-2.0): Copyright (c) 2019 Martin Algesten
- **ureq-proto** 0.6.4 (MIT OR Apache-2.0): Copyright 2022 Martin Algesten
- **url** 2.5.8 (MIT OR Apache-2.0): Copyright (c) 2013-2025 The rust-url developers
- **utf8-zero** 0.8.1 (MIT OR Apache-2.0): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the authors
  Simon Sapin and Martin Algesten
- **utf8_iter** 1.0.4 (Apache-2.0 OR MIT): Copyright Mozilla Foundation
- **uuid** 1.26.1 (Apache-2.0 OR MIT): Copyright (c) 2014 The Rust Project Developers; Copyright (c) 2018 Ashley
  Mannix, Christopher Armstrong, Dylan DPC, Hunar Roop Kahlon
- **windows** 0.62.2 (MIT OR Apache-2.0): Copyright (c) Microsoft Corporation.
- **windows-result** 0.4.1 (MIT OR Apache-2.0): Copyright (c) Microsoft Corporation.
- **xml** 1.4.0 (MIT): Copyright (c) 2014 Vladimir Matveev
- **zeroize** 1.9.0 (Apache-2.0 OR MIT): Copyright (c) 2018-2026 The RustCrypto Project Developers
- **zip** 8.6.0 (MIT): Copyright (c) 2014 Mathijs van de Nes
- **zmij** 1.0.23 (MIT): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names the author David Tolnay

The MIT text, the same in all 52 files word for word (line breaks and a title line aside; the files of windows and
windows-result lack only its last full stop); here from bytes 1.12.1's `LICENSE`:

    Permission is hereby granted, free of charge, to any
    person obtaining a copy of this software and associated
    documentation files (the "Software"), to deal in the
    Software without restriction, including without
    limitation the rights to use, copy, modify, merge,
    publish, distribute, sublicense, and/or sell copies of
    the Software, and to permit persons to whom the Software
    is furnished to do so, subject to the following
    conditions:

    The above copyright notice and this permission notice
    shall be included in all copies or substantial portions
    of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF
    ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED
    TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
    PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT
    SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
    OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR
    IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
    DEALINGS IN THE SOFTWARE.

Three of these packages also hold a `COPYRIGHT` file: rand, rand_core and utf8_iter.

rand 0.10.3's `COPYRIGHT`:

    Copyrights in the Rand project are retained by their contributors. No
    copyright assignment is required to contribute to the Rand project.

    For full authorship information, see the version control history.

    Except as otherwise noted (below and/or in individual files), Rand is
    licensed under the Apache License, Version 2.0 <LICENSE-APACHE> or
    <http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
    <LICENSE-MIT> or <http://opensource.org/licenses/MIT>, at your option.

    The Rand project includes code from the Rust project
    published under these same licenses.

rand_core 0.10.1's `COPYRIGHT`:

    Copyrights in the Rand project are retained by their contributors. No
    copyright assignment is required to contribute to the Rand project.

    For full authorship information, see the version control history.

    Except as otherwise noted (below and/or in individual files), Rand is
    licensed under the Apache License, Version 2.0 <LICENSE-APACHE> or
    <http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
    <LICENSE-MIT> or <http://opensource.org/licenses/MIT>, at your option.

utf8_iter 1.0.4's `COPYRIGHT`:

    Copyright Mozilla Foundation

    Licensed under the Apache License (Version 2.0), or the MIT license,
    (the "Licenses") at your option. You may not use this file except in
    compliance with one of the Licenses. You may obtain copies of the
    Licenses at:

       https://www.apache.org/licenses/LICENSE-2.0
       https://opensource.org/licenses/MIT

    Unless required by applicable law or agreed to in writing, software
    distributed under the Licenses is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the Licenses for the specific language governing permissions and
    limitations under the Licenses.

    --

    Test code is dedicated to the Public Domain when so designated (see
    the individual files for PD/CC0-dedicated sections).

    --

    The implementation for Utf8CharIndices was adapted from the
    CharIndices implementation of the Rust standard library at revision
    ab32548539ec38a939c1b58599249f3b54130026
    (https://github.com/rust-lang/rust/blob/ab32548539ec38a939c1b58599249f3b54130026/library/core/src/str/iter.rs).

    Excerpt from https://github.com/rust-lang/rust/blob/ab32548539ec38a939c1b58599249f3b54130026/COPYRIGHT ,
    which refers to
    https://github.com/rust-lang/rust/blob/ab32548539ec38a939c1b58599249f3b54130026/LICENSE-APACHE
    and
    https://github.com/rust-lang/rust/blob/ab32548539ec38a939c1b58599249f3b54130026/LICENSE-MIT
    :

    For full authorship information, see the version control history or
    https://thanks.rust-lang.org

    Except as otherwise noted (below and/or in individual files), Rust is
    licensed under the Apache License, Version 2.0 <LICENSE-APACHE> or
    <http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
    <LICENSE-MIT> or <http://opensource.org/licenses/MIT>, at your option.

**The Rust standard library**, as the compiler that built the library had it: rustc 1.101.0-nightly (c1070d693
2026-09-28), the version the release's static form states. That is a nightly build with no release tag of its own, so
these are the Rust repository's files at that commit (`https://raw.githubusercontent.com/rust-lang/rust/c1070d693/`,
fetched 2026-11-17). Rust is offered under MIT or Apache-2.0; MIT is the one taken here. Its `LICENSE-MIT` has the
line "Copyright (c) The Rust Project Contributors" and then the MIT text above, word for word. Its `COPYRIGHT`:

    Short version for non-lawyers:

    The Rust Project is dual-licensed under Apache 2.0 and MIT
    terms.

    It is Copyright (c) The Rust Project Contributors.

    Longer version:

    Copyrights in the Rust project are retained by their contributors. No
    copyright assignment is required to contribute to the Rust project.

    Some files include explicit copyright notices and/or license notices.
    For full authorship information, see the version control history or
    <https://thanks.rust-lang.org>

    Except as otherwise noted, Rust is licensed under the Apache License, Version
    2.0 <LICENSE-APACHE> or <http://www.apache.org/licenses/LICENSE-2.0> or the MIT
    license <LICENSE-MIT> or <http://opensource.org/licenses/MIT>, at your option.

    We track licenses for third-party materials in two ways:

    * We use [REUSE](https://reuse.software) to track license information for
      in-tree source files - both those authored by the Rust project and those
      authored by third parties. See `REUSE.toml`, and our cached output of the
      `reuse` tool which is committed to `license-metadata.json`.
    * We use `cargo` to track license information for out-of-tree dependencies.

    These two sources of information are collected by the tool `generate-copyright`
    into a file called `COPYRIGHT.html`, which is shipped with each binary release
    of Rust. Please refer to that file for detailed information as to the components of
    any given Rust release. We also produce a `COPYRIGHT-library.html` file which only
    covers the subset of source code used in the Rust Standard Library, as opposed
    to the toolchain as a whole.

The `COPYRIGHT-library.html` that text speaks of (the standard library's own third-party parts) comes only with Rust's
binary releases, not in its repository; it is not reproduced here.

**ring** 0.17.14 (Apache-2.0 AND ISC). Its `LICENSE`:

    *ring* uses an "ISC" license, like BoringSSL used to use, for new code
    files. See LICENSE-other-bits for the text of that license.

    See LICENSE-BoringSSL for code that was sourced from BoringSSL under the
    Apache 2.0 license. Some code that was sourced from BoringSSL under the ISC
    license. In each case, the license info is at the top of the file.

    See src/polyfill/once_cell/LICENSE-APACHE and src/polyfill/once_cell/LICENSE-MIT
    for the license to code that was sourced from the once_cell project.

Its `LICENSE-other-bits` (the ISC text):

    Copyright 2015-2025 Brian Smith.

    Permission to use, copy, modify, and/or distribute this software for any
    purpose with or without fee is hereby granted, provided that the above
    copyright notice and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
    WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
    SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION
    OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
    CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

Its `LICENSE-BoringSSL` is the Apache License 2.0 (the text under "Apache License 2.0" at the end of this file, word
for word, with `http:` where that one has `https:` in its links) followed by this:

    Licenses for support code
    -------------------------

    Parts of the TLS test suite are under the Go license. This code is not included
    in BoringSSL (i.e. libcrypto and libssl) when compiled, however, so
    distributing code linked against BoringSSL does not trigger this license:

    Copyright (c) 2009 The Go Authors. All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

       * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
       * Redistributions in binary form must reproduce the above
    copyright notice, this list of conditions and the following disclaimer
    in the documentation and/or other materials provided with the
    distribution.
       * Neither the name of Google Inc. nor the names of its
    contributors may be used to endorse or promote products derived from
    this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
    "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
    LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
    A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


    BoringSSL uses the Chromium test infrastructure to run a continuous build,
    trybots etc. The scripts which manage this, and the script for generating build
    metadata, are under the Chromium license. Distributing code linked against
    BoringSSL does not trigger this license.

    Copyright 2015 The Chromium Authors. All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

       * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
       * Redistributions in binary form must reproduce the above
    copyright notice, this list of conditions and the following disclaimer
    in the documentation and/or other materials provided with the
    distribution.
       * Neither the name of Google Inc. nor the names of its
    contributors may be used to endorse or promote products derived from
    this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
    "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
    LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
    A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Its `third_party/fiat/LICENSE` (the Apache License 2.0 again, with this notice):

    The Apache License, Version 2.0 (Apache-2.0)

    Copyright 2015-2020 the fiat-crypto authors (see the AUTHORS file)

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.

The code from once_cell (`src/polyfill/once_cell`) is offered under MIT or Apache-2.0; MIT is taken here. Its
`LICENSE-MIT` (no copyright line; one word differs from the MIT text above):

    Permission is hereby granted, free of charge, to any
    person obtaining a copy of this software and associated
    documentation files (the "Software"), to deal in the
    Software without restriction, including without
    limitation the rights to use, copy, modify, merge,
    publish, distribute, sublicense, and/or sell copies of
    the Software, and to permit persons to whom the Software
    is furnished to do so, subject to the following
    conditions:

    The above copyright notice and this permission notice
    shall be included in all copies or substantial portions
    of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF
    ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED
    TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
    PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT
    SHALL THE AUTHOR OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
    OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR
    IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
    DEALINGS IN THE SOFTWARE.

**rustls-webpki** 0.103.15 (ISC). Its `LICENSE` (the package holds no `third-party/chromium` folder: those files are
not part of it):

    Except as otherwise noted, this project is licensed under the following
    (ISC-style) terms:

    Copyright 2015 Brian Smith.

    Permission to use, copy, modify, and/or distribute this software for any
    purpose with or without fee is hereby granted, provided that the above
    copyright notice and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHORS DISCLAIM ALL WARRANTIES
    WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR
    ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
    ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
    OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

    The files under third-party/chromium are licensed as described in
    third-party/chromium/LICENSE.

**untrusted** 0.9.0 (ISC). Its `LICENSE.txt`:

    // Copyright 2015-2016 Brian Smith.
    //
    // Permission to use, copy, modify, and/or distribute this software for any
    // purpose with or without fee is hereby granted, provided that the above
    // copyright notice and this permission notice appear in all copies.
    //
    // THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHORS DISCLAIM ALL WARRANTIES
    // WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    // MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR
    // ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    // WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
    // ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
    // OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

**subtle** 2.6.1 (BSD-3-Clause). Its `LICENSE`:

    Copyright (c) 2016-2017 Isis Agora Lovecruft, Henry de Valence. All rights reserved.
    Copyright (c) 2016-2024 Isis Agora Lovecruft. All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

    1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

    3. Neither the name of the copyright holder nor the names of its
    contributors may be used to endorse or promote products derived from
    this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
    IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
    TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
    TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
    PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
    LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
    NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
    SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

**icu_collections** 2.3.0, **icu_normalizer** 2.3.0, **icu_properties** 2.3.0 and **zerovec** 0.11.8 (Unicode-3.0).
Each one's `LICENSE` (the four files are the same, byte for byte):

    UNICODE LICENSE V3

    COPYRIGHT AND PERMISSION NOTICE

    Copyright © 2020-2024 Unicode, Inc.

    NOTICE TO USER: Carefully read the following legal agreement. BY
    DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
    SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
    TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
    DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

    Permission is hereby granted, free of charge, to any person obtaining a
    copy of data files and any associated documentation (the "Data Files") or
    software and any associated documentation (the "Software") to deal in the
    Data Files or Software without restriction, including without limitation
    the rights to use, copy, modify, merge, publish, distribute, and/or sell
    copies of the Data Files or Software, and to permit persons to whom the
    Data Files or Software are furnished to do so, provided that either (a)
    this copyright and permission notice appear with all copies of the Data
    Files or Software, or (b) this copyright and permission notice appear in
    associated Documentation.

    THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
    KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
    THIRD PARTY RIGHTS.

    IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
    BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
    OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
    WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
    ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
    FILES OR SOFTWARE.

    Except as contained in this notice, the name of a copyright holder shall
    not be used in advertising or otherwise to promote the sale, use or other
    dealings in these Data Files or Software without prior written
    authorization of the copyright holder.

    SPDX-License-Identifier: Unicode-3.0

    —

    Portions of ICU4X may have been adapted from ICU4C and/or ICU4J.
    ICU 1.8.1 to ICU 57.1 © 1995-2016 International Business Machines Corporation and others.

**zlib-rs** 0.6.8 (Zlib). Its `LICENSE`:

    (C) 2024 Trifecta Tech Foundation

    This software is provided 'as-is', without any express or implied
    warranty. In no event will the authors be held liable for any damages
    arising from the use of this software.

    Permission is granted to anyone to use this software for any purpose,
    including commercial applications, and to alter it and redistribute it
    freely, subject to the following restrictions:

    1. The origin of this software must not be misrepresented; you must not
       claim that you wrote the original software. If you use this software
       in a product, an acknowledgment in the product documentation would be
       appreciated but is not required.

    2. Altered source versions must be plainly marked as such, and must not be
       misrepresented as being the original software.

    3. This notice may not be removed or altered from any source distribution.

No package of the 61 has a NOTICE file.

### Update.exe, Setup.exe and the start stub: their Rust crates

Velopack's three programs above are built from Rust, with the Rust standard library and the packages from crates.io
that their own files name (`...\registry\src\index.crates.io-...\NAME-VERSION\...`, read from the files as
packed; their paths name a nightly Rust toolchain, as velopack_libc.dll's do, whose standard library's texts are
above): 81 packages, 70 in `Update.exe`, 76 in `Setup.exe`, 8 in the start stub.

32 of them are among the packages of `velopack_libc.dll` above, at the same versions, under the licences and
with the texts given there: anyhow 1.0.104, base64 0.23.1, bytes 1.12.1, crc32fast 1.5.2, flate2 1.1.10, glob 0.3.4, hashbrown 0.17.1, http 1.5.0,
httparse 1.10.1, indexmap 2.14.2, itoa 1.0.18, lazy_static 1.5.0, log-panics 2.1.0, memchr 2.8.3, rand 0.10.3, ring
0.17.14, rustc-demangle 0.1.28, rustls 0.23.45, rustls-pki-types 1.15.1, rustls-webpki 0.103.15, semver 1.0.28,
simplelog 0.12.2, smallvec 1.16.1, time 0.3.55, untrusted 0.9.0, ureq 3.4.2, ureq-proto 0.6.4, utf8-zero 0.8.1,
windows 0.62.2, xml 1.4.0, zip 8.6.0, zlib-rs 0.6.8.

Their notices below are from each crate's own package of that exact version on crates.io, as docs.rs shows its
files (`https://docs.rs/crate/NAME/VERSION/source/`, read 2026-12-06); the licence named in brackets is the one
crates.io states for that version. None of these packages has a NOTICE file. The program in the second brackets
holds the package.

**Under the MIT licence: 42 packages.** Where a crate is offered under a choice of licences, MIT is the one
taken here; its text is the MIT text above. Each one's copyright lines, as its MIT licence file has them:

- **aho-corasick** 1.1.5 (Unlicense OR MIT; Update.exe and Setup.exe): Copyright (c) 2015 Andrew Gallant
- **anstream** 1.0.0 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) Individual contributors
- **anstyle** 1.0.14 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) Individual contributors
- **bumpalo** 3.20.3 (MIT OR Apache-2.0; Update.exe): Copyright (c) 2019 Nick Fitzgerald
- **chrono** 0.4.45 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2014, Kang Seonghoon.
- **clap_builder** 4.6.7 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) Individual contributors
- **clap_lex** 1.1.1 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) Individual contributors
- **crossbeam-deque** 0.8.8 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2019 The Crossbeam Project
  Developers
- **crossbeam-epoch** 0.9.21 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2019 The Crossbeam Project
  Developers
- **fast_image_resize** 6.1.0 (MIT OR Apache-2.0; Setup.exe): Copyright (c) 2021 Kirill Kuzminykh
- **fdeflate** 0.3.7 (MIT OR Apache-2.0; Setup.exe): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names
  the authors The image-rs Developers
- **fluent-bundle** 0.16.0 (Apache-2.0 OR MIT; Update.exe and Setup.exe): Copyright 2017 Mozilla
- **fluent-langneg** 0.13.1 (Apache-2.0 OR MIT; Update.exe and Setup.exe): its package holds no licence file; its
  `Cargo.toml` names the author Zibi Braniecki
- **fluent-syntax** 0.12.0 (Apache-2.0 OR MIT; Update.exe and Setup.exe): Copyright 2017 Mozilla
- **gif** 0.14.2 (MIT OR Apache-2.0; Setup.exe): Copyright (c) 2015 nwin
- **image** 0.25.10 (MIT OR Apache-2.0; Setup.exe): its `LICENSE-MIT` has no copyright line; its `Cargo.toml` names
  the authors The image-rs Developers
- **intl-memoizer** 0.5.3 (Apache-2.0 OR MIT; Update.exe and Setup.exe): Copyright 2017 Mozilla
- **intl_pluralrules** 7.0.2 (Apache-2.0/MIT; Update.exe and Setup.exe): its package holds no licence file; its
  `Cargo.toml` names the authors Kekoa Riggin and Zibi Braniecki
- **memmap2** 0.9.11 (MIT OR Apache-2.0; Setup.exe): Copyright (c) 2020 Yevhenii Reizner; Copyright (c) 2015 Dan
  Burkert
- **normpath** 1.5.2 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2020 dylni
  (https://github.com/dylni); its `LICENSE-THIRD-PARTY` adds, for code it took from the Rust project and from fruity,
  their MIT and Apache texts and fruity's line Copyright (c) 2020 Nikolai Vazquez
- **oneshot** 0.2.1 (MIT OR Apache-2.0; Update.exe and Setup.exe): its `LICENSE-MIT` has no copyright line; its
  `Cargo.toml` names the author Linus Färnstrand
- **os_info** 3.15.0 (MIT; Setup.exe): Copyright (c) 2017 Stanislav Tkach
- **png** 0.18.1 (MIT OR Apache-2.0; Setup.exe): Copyright (c) 2015 nwin
- **rayon** 1.12.0 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2010 The Rust Project Developers
- **rayon-core** 1.13.0 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2010 The Rust Project Developers
- **regex** 1.13.1 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2014 The Rust Project Developers
- **regex-automata** 0.4.18 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2014 The Rust Project
  Developers
- **regex-syntax** 0.8.11 (MIT OR Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2014 The Rust Project
  Developers
- **rustc-hash** 2.1.3 (Apache-2.0 OR MIT; Update.exe and Setup.exe): its `LICENSE-MIT` has no copyright line; its
  `Cargo.toml` names the authors The Rust Project Developers
- **strsim** 0.11.1 (MIT; Update.exe and Setup.exe): Copyright (c) 2015 Danny Guo; Copyright (c) 2016 Titus Wormer
  <tituswormer@gmail.com>; Copyright (c) 2018 Akash Kurdekar
- **termcolor** 1.4.1 (Unlicense OR MIT; Update.exe and Setup.exe): Copyright (c) 2015 Andrew Gallant
- **time** 0.1.45 (MIT/Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2014 The Rust Project Developers
- **type-map** 0.5.1 (MIT/Apache-2.0; Update.exe and Setup.exe): Copyright (c) 2022 Jacob Brown; Copyright (c)
  2017-NOW Actix Team
- **typed-path** 0.12.3 (MIT OR Apache-2.0; Update.exe): its `LICENSE-MIT` has no copyright line; its `Cargo.toml`
  names the author Chip Senkbeil
- **walkdir** 2.5.0 (Unlicense/MIT; Update.exe): Copyright (c) 2015 Andrew Gallant
- **weezl** 0.1.12 (MIT OR Apache-2.0; Setup.exe): Copyright (c) HeroicKatora 2020
- **widestring** 1.2.1 (MIT OR Apache-2.0; Update.exe and Setup.exe): its `LICENSE-MIT` has no copyright line and its
  `Cargo.toml` names no author
- **winapi-util** 0.1.11 (Unlicense OR MIT; Update.exe and Setup.exe): Copyright (c) 2017 Andrew Gallant
- **winreg** 0.56.0 (MIT; Update.exe and Setup.exe): Copyright (c) 2015 Igor Shaula
- **xdialog** 3.1.9 (MIT; Update.exe and Setup.exe): Copyright © 2024 Caelan Sayler, Velopack Ltd.
- **zune-core** 0.5.3 (MIT OR Apache-2.0 OR Zlib; Setup.exe): Copyright (c) zune-image developers
- **zune-jpeg** 0.5.15 (MIT OR Apache-2.0 OR Zlib; Setup.exe): Copyright (c) zune-image developers

**Under the Apache License 2.0: 3 packages** (its text under "Apache License 2.0" at the end of this file):

- **fs_at** 0.2.1 (Apache-2.0; Update.exe and Setup.exe): its package holds no licence file; its `Cargo.toml` names
  the author Robert Collins
- **pretty-bytes-rust** 0.3.0 (Apache-2.0; Setup.exe): its `LICENSE` is the Apache License 2.0 with no copyright line;
  its `Cargo.toml` names the author Patrick Desjardins
- **zopfli** 0.8.3 (Apache-2.0; Update.exe): Copyright 2011 Google Inc. (its `COPYING`)

**Under the Unicode License v3: 3 packages** (its text above, under icu_collections): **icu_locid** 1.5.0, **tinystr**
0.7.6 and **zerovec** 0.10.4 (Update.exe and Setup.exe); each one's `LICENSE`: Copyright © 2020-2024 Unicode, Inc.

**zstd-safe** 8.0.0 (BSD-3-Clause; Update.exe). Its `LICENSE`:

    BSD 3-Clause License

    Copyright (c) 2026, Alexandre Bury

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this
       list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.

    3. Neither the name of the copyright holder nor the names of its
       contributors may be used to endorse or promote products derived from
       this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
    AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
    FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
    CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
    OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Dear ImGui

The program's tuning panel (`port/native/menu/menu_tune_panel.cpp`) compiles Dear ImGui 1.91.9b, docking branch
(https://github.com/ocornut/imgui), into the program; from its `LICENSE.txt`:

    The MIT License (MIT)

    Copyright (c) 2014-2025 Omar Cornut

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

## The runtime libraries

The Windows program comes with these libraries beside it (`port/native/app/tools/land-lib.sh` `DLLS` and `VC_DLLS`). Each one's
notice follows; a text is the library's own licence file (or its source's licence header) as it is on the build
machine.

### aurora-present.dll: the renderer, with lines carried over from Aurora

`aurora-present.dll` is the program's renderer and window, built from this repository's `port/native/render`,
under the Mozilla Public License 2.0 like the program (`LICENSE`; where its code came from:
`port/native/render/THIRD_PARTY.md`). The
folder began as the recomp core's GXRuntime; none of GXRuntime's authors' code is left in it, and the presenter that
came with it
(`backends/aurora/aurora_present.cpp`, `include/gxruntime/aurora_present.h`) was written by the Piconet authors. It
holds lines carried over from Aurora (https://github.com/encounter/aurora; `port/native/render/graphics/aurora`; the
upstream pin and which files are still substantially Aurora's: `port/native/render/THIRD_PARTY.md`), MIT, from its
`LICENSE`
(`port/native/render/graphics/aurora/LICENSE`):

    The MIT License

    Copyright (c) 2022 Luke Street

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

It is linked with these libraries, compiled into it.

**Abseil** 20240722.0 (https://github.com/abseil/abseil-cpp), Apache License 2.0 (its text is under "Apache License
2.0" below).

**{fmt}** 12.1.0 (https://github.com/fmtlib/fmt), from its `LICENSE`:

    Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors

    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the
    "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be
    included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
    NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
    LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
    OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
    WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

    --- Optional exception to the license ---

    As an exception, if, as a result of your compiling your source code, portions
    of this Software are embedded into a machine-executable object form of such
    source code, you may redistribute such embedded portions in such object form
    without including the above copyright and permission notices.

**FreeType** 2.14.3: its notice and licence are the next part, "FreeType (in aurora-present.dll)".

**xxHash** 0.8.3 (https://github.com/Cyan4973/xxHash), from its `LICENSE`:

    xxHash Library
    Copyright (c) 2012-2021 Yann Collet
    All rights reserved.

    BSD 2-Clause License (https://www.opensource.org/licenses/bsd-license.php)

    Redistribution and use in source and binary forms, with or without modification,
    are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright notice, this
      list of conditions and the following disclaimer in the documentation and/or
      other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
    ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
    (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
    LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
    ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
    SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

**glslang** 16.0.0, commit a57276bf558f5cf94d3a9854ebdf5a2236849a5a (https://github.com/KhronosGroup/glslang; the renderer
compiles its shaders to SPIR-V with it at run time), from its `LICENSE.txt`, whose Apache License 2.0 text is under "Apache
License 2.0" below. Its "GPL 3 with special bison exception" covers the parser Bison generated, which this commit still
has and the renderer compiles in (`glslang/MachineIndependent/glslang_tab.cpp` and `glslang_tab.cpp.h`: their header
says "Copyright (C) 1984, 1989-1990, 2000-2015, 2018-2021 Free Software Foundation, Inc.", the GNU General Public
License version 3 or later, https://www.gnu.org/licenses/gpl-3.0.txt). Those files carry Bison's exception, which
lets a larger work that holds the parser skeleton be distributed under terms of one's choice, so the renderer that
holds them is distributed under its own terms (the Mozilla Public License 2.0). The exception, from those files:

    /* As a special exception, you may create a larger work that contains
       part or all of the Bison parser skeleton and distribute that work
       under terms of your choice, so long as that work isn't itself a
       parser generator using the skeleton or a modified version thereof
       as a parser skeleton.  Alternatively, if you modify or redistribute
       the parser skeleton itself, you may (at your option) remove this
       special exception, which will cause the skeleton and the resulting
       Bison output files to be licensed under the GNU General Public
       License without this special exception.

       This special exception was added by the Free Software Foundation in
       version 2.2 of Bison.  */

The rest of `LICENSE.txt`:

    Here, glslang proper means core GLSL parsing, HLSL parsing, and SPIR-V code
    generation. Glslang proper requires use of a number of licenses, one that covers
    preprocessing and others that covers non-preprocessing.

    Bison was removed long ago. You can build glslang from the source grammar,
    using tools of your choice, without using bison or any bison files.

    Other parts, outside of glslang proper, include:

    - gl_types.h, only needed for OpenGL-like reflection, and can be left out of
      a parse and codegen project.  See it for its license.

    - update_glslang_sources.py, which is not part of the project proper and does
      not need to be used.

    - Google tests and SPIR-V tools, and anything in the external subdirectory
      are external and optional; see them for their respective licenses.

    --------------------------------------------------------------------------------

    The core of glslang-proper, minus the preprocessor is licenced as follows:

    --------------------------------------------------------------------------------
    3-Clause BSD License
    --------------------------------------------------------------------------------

    //
    // Copyright (C) 2015-2018 Google, Inc.
    // Copyright (C) <various other dates and companies>
    //
    // All rights reserved.
    //
    // Redistribution and use in source and binary forms, with or without
    // modification, are permitted provided that the following conditions
    // are met:
    //
    //    Redistributions of source code must retain the above copyright
    //    notice, this list of conditions and the following disclaimer.
    //
    //    Redistributions in binary form must reproduce the above
    //    copyright notice, this list of conditions and the following
    //    disclaimer in the documentation and/or other materials provided
    //    with the distribution.
    //
    //    Neither the name of 3Dlabs Inc. Ltd. nor the names of its
    //    contributors may be used to endorse or promote products derived
    //    from this software without specific prior written permission.
    //
    // THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
    // "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
    // LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
    // FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
    // COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
    // INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
    // BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
    // LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
    // CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
    // LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
    // ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    // POSSIBILITY OF SUCH DAMAGE.
    //


    --------------------------------------------------------------------------------
    2-Clause BSD License
    --------------------------------------------------------------------------------

    Copyright 2020 The Khronos Group Inc

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


    --------------------------------------------------------------------------------
    The MIT License
    --------------------------------------------------------------------------------

    Copyright 2020 The Khronos Group Inc

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.


    --------------------------------------------------------------------------------

    [the Apache License 2.0 below; the GPL 3 with the Bison exception: its exception is quoted above]

    --------------------------------------------------------------------------------

    The preprocessor has the core licenses stated above, plus additional licences:

    /****************************************************************************\
    Copyright (c) 2002, NVIDIA Corporation.

    NVIDIA Corporation("NVIDIA") supplies this software to you in
    consideration of your agreement to the following terms, and your use,
    installation, modification or redistribution of this NVIDIA software
    constitutes acceptance of these terms.  If you do not agree with these
    terms, please do not use, install, modify or redistribute this NVIDIA
    software.

    In consideration of your agreement to abide by the following terms, and
    subject to these terms, NVIDIA grants you a personal, non-exclusive
    license, under NVIDIA's copyrights in this original NVIDIA software (the
    "NVIDIA Software"), to use, reproduce, modify and redistribute the
    NVIDIA Software, with or without modifications, in source and/or binary
    forms; provided that if you redistribute the NVIDIA Software, you must
    retain the copyright notice of NVIDIA, this notice and the following
    text and disclaimers in all such redistributions of the NVIDIA Software.
    Neither the name, trademarks, service marks nor logos of NVIDIA
    Corporation may be used to endorse or promote products derived from the
    NVIDIA Software without specific prior written permission from NVIDIA.
    Except as expressly stated in this notice, no other rights or licenses
    express or implied, are granted by NVIDIA herein, including but not
    limited to any patent rights that may be infringed by your derivative
    works or by other works in which the NVIDIA Software may be
    incorporated. No hardware is licensed hereunder.

    THE NVIDIA SOFTWARE IS BEING PROVIDED ON AN "AS IS" BASIS, WITHOUT
    WARRANTIES OR CONDITIONS OF ANY KIND, EITHER EXPRESS OR IMPLIED,
    INCLUDING WITHOUT LIMITATION, WARRANTIES OR CONDITIONS OF TITLE,
    NON-INFRINGEMENT, MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE, OR
    ITS USE AND OPERATION EITHER ALONE OR IN COMBINATION WITH OTHER
    PRODUCTS.

    IN NO EVENT SHALL NVIDIA BE LIABLE FOR ANY SPECIAL, INDIRECT,
    INCIDENTAL, EXEMPLARY, CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
    TO, LOST PROFITS; PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
    USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) OR ARISING IN ANY WAY
    OUT OF THE USE, REPRODUCTION, MODIFICATION AND/OR DISTRIBUTION OF THE
    NVIDIA SOFTWARE, HOWEVER CAUSED AND WHETHER UNDER THEORY OF CONTRACT,
    TORT (INCLUDING NEGLIGENCE), STRICT LIABILITY OR OTHERWISE, EVEN IF
    NVIDIA HAS BEEN ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
    \****************************************************************************/

    /*
    ** Copyright (c) 2014-2016 The Khronos Group Inc.
    **
    ** Permission is hereby granted, free of charge, to any person obtaining a copy
    ** of this software and/or associated documentation files (the "Materials"),
    ** to deal in the Materials without restriction, including without limitation
    ** the rights to use, copy, modify, merge, publish, distribute, sublicense,
    ** and/or sell copies of the Materials, and to permit persons to whom the
    ** Materials are furnished to do so, subject to the following conditions:
    **
    ** The above copyright notice and this permission notice shall be included in
    ** all copies or substantial portions of the Materials.
    **
    ** MODIFICATIONS TO THIS FILE MAY MEAN IT NO LONGER ACCURATELY REFLECTS KHRONOS
    ** STANDARDS. THE UNMODIFIED, NORMATIVE VERSIONS OF KHRONOS SPECIFICATIONS AND
    ** HEADER INFORMATION ARE LOCATED AT https://www.khronos.org/registry/
    **
    ** THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
    ** OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    ** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
    ** THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    ** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
    ** FROM,OUT OF OR IN CONNECTION WITH THE MATERIALS OR THE USE OR OTHER DEALINGS
    ** IN THE MATERIALS.
    */

**Vulkan Memory Allocator** 3.2.0, commit 3bab6924988e5f19bf36586a496156cf72f70d9f
(https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator), from its `LICENSE.txt`:

    Copyright (c) 2017-2024 Advanced Micro Devices, Inc. All rights reserved.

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

**Vulkan-Headers** 1.4.307, commit 39f924b810e561fd86b2558b6711ca68d4363f68 (https://github.com/KhronosGroup/Vulkan-Headers;
the renderer opens the system's Vulkan loader at run time and links no Vulkan library), taken under MIT (its files are
Apache-2.0 OR MIT), from its `LICENSE.md`:

    Copyright 2015-2023 The Khronos Group Inc.

    Files in this repository fall under one of these licenses:

    - `Apache-2.0`
    - `MIT`

    Note: With the exception of `parse_dependency.py` the files using `MIT` license
    also fall under `Apache-2.0`. Example:

    ```
    SPDX-License-Identifier: Apache-2.0 OR MIT
    ```

    Full license text of these licenses is available at:

      * Apache-2.0: https://opensource.org/licenses/Apache-2.0
      * MIT: https://opensource.org/licenses/MIT

and its `LICENSES/MIT.txt`:

    MIT License

    Copyright (c) 2015-2023 The Khronos Group Inc.

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

### FreeType (in aurora-present.dll)

`aurora-present.dll` holds FreeType 2.14.3 (https://freetype.org), compiled into it from its release source: the
renderer draws the program's letters with it.

This software is based in part on the work of the FreeType Team. Portions of this software are copyright © 2026 The
FreeType Project (https://freetype.org). All rights reserved.

FreeType is offered under the FreeType License or the GNU General Public License version 2 (or later); it is taken
here under the FreeType License (`docs/FTL.TXT`). Its `LICENSE.TXT`:

    FREETYPE LICENSES
    -----------------

    The FreeType  2 font  engine is  copyrighted work  and cannot  be used
    legally without  a software  license.  In order  to make  this project
    usable to  a vast majority of  developers, we distribute it  under two
    mutually exclusive open-source licenses.

    This means that *you* must choose  *one* of the two licenses described
    below, then obey all its terms and conditions when using FreeType 2 in
    any of your projects or products.

      - The FreeType License,  found in the file  `docs/FTL.TXT`, which is
        similar to the  original BSD license *with*  an advertising clause
        that forces  you to explicitly  cite the FreeType project  in your
        product's  documentation.  All  details are  in the  license file.
        This license is suited to products which don't use the GNU General
        Public License.

        Note that  this license  is compatible to  the GNU  General Public
        License version 3, but not version 2.

      - The   GNU   General   Public   License   version   2,   found   in
        `docs/GPLv2.TXT`  (any  later  version  can  be  used  also),  for
        programs  which  already  use  the  GPL.  Note  that  the  FTL  is
        incompatible with GPLv2 due to its advertisement clause.

    The contributed  BDF and PCF  drivers come  with a license  similar to
    that  of the  X Window  System.   It is  compatible to  the above  two
    licenses (see files `src/bdf/README`  and `src/pcf/README`).  The same
    holds   for   the   source    code   files   `src/base/fthash.c`   and
    `include/freetype/internal/fthash.h`; they were part of the BDF driver
    in earlier FreeType versions.

    The gzip  module uses the  zlib license (see  `src/gzip/zlib.h`) which
    too is compatible to the above two licenses.

    The   files   `src/autofit/ft-hb-ft.c`,   `src/autofit/ft-hb-decls.h`,
    `src/autofit/ft-hb-types.h`,     and    `src/autofit/hb-script-list.h`
    contain code taken (almost) verbatim  from the HarfBuzz library, which
    uses the 'Old MIT' license compatible to the above two licenses.

    The  MD5 checksum  support  (only used  for  debugging in  development
    builds) is in the public domain.


    --- end of LICENSE.TXT ---

The FreeType License, from its `docs/FTL.TXT`:

                        The FreeType Project LICENSE
                        ----------------------------

                                2006-Jan-27

                        Copyright 1996-2002, 2006 by
              David Turner, Robert Wilhelm, and Werner Lemberg



    Introduction
    ============

      The FreeType  Project is distributed in  several archive packages;
      some of them may contain, in addition to the FreeType font engine,
      various tools and  contributions which rely on, or  relate to, the
      FreeType Project.

      This  license applies  to all  files found  in such  packages, and
      which do not  fall under their own explicit  license.  The license
      affects  thus  the  FreeType   font  engine,  the  test  programs,
      documentation and makefiles, at the very least.

      This  license   was  inspired  by  the  BSD,   Artistic,  and  IJG
      (Independent JPEG  Group) licenses, which  all encourage inclusion
      and  use of  free  software in  commercial  and freeware  products
      alike.  As a consequence, its main points are that:

        o We don't promise that this software works. However, we will be
          interested in any kind of bug reports. (`as is' distribution)

        o You can  use this software for whatever you  want, in parts or
          full form, without having to pay us. (`royalty-free' usage)

        o You may not pretend that  you wrote this software.  If you use
          it, or  only parts of it,  in a program,  you must acknowledge
          somewhere  in  your  documentation  that  you  have  used  the
          FreeType code. (`credits')

      We  specifically  permit  and  encourage  the  inclusion  of  this
      software, with  or without modifications,  in commercial products.
      We  disclaim  all warranties  covering  The  FreeType Project  and
      assume no liability related to The FreeType Project.


      Finally,  many  people  asked  us  for  a  preferred  form  for  a
      credit/disclaimer to use in compliance with this license.  We thus
      encourage you to use the following text:

       """
        Portions of this software are copyright © <year> The FreeType
        Project (https://freetype.org).  All rights reserved.
       """

      Please replace <year> with the value from the FreeType version you
      actually use.


    Legal Terms
    ===========

    0. Definitions
    --------------

      Throughout this license,  the terms `package', `FreeType Project',
      and  `FreeType  archive' refer  to  the  set  of files  originally
      distributed  by the  authors  (David Turner,  Robert Wilhelm,  and
      Werner Lemberg) as the `FreeType Project', be they named as alpha,
      beta or final release.

      `You' refers to  the licensee, or person using  the project, where
      `using' is a generic term including compiling the project's source
      code as  well as linking it  to form a  `program' or `executable'.
      This  program is  referred to  as  `a program  using the  FreeType
      engine'.

      This  license applies  to all  files distributed  in  the original
      FreeType  Project,   including  all  source   code,  binaries  and
      documentation,  unless  otherwise  stated   in  the  file  in  its
      original, unmodified form as  distributed in the original archive.
      If you are  unsure whether or not a particular  file is covered by
      this license, you must contact us to verify this.

      The FreeType  Project is copyright (C) 1996-2000  by David Turner,
      Robert Wilhelm, and Werner Lemberg.  All rights reserved except as
      specified below.

    1. No Warranty
    --------------

      THE FREETYPE PROJECT  IS PROVIDED `AS IS' WITHOUT  WARRANTY OF ANY
      KIND, EITHER  EXPRESS OR IMPLIED,  INCLUDING, BUT NOT  LIMITED TO,
      WARRANTIES  OF  MERCHANTABILITY   AND  FITNESS  FOR  A  PARTICULAR
      PURPOSE.  IN NO EVENT WILL ANY OF THE AUTHORS OR COPYRIGHT HOLDERS
      BE LIABLE  FOR ANY DAMAGES CAUSED  BY THE USE OR  THE INABILITY TO
      USE, OF THE FREETYPE PROJECT.

    2. Redistribution
    -----------------

      This  license  grants  a  worldwide, royalty-free,  perpetual  and
      irrevocable right  and license to use,  execute, perform, compile,
      display,  copy,   create  derivative  works   of,  distribute  and
      sublicense the  FreeType Project (in  both source and  object code
      forms)  and  derivative works  thereof  for  any  purpose; and  to
      authorize others  to exercise  some or all  of the  rights granted
      herein, subject to the following conditions:

        o Redistribution of  source code  must retain this  license file
          (`FTL.TXT') unaltered; any  additions, deletions or changes to
          the original  files must be clearly  indicated in accompanying
          documentation.   The  copyright   notices  of  the  unaltered,
          original  files must  be  preserved in  all  copies of  source
          files.

        o Redistribution in binary form must provide a  disclaimer  that
          states  that  the software is based in part of the work of the
          FreeType Team,  in  the  distribution  documentation.  We also
          encourage you to put an URL to the FreeType web page  in  your
          documentation, though this isn't mandatory.

      These conditions  apply to any  software derived from or  based on
      the FreeType Project,  not just the unmodified files.   If you use
      our work, you  must acknowledge us.  However, no  fee need be paid
      to us.

    3. Advertising
    --------------

      Neither the  FreeType authors and  contributors nor you  shall use
      the name of the  other for commercial, advertising, or promotional
      purposes without specific prior written permission.

      We suggest,  but do not require, that  you use one or  more of the
      following phrases to refer  to this software in your documentation
      or advertising  materials: `FreeType Project',  `FreeType Engine',
      `FreeType library', or `FreeType Distribution'.

      As  you have  not signed  this license,  you are  not  required to
      accept  it.   However,  as  the FreeType  Project  is  copyrighted
      material, only  this license, or  another one contracted  with the
      authors, grants you  the right to use, distribute,  and modify it.
      Therefore,  by  using,  distributing,  or modifying  the  FreeType
      Project, you indicate that you understand and accept all the terms
      of this license.

    4. Contacts
    -----------

      There are two mailing lists related to FreeType:

        o freetype@nongnu.org

          Discusses general use and applications of FreeType, as well as
          future and  wanted additions to the  library and distribution.
          If  you are looking  for support,  start in  this list  if you
          haven't found anything to help you in the documentation.

        o freetype-devel@nongnu.org

          Discusses bugs,  as well  as engine internals,  design issues,
          specific licenses, porting, etc.

      Our home page can be found at

        https://freetype.org


    --- end of FTL.TXT ---

The build compiles FreeType's BDF and PCF drivers and its hash functions (`src/base/fthash.c`, under the notice of
the BDF driver's portions below, years 2001-2015), from `src/bdf/README`:

    Copyright (C) 2001-2002 by Francesco Zappa Nardelli

    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the
    "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be
    included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
    IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
    TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
    SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

    *** Portions of the driver (that is, bdflib.c and bdf.h):

    Copyright 2000 Computing Research Labs, New Mexico State University
    Copyright 2001-2002, 2011 Francesco Zappa Nardelli

    Permission is hereby granted, free of charge, to any person obtaining a
    copy of this software and associated documentation files (the "Software"),
    to deal in the Software without restriction, including without limitation
    the rights to use, copy, modify, merge, publish, distribute, sublicense,
    and/or sell copies of the Software, and to permit persons to whom the
    Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in
    all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
    THE COMPUTING RESEARCH LAB OR NEW MEXICO STATE UNIVERSITY BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT
    OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR
    THE USE OR OTHER DEALINGS IN THE SOFTWARE.

and `src/pcf/README`:

    Copyright (C) 2000 by Francesco Zappa Nardelli

    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the
    "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be
    included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
    IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
    TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
    SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

FreeType's HarfBuzz parts are switched off in this build (`FT_DISABLE_HARFBUZZ`); its gzip module is under the zlib
licence, as its `LICENSE.TXT` above says.

### SDL3.dll: SDL

SDL 3.4.20 (Simple DirectMedia Layer, https://github.com/libsdl-org/SDL), built for Piconet from its release-3.4.20
source (commit f00dc919), zlib licence, from its `LICENSE.txt`:

    Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

    This software is provided 'as-is', without any express or implied
    warranty.  In no event will the authors be held liable for any damages
    arising from the use of this software.

    Permission is granted to anyone to use this software for any purpose,
    including commercial applications, and to alter it and redistribute it
    freely, subject to the following restrictions:

    1. The origin of this software must not be misrepresented; you must not
       claim that you wrote the original software. If you use this software
       in a product, an acknowledgment in the product documentation would be
       appreciated but is not required.
    2. Altered source versions must be plainly marked as such, and must not be
       misrepresented as being the original software.
    3. This notice may not be removed or altered from any source distribution.

SDL's source holds these parts with their own licences, compiled into it:

**HIDAPI** (SDL's `src/hidapi`), from its `LICENSE.txt`:

    HIDAPI can be used under one of three licenses.

    1. The GNU General Public License, version 3.0, in LICENSE-gpl3.txt
    2. A BSD-Style License, in LICENSE-bsd.txt.
    3. The more liberal original HIDAPI license. LICENSE-orig.txt

    The license chosen is at the discretion of the user of HIDAPI. For example:
    1. An author of GPL software would likely use HIDAPI under the terms of the
    GPL.

    2. An author of commercial closed-source software would likely use HIDAPI
    under the terms of the BSD-style license or the original HIDAPI license.

It is taken here under the BSD-style licence, from its `LICENSE-bsd.txt`:

    Copyright (c) 2010, Alan Ott, Signal 11 Software
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

        * Redistributions of source code must retain the above copyright notice,
          this list of conditions and the following disclaimer.
        * Redistributions in binary form must reproduce the above copyright
          notice, this list of conditions and the following disclaimer in the
          documentation and/or other materials provided with the distribution.
        * Neither the name of Signal 11 Software nor the names of its
          contributors may be used to endorse or promote products derived from
          this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
    AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
    ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
    LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
    CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGE.

**yuv2rgb** (SDL's `src/video/yuv2rgb`), from its `LICENSE`:

    Copyright (c) 2016, Adrien Descamps
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

    * Neither the name of yuv2rgb nor the names of its
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
    AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
    FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
    CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
    OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### libusb (in SDL3.dll)

`SDL3.dll` holds libusb 1.0.29 (https://libusb.info/), compiled into it from the copy in Dolphin's source
(`Externals/libusb`): SDL reads the GameCube adapter through it. libusb is under the GNU Lesser General Public
License, version 2.1 or (at your option) any later version, as its sources say. Only `SDL3.dll` holds libusb: the
program itself links none of it and loads `SDL3.dll` as a separate library, which a user may replace with one built
from SDL's and libusb's sources (SDL 3.4.20, commit f00dc919, https://github.com/libsdl-org/SDL; libusb 1.0.29,
https://github.com/libusb/libusb/releases/tag/v1.0.29). Read plainly, the LGPL's section 6 asks that whoever
distributes `SDL3.dll` also gives libusb's source (and what is needed to build `SDL3.dll` again with a changed libusb),
or a written offer of it. Its copyright lines, from its
`AUTHORS`:

    Copyright © 2001 Johannes Erdfelt <johannes@erdfelt.com>
    Copyright © 2007-2009 Daniel Drake <dsd@gentoo.org>
    Copyright © 2010-2012 Peter Stuge <peter@stuge.se>
    Copyright © 2008-2016 Nathan Hjelm <hjelmn@users.sourceforge.net>
    Copyright © 2009-2013 Pete Batard <pete@akeo.ie>
    Copyright © 2009-2013 Ludovic Rousseau <ludovic.rousseau@gmail.com>
    Copyright © 2010-2012 Michael Plante <michael.plante@gmail.com>
    Copyright © 2011-2013 Hans de Goede <hdegoede@redhat.com>
    Copyright © 2012-2013 Martin Pieuchot <mpi@openbsd.org>
    Copyright © 2012-2013 Toby Gray <toby.gray@realvnc.com>
    Copyright © 2013-2018 Chris Dickens <christopher.a.dickens@gmail.com>

The licence, from its `COPYING`:

                      GNU LESSER GENERAL PUBLIC LICENSE
                           Version 2.1, February 1999

     Copyright (C) 1991, 1999 Free Software Foundation, Inc.
     51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
     Everyone is permitted to copy and distribute verbatim copies
     of this license document, but changing it is not allowed.

    [This is the first released version of the Lesser GPL.  It also counts
     as the successor of the GNU Library Public License, version 2, hence
     the version number 2.1.]

                                Preamble

      The licenses for most software are designed to take away your
    freedom to share and change it.  By contrast, the GNU General Public
    Licenses are intended to guarantee your freedom to share and change
    free software--to make sure the software is free for all its users.

      This license, the Lesser General Public License, applies to some
    specially designated software packages--typically libraries--of the
    Free Software Foundation and other authors who decide to use it.  You
    can use it too, but we suggest you first think carefully about whether
    this license or the ordinary General Public License is the better
    strategy to use in any particular case, based on the explanations below.

      When we speak of free software, we are referring to freedom of use,
    not price.  Our General Public Licenses are designed to make sure that
    you have the freedom to distribute copies of free software (and charge
    for this service if you wish); that you receive source code or can get
    it if you want it; that you can change the software and use pieces of
    it in new free programs; and that you are informed that you can do
    these things.

      To protect your rights, we need to make restrictions that forbid
    distributors to deny you these rights or to ask you to surrender these
    rights.  These restrictions translate to certain responsibilities for
    you if you distribute copies of the library or if you modify it.

      For example, if you distribute copies of the library, whether gratis
    or for a fee, you must give the recipients all the rights that we gave
    you.  You must make sure that they, too, receive or can get the source
    code.  If you link other code with the library, you must provide
    complete object files to the recipients, so that they can relink them
    with the library after making changes to the library and recompiling
    it.  And you must show them these terms so they know their rights.

      We protect your rights with a two-step method: (1) we copyright the
    library, and (2) we offer you this license, which gives you legal
    permission to copy, distribute and/or modify the library.

      To protect each distributor, we want to make it very clear that
    there is no warranty for the free library.  Also, if the library is
    modified by someone else and passed on, the recipients should know
    that what they have is not the original version, so that the original
    author's reputation will not be affected by problems that might be
    introduced by others.

      Finally, software patents pose a constant threat to the existence of
    any free program.  We wish to make sure that a company cannot
    effectively restrict the users of a free program by obtaining a
    restrictive license from a patent holder.  Therefore, we insist that
    any patent license obtained for a version of the library must be
    consistent with the full freedom of use specified in this license.

      Most GNU software, including some libraries, is covered by the
    ordinary GNU General Public License.  This license, the GNU Lesser
    General Public License, applies to certain designated libraries, and
    is quite different from the ordinary General Public License.  We use
    this license for certain libraries in order to permit linking those
    libraries into non-free programs.

      When a program is linked with a library, whether statically or using
    a shared library, the combination of the two is legally speaking a
    combined work, a derivative of the original library.  The ordinary
    General Public License therefore permits such linking only if the
    entire combination fits its criteria of freedom.  The Lesser General
    Public License permits more lax criteria for linking other code with
    the library.

      We call this license the "Lesser" General Public License because it
    does Less to protect the user's freedom than the ordinary General
    Public License.  It also provides other free software developers Less
    of an advantage over competing non-free programs.  These disadvantages
    are the reason we use the ordinary General Public License for many
    libraries.  However, the Lesser license provides advantages in certain
    special circumstances.

      For example, on rare occasions, there may be a special need to
    encourage the widest possible use of a certain library, so that it becomes
    a de-facto standard.  To achieve this, non-free programs must be
    allowed to use the library.  A more frequent case is that a free
    library does the same job as widely used non-free libraries.  In this
    case, there is little to gain by limiting the free library to free
    software only, so we use the Lesser General Public License.

      In other cases, permission to use a particular library in non-free
    programs enables a greater number of people to use a large body of
    free software.  For example, permission to use the GNU C Library in
    non-free programs enables many more people to use the whole GNU
    operating system, as well as its variant, the GNU/Linux operating
    system.

      Although the Lesser General Public License is Less protective of the
    users' freedom, it does ensure that the user of a program that is
    linked with the Library has the freedom and the wherewithal to run
    that program using a modified version of the Library.

      The precise terms and conditions for copying, distribution and
    modification follow.  Pay close attention to the difference between a
    "work based on the library" and a "work that uses the library".  The
    former contains code derived from the library, whereas the latter must
    be combined with the library in order to run.

                      GNU LESSER GENERAL PUBLIC LICENSE
       TERMS AND CONDITIONS FOR COPYING, DISTRIBUTION AND MODIFICATION

      0. This License Agreement applies to any software library or other
    program which contains a notice placed by the copyright holder or
    other authorized party saying it may be distributed under the terms of
    this Lesser General Public License (also called "this License").
    Each licensee is addressed as "you".

      A "library" means a collection of software functions and/or data
    prepared so as to be conveniently linked with application programs
    (which use some of those functions and data) to form executables.

      The "Library", below, refers to any such software library or work
    which has been distributed under these terms.  A "work based on the
    Library" means either the Library or any derivative work under
    copyright law: that is to say, a work containing the Library or a
    portion of it, either verbatim or with modifications and/or translated
    straightforwardly into another language.  (Hereinafter, translation is
    included without limitation in the term "modification".)

      "Source code" for a work means the preferred form of the work for
    making modifications to it.  For a library, complete source code means
    all the source code for all modules it contains, plus any associated
    interface definition files, plus the scripts used to control compilation
    and installation of the library.

      Activities other than copying, distribution and modification are not
    covered by this License; they are outside its scope.  The act of
    running a program using the Library is not restricted, and output from
    such a program is covered only if its contents constitute a work based
    on the Library (independent of the use of the Library in a tool for
    writing it).  Whether that is true depends on what the Library does
    and what the program that uses the Library does.

      1. You may copy and distribute verbatim copies of the Library's
    complete source code as you receive it, in any medium, provided that
    you conspicuously and appropriately publish on each copy an
    appropriate copyright notice and disclaimer of warranty; keep intact
    all the notices that refer to this License and to the absence of any
    warranty; and distribute a copy of this License along with the
    Library.

      You may charge a fee for the physical act of transferring a copy,
    and you may at your option offer warranty protection in exchange for a
    fee.

      2. You may modify your copy or copies of the Library or any portion
    of it, thus forming a work based on the Library, and copy and
    distribute such modifications or work under the terms of Section 1
    above, provided that you also meet all of these conditions:

        a) The modified work must itself be a software library.

        b) You must cause the files modified to carry prominent notices
        stating that you changed the files and the date of any change.

        c) You must cause the whole of the work to be licensed at no
        charge to all third parties under the terms of this License.

        d) If a facility in the modified Library refers to a function or a
        table of data to be supplied by an application program that uses
        the facility, other than as an argument passed when the facility
        is invoked, then you must make a good faith effort to ensure that,
        in the event an application does not supply such function or
        table, the facility still operates, and performs whatever part of
        its purpose remains meaningful.

        (For example, a function in a library to compute square roots has
        a purpose that is entirely well-defined independent of the
        application.  Therefore, Subsection 2d requires that any
        application-supplied function or table used by this function must
        be optional: if the application does not supply it, the square
        root function must still compute square roots.)

    These requirements apply to the modified work as a whole.  If
    identifiable sections of that work are not derived from the Library,
    and can be reasonably considered independent and separate works in
    themselves, then this License, and its terms, do not apply to those
    sections when you distribute them as separate works.  But when you
    distribute the same sections as part of a whole which is a work based
    on the Library, the distribution of the whole must be on the terms of
    this License, whose permissions for other licensees extend to the
    entire whole, and thus to each and every part regardless of who wrote
    it.

    Thus, it is not the intent of this section to claim rights or contest
    your rights to work written entirely by you; rather, the intent is to
    exercise the right to control the distribution of derivative or
    collective works based on the Library.

    In addition, mere aggregation of another work not based on the Library
    with the Library (or with a work based on the Library) on a volume of
    a storage or distribution medium does not bring the other work under
    the scope of this License.

      3. You may opt to apply the terms of the ordinary GNU General Public
    License instead of this License to a given copy of the Library.  To do
    this, you must alter all the notices that refer to this License, so
    that they refer to the ordinary GNU General Public License, version 2,
    instead of to this License.  (If a newer version than version 2 of the
    ordinary GNU General Public License has appeared, then you can specify
    that version instead if you wish.)  Do not make any other change in
    these notices.

      Once this change is made in a given copy, it is irreversible for
    that copy, so the ordinary GNU General Public License applies to all
    subsequent copies and derivative works made from that copy.

      This option is useful when you wish to copy part of the code of
    the Library into a program that is not a library.

      4. You may copy and distribute the Library (or a portion or
    derivative of it, under Section 2) in object code or executable form
    under the terms of Sections 1 and 2 above provided that you accompany
    it with the complete corresponding machine-readable source code, which
    must be distributed under the terms of Sections 1 and 2 above on a
    medium customarily used for software interchange.

      If distribution of object code is made by offering access to copy
    from a designated place, then offering equivalent access to copy the
    source code from the same place satisfies the requirement to
    distribute the source code, even though third parties are not
    compelled to copy the source along with the object code.

      5. A program that contains no derivative of any portion of the
    Library, but is designed to work with the Library by being compiled or
    linked with it, is called a "work that uses the Library".  Such a
    work, in isolation, is not a derivative work of the Library, and
    therefore falls outside the scope of this License.

      However, linking a "work that uses the Library" with the Library
    creates an executable that is a derivative of the Library (because it
    contains portions of the Library), rather than a "work that uses the
    library".  The executable is therefore covered by this License.
    Section 6 states terms for distribution of such executables.

      When a "work that uses the Library" uses material from a header file
    that is part of the Library, the object code for the work may be a
    derivative work of the Library even though the source code is not.
    Whether this is true is especially significant if the work can be
    linked without the Library, or if the work is itself a library.  The
    threshold for this to be true is not precisely defined by law.

      If such an object file uses only numerical parameters, data
    structure layouts and accessors, and small macros and small inline
    functions (ten lines or less in length), then the use of the object
    file is unrestricted, regardless of whether it is legally a derivative
    work.  (Executables containing this object code plus portions of the
    Library will still fall under Section 6.)

      Otherwise, if the work is a derivative of the Library, you may
    distribute the object code for the work under the terms of Section 6.
    Any executables containing that work also fall under Section 6,
    whether or not they are linked directly with the Library itself.

      6. As an exception to the Sections above, you may also combine or
    link a "work that uses the Library" with the Library to produce a
    work containing portions of the Library, and distribute that work
    under terms of your choice, provided that the terms permit
    modification of the work for the customer's own use and reverse
    engineering for debugging such modifications.

      You must give prominent notice with each copy of the work that the
    Library is used in it and that the Library and its use are covered by
    this License.  You must supply a copy of this License.  If the work
    during execution displays copyright notices, you must include the
    copyright notice for the Library among them, as well as a reference
    directing the user to the copy of this License.  Also, you must do one
    of these things:

        a) Accompany the work with the complete corresponding
        machine-readable source code for the Library including whatever
        changes were used in the work (which must be distributed under
        Sections 1 and 2 above); and, if the work is an executable linked
        with the Library, with the complete machine-readable "work that
        uses the Library", as object code and/or source code, so that the
        user can modify the Library and then relink to produce a modified
        executable containing the modified Library.  (It is understood
        that the user who changes the contents of definitions files in the
        Library will not necessarily be able to recompile the application
        to use the modified definitions.)

        b) Use a suitable shared library mechanism for linking with the
        Library.  A suitable mechanism is one that (1) uses at run time a
        copy of the library already present on the user's computer system,
        rather than copying library functions into the executable, and (2)
        will operate properly with a modified version of the library, if
        the user installs one, as long as the modified version is
        interface-compatible with the version that the work was made with.

        c) Accompany the work with a written offer, valid for at
        least three years, to give the same user the materials
        specified in Subsection 6a, above, for a charge no more
        than the cost of performing this distribution.

        d) If distribution of the work is made by offering access to copy
        from a designated place, offer equivalent access to copy the above
        specified materials from the same place.

        e) Verify that the user has already received a copy of these
        materials or that you have already sent this user a copy.

      For an executable, the required form of the "work that uses the
    Library" must include any data and utility programs needed for
    reproducing the executable from it.  However, as a special exception,
    the materials to be distributed need not include anything that is
    normally distributed (in either source or binary form) with the major
    components (compiler, kernel, and so on) of the operating system on
    which the executable runs, unless that component itself accompanies
    the executable.

      It may happen that this requirement contradicts the license
    restrictions of other proprietary libraries that do not normally
    accompany the operating system.  Such a contradiction means you cannot
    use both them and the Library together in an executable that you
    distribute.

      7. You may place library facilities that are a work based on the
    Library side-by-side in a single library together with other library
    facilities not covered by this License, and distribute such a combined
    library, provided that the separate distribution of the work based on
    the Library and of the other library facilities is otherwise
    permitted, and provided that you do these two things:

        a) Accompany the combined library with a copy of the same work
        based on the Library, uncombined with any other library
        facilities.  This must be distributed under the terms of the
        Sections above.

        b) Give prominent notice with the combined library of the fact
        that part of it is a work based on the Library, and explaining
        where to find the accompanying uncombined form of the same work.

      8. You may not copy, modify, sublicense, link with, or distribute
    the Library except as expressly provided under this License.  Any
    attempt otherwise to copy, modify, sublicense, link with, or
    distribute the Library is void, and will automatically terminate your
    rights under this License.  However, parties who have received copies,
    or rights, from you under this License will not have their licenses
    terminated so long as such parties remain in full compliance.

      9. You are not required to accept this License, since you have not
    signed it.  However, nothing else grants you permission to modify or
    distribute the Library or its derivative works.  These actions are
    prohibited by law if you do not accept this License.  Therefore, by
    modifying or distributing the Library (or any work based on the
    Library), you indicate your acceptance of this License to do so, and
    all its terms and conditions for copying, distributing or modifying
    the Library or works based on it.

      10. Each time you redistribute the Library (or any work based on the
    Library), the recipient automatically receives a license from the
    original licensor to copy, distribute, link with or modify the Library
    subject to these terms and conditions.  You may not impose any further
    restrictions on the recipients' exercise of the rights granted herein.
    You are not responsible for enforcing compliance by third parties with
    this License.

      11. If, as a consequence of a court judgment or allegation of patent
    infringement or for any other reason (not limited to patent issues),
    conditions are imposed on you (whether by court order, agreement or
    otherwise) that contradict the conditions of this License, they do not
    excuse you from the conditions of this License.  If you cannot
    distribute so as to satisfy simultaneously your obligations under this
    License and any other pertinent obligations, then as a consequence you
    may not distribute the Library at all.  For example, if a patent
    license would not permit royalty-free redistribution of the Library by
    all those who receive copies directly or indirectly through you, then
    the only way you could satisfy both it and this License would be to
    refrain entirely from distribution of the Library.

    If any portion of this section is held invalid or unenforceable under any
    particular circumstance, the balance of the section is intended to apply,
    and the section as a whole is intended to apply in other circumstances.

    It is not the purpose of this section to induce you to infringe any
    patents or other property right claims or to contest validity of any
    such claims; this section has the sole purpose of protecting the
    integrity of the free software distribution system which is
    implemented by public license practices.  Many people have made
    generous contributions to the wide range of software distributed
    through that system in reliance on consistent application of that
    system; it is up to the author/donor to decide if he or she is willing
    to distribute software through any other system and a licensee cannot
    impose that choice.

    This section is intended to make thoroughly clear what is believed to
    be a consequence of the rest of this License.

      12. If the distribution and/or use of the Library is restricted in
    certain countries either by patents or by copyrighted interfaces, the
    original copyright holder who places the Library under this License may add
    an explicit geographical distribution limitation excluding those countries,
    so that distribution is permitted only in or among countries not thus
    excluded.  In such case, this License incorporates the limitation as if
    written in the body of this License.

      13. The Free Software Foundation may publish revised and/or new
    versions of the Lesser General Public License from time to time.
    Such new versions will be similar in spirit to the present version,
    but may differ in detail to address new problems or concerns.

    Each version is given a distinguishing version number.  If the Library
    specifies a version number of this License which applies to it and
    "any later version", you have the option of following the terms and
    conditions either of that version or of any later version published by
    the Free Software Foundation.  If the Library does not specify a
    license version number, you may choose any version ever published by
    the Free Software Foundation.

      14. If you wish to incorporate parts of the Library into other free
    programs whose distribution conditions are incompatible with these,
    write to the author to ask for permission.  For software which is
    copyrighted by the Free Software Foundation, write to the Free
    Software Foundation; we sometimes make exceptions for this.  Our
    decision will be guided by the two goals of preserving the free status
    of all derivatives of our free software and of promoting the sharing
    and reuse of software generally.

                                NO WARRANTY

      15. BECAUSE THE LIBRARY IS LICENSED FREE OF CHARGE, THERE IS NO
    WARRANTY FOR THE LIBRARY, TO THE EXTENT PERMITTED BY APPLICABLE LAW.
    EXCEPT WHEN OTHERWISE STATED IN WRITING THE COPYRIGHT HOLDERS AND/OR
    OTHER PARTIES PROVIDE THE LIBRARY "AS IS" WITHOUT WARRANTY OF ANY
    KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
    PURPOSE.  THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE
    LIBRARY IS WITH YOU.  SHOULD THE LIBRARY PROVE DEFECTIVE, YOU ASSUME
    THE COST OF ALL NECESSARY SERVICING, REPAIR OR CORRECTION.

      16. IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN
    WRITING WILL ANY COPYRIGHT HOLDER, OR ANY OTHER PARTY WHO MAY MODIFY
    AND/OR REDISTRIBUTE THE LIBRARY AS PERMITTED ABOVE, BE LIABLE TO YOU
    FOR DAMAGES, INCLUDING ANY GENERAL, SPECIAL, INCIDENTAL OR
    CONSEQUENTIAL DAMAGES ARISING OUT OF THE USE OR INABILITY TO USE THE
    LIBRARY (INCLUDING BUT NOT LIMITED TO LOSS OF DATA OR DATA BEING
    RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR THIRD PARTIES OR A
    FAILURE OF THE LIBRARY TO OPERATE WITH ANY OTHER SOFTWARE), EVEN IF
    SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE POSSIBILITY OF SUCH
    DAMAGES.

                         END OF TERMS AND CONDITIONS

               How to Apply These Terms to Your New Libraries

      If you develop a new library, and you want it to be of the greatest
    possible use to the public, we recommend making it free software that
    everyone can redistribute and change.  You can do so by permitting
    redistribution under these terms (or, alternatively, under the terms of the
    ordinary General Public License).

      To apply these terms, attach the following notices to the library.  It is
    safest to attach them to the start of each source file to most effectively
    convey the exclusion of warranty; and each file should have at least the
    "copyright" line and a pointer to where the full notice is found.

        <one line to give the library's name and a brief idea of what it does.>
        Copyright (C) <year>  <name of author>

        This library is free software; you can redistribute it and/or
        modify it under the terms of the GNU Lesser General Public
        License as published by the Free Software Foundation; either
        version 2.1 of the License, or (at your option) any later version.

        This library is distributed in the hope that it will be useful,
        but WITHOUT ANY WARRANTY; without even the implied warranty of
        MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
        Lesser General Public License for more details.

        You should have received a copy of the GNU Lesser General Public
        License along with this library; if not, write to the Free Software
        Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA

    Also add information on how to contact you by electronic and paper mail.

    You should also get your employer (if you work as a programmer) or your
    school, if any, to sign a "copyright disclaimer" for the library, if
    necessary.  Here is a sample; alter the names:

      Yoyodyne, Inc., hereby disclaims all copyright interest in the
      library `Frob' (a library for tweaking knobs) written by James Random Hacker.

      <signature of Ty Coon>, 1 April 1990
      Ty Coon, President of Vice

    That's all there is to it!

### libpng16.dll: libpng

libpng 1.6.58 (https://libpng.sourceforge.io), from its `LICENSE`:

    COPYRIGHT NOTICE, DISCLAIMER, and LICENSE
    =========================================

    PNG Reference Library License version 2
    ---------------------------------------

     * Copyright (c) 1995-2026 The PNG Reference Library Authors.
     * Copyright (c) 2018-2026 Cosmin Truta.
     * Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson.
     * Copyright (c) 1996-1997 Andreas Dilger.
     * Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

    The software is supplied "as is", without warranty of any kind,
    express or implied, including, without limitation, the warranties
    of merchantability, fitness for a particular purpose, title, and
    non-infringement.  In no event shall the Copyright owners, or
    anyone distributing the software, be liable for any damages or
    other liability, whether in contract, tort or otherwise, arising
    from, out of, or in connection with the software, or the use or
    other dealings in the software, even if advised of the possibility
    of such damage.

    Permission is hereby granted to use, copy, modify, and distribute
    this software, or portions hereof, for any purpose, without fee,
    subject to the following restrictions:

     1. The origin of this software must not be misrepresented; you
        must not claim that you wrote the original software.  If you
        use this software in a product, an acknowledgment in the product
        documentation would be appreciated, but is not required.

     2. Altered source versions must be plainly marked as such, and must
        not be misrepresented as being the original software.

     3. This Copyright notice may not be removed or altered from any
        source or altered source distribution.


    PNG Reference Library License version 1 (for libpng 0.5 through 1.6.35)
    -----------------------------------------------------------------------

    libpng versions 1.0.7, July 1, 2000, through 1.6.35, July 15, 2018 are
    Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson, are
    derived from libpng-1.0.6, and are distributed according to the same
    disclaimer and license as libpng-1.0.6 with the following individuals
    added to the list of Contributing Authors:

        Simon-Pierre Cadieux
        Eric S. Raymond
        Mans Rullgard
        Cosmin Truta
        Gilles Vollant
        James Yu
        Mandar Sahastrabuddhe
        Google Inc.
        Vadim Barkov

    and with the following additions to the disclaimer:

        There is no warranty against interference with your enjoyment of
        the library or against infringement.  There is no warranty that our
        efforts or the library will fulfill any of your particular purposes
        or needs.  This library is provided with all faults, and the entire
        risk of satisfactory quality, performance, accuracy, and effort is
        with the user.

    Some files in the "contrib" directory and some configure-generated
    files that are distributed with libpng have other copyright owners, and
    are released under other open source licenses.

    libpng versions 0.97, January 1998, through 1.0.6, March 20, 2000, are
    Copyright (c) 1998-2000 Glenn Randers-Pehrson, are derived from
    libpng-0.96, and are distributed according to the same disclaimer and
    license as libpng-0.96, with the following individuals added to the
    list of Contributing Authors:

        Tom Lane
        Glenn Randers-Pehrson
        Willem van Schaik

    libpng versions 0.89, June 1996, through 0.96, May 1997, are
    Copyright (c) 1996-1997 Andreas Dilger, are derived from libpng-0.88,
    and are distributed according to the same disclaimer and license as
    libpng-0.88, with the following individuals added to the list of
    Contributing Authors:

        John Bowler
        Kevin Bracey
        Sam Bushell
        Magnus Holmgren
        Greg Roelofs
        Tom Tanner

    Some files in the "scripts" directory have other copyright owners,
    but are released under this license.

    libpng versions 0.5, May 1995, through 0.88, January 1996, are
    Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

    For the purposes of this copyright and license, "Contributing Authors"
    is defined as the following set of individuals:

        Andreas Dilger
        Dave Martindale
        Guy Eric Schalnat
        Paul Schmidt
        Tim Wegner

    The PNG Reference Library is supplied "AS IS".  The Contributing
    Authors and Group 42, Inc. disclaim all warranties, expressed or
    implied, including, without limitation, the warranties of
    merchantability and of fitness for any purpose.  The Contributing
    Authors and Group 42, Inc. assume no liability for direct, indirect,
    incidental, special, exemplary, or consequential damages, which may
    result from the use of the PNG Reference Library, even if advised of
    the possibility of such damage.

    Permission is hereby granted to use, copy, modify, and distribute this
    source code, or portions hereof, for any purpose, without fee, subject
    to the following restrictions:

     1. The origin of this source code must not be misrepresented.

     2. Altered versions must be plainly marked as such and must not
        be misrepresented as being the original source.

     3. This Copyright notice may not be removed or altered from any
        source or altered source distribution.

    The Contributing Authors and Group 42, Inc. specifically permit,
    without fee, and encourage the use of this source code as a component
    to supporting the PNG file format in commercial products.  If you use
    this source code in a product, acknowledgment is not required but would
    be appreciated.

### zlib1.dll: zlib-ng

zlib-ng 2.3.3 in its zlib-compatible build (https://github.com/zlib-ng/zlib-ng), zlib licence, from its `LICENSE.md`:

    (C) 1995-2024 Jean-loup Gailly and Mark Adler

    This software is provided 'as-is', without any express or implied
    warranty. In no event will the authors be held liable for any damages
    arising from the use of this software.

    Permission is granted to anyone to use this software for any purpose,
    including commercial applications, and to alter it and redistribute it
    freely, subject to the following restrictions:

    1. The origin of this software must not be misrepresented; you must not
       claim that you wrote the original software. If you use this software
       in a product, an acknowledgment in the product documentation would be
       appreciated but is not required.

    2. Altered source versions must be plainly marked as such, and must not be
       misrepresented as being the original software.

    3. This notice may not be removed or altered from any source distribution.

### The Visual C++ runtime

`MSVCP140.dll`, `MSVCP140_2.dll`, `MSVCP140_ATOMIC_WAIT.dll`, `VCRUNTIME140.dll` and `VCRUNTIME140_1.dll`, version
14.51.36247.0, are Microsoft's Visual C++ runtime, unchanged: their bytes equal those in the Visual Studio Build Tools'
redistributable folder (`VC\Redist\MSVC\14.51.36231\x64\Microsoft.VC145.CRT`). The program and the libraries
beside it also carry the start-up code and the small static libraries of Microsoft's Visual C++ that every program
built with it links (Piconet.exe `delayimp.lib`, aurora-present.dll `comsuppw.lib`). They are Microsoft's
"Distributable Code" of Visual Studio. The Build Tools' `Licenses\1033\Redist.txt` says, in full:

    Distributable Code for Microsoft Visual Studio (Includes Utilities & BuildServer Files)

    For the latest version of this Redist.txt file, please visit https://aka.ms/vs/18/redistribution.

and the runtime's own installer (`vc_redist.x64.exe` in that folder) says "The license terms for [WixBundleName] are
available from https://aka.ms/VCRedistLicense". That page, Microsoft's Redist.txt (Microsoft Learn, "Visual Studio
Redistribution", https://learn.microsoft.com/visualstudio/releases/2026/redistribution, read 2026-12-06), names
these files: subject to the License Terms of Visual Studio (Enterprise, Professional, Community and Build Tools), a
licensed user may copy and distribute with a program, unmodified, any of the files in the Visual C++ redistributable
folder (`VC\redist`); the debug runtimes (`debug_nonredist`) may not be distributed. The runtime's own licence terms
("Microsoft Visual C++ V14 Redistributable and Runtime 2026",
https://visualstudio.microsoft.com/license-terms/vs2026-ga-visualcpp-v14-redist-runtime/) could not be read as text
here; their text is not yet in this file.

### The fonts

The interface's fonts (`fonts/`) are Saira Condensed (Bold, ExtraBold, SemiBold) and Saira Semi Condensed (Medium,
Regular, SemiBold), version 0.072 (Omnibus-Type, http://www.omnibus-type.com, as the fonts' own names say), unchanged,
under the SIL Open Font License, Version 1.1, from `fonts/OFL.txt` beside them:

    Copyright 2016 The Saira Project Authors (omnibus.type@gmail.com), with reserved font name "Saira".

    This Font Software is licensed under the SIL Open Font License, Version 1.1.
    This license is copied below, and is also available with a FAQ at:
    http://scripts.sil.org/OFL


    -----------------------------------------------------------
    SIL OPEN FONT LICENSE Version 1.1 - 26 February 2007
    -----------------------------------------------------------

    PREAMBLE
    The goals of the Open Font License (OFL) are to stimulate worldwide
    development of collaborative font projects, to support the font creation
    efforts of academic and linguistic communities, and to provide a free and
    open framework in which fonts may be shared and improved in partnership
    with others.

    The OFL allows the licensed fonts to be used, studied, modified and
    redistributed freely as long as they are not sold by themselves. The
    fonts, including any derivative works, can be bundled, embedded,
    redistributed and/or sold with any software provided that any reserved
    names are not used by derivative works. The fonts and derivatives,
    however, cannot be released under any other type of license. The
    requirement for fonts to remain under this license does not apply
    to any document created using the fonts or their derivatives.

    DEFINITIONS
    "Font Software" refers to the set of files released by the Copyright
    Holder(s) under this license and clearly marked as such. This may
    include source files, build scripts and documentation.

    "Reserved Font Name" refers to any names specified as such after the
    copyright statement(s).

    "Original Version" refers to the collection of Font Software components as
    distributed by the Copyright Holder(s).

    "Modified Version" refers to any derivative made by adding to, deleting,
    or substituting -- in part or in whole -- any of the components of the
    Original Version, by changing formats or by porting the Font Software to a
    new environment.

    "Author" refers to any designer, engineer, programmer, technical
    writer or other person who contributed to the Font Software.

    PERMISSION & CONDITIONS
    Permission is hereby granted, free of charge, to any person obtaining
    a copy of the Font Software, to use, study, copy, merge, embed, modify,
    redistribute, and sell modified and unmodified copies of the Font
    Software, subject to the following conditions:

    1) Neither the Font Software nor any of its individual components,
    in Original or Modified Versions, may be sold by itself.

    2) Original or Modified Versions of the Font Software may be bundled,
    redistributed and/or sold with any software, provided that each copy
    contains the above copyright notice and this license. These can be
    included either as stand-alone text files, human-readable headers or
    in the appropriate machine-readable metadata fields within text or
    binary files as long as those fields can be easily viewed by the user.

    3) No Modified Version of the Font Software may use the Reserved Font
    Name(s) unless explicit written permission is granted by the corresponding
    Copyright Holder. This restriction only applies to the primary font name as
    presented to the users.

    4) The name(s) of the Copyright Holder(s) or the Author(s) of the Font
    Software shall not be used to promote, endorse or advertise any
    Modified Version, except to acknowledge the contribution(s) of the
    Copyright Holder(s) and the Author(s) or with their explicit written
    permission.

    5) The Font Software, modified or unmodified, in part or in whole,
    must be distributed entirely under this license, and must not be
    distributed under any other license. The requirement for fonts to
    remain under this license does not apply to any document created
    using the Font Software.

    TERMINATION
    This license becomes null and void if any of the above conditions are
    not met.

    DISCLAIMER
    THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT
    OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL THE
    COPYRIGHT HOLDER BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
    INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL
    DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
    FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM
    OTHER DEALINGS IN THE FONT SOFTWARE.

### Apache License 2.0

The text that Abseil and the parts of the crate ring that came from BoringSSL and
fiat-crypto (all above), the SADIE II responses (section SADIE II) and Embree (section Embree) are offered under, from
Abseil's `LICENSE`:

                                     Apache License
                               Version 2.0, January 2004
                            https://www.apache.org/licenses/

       TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

       1. Definitions.

          "License" shall mean the terms and conditions for use, reproduction,
          and distribution as defined by Sections 1 through 9 of this document.

          "Licensor" shall mean the copyright owner or entity authorized by
          the copyright owner that is granting the License.

          "Legal Entity" shall mean the union of the acting entity and all
          other entities that control, are controlled by, or are under common
          control with that entity. For the purposes of this definition,
          "control" means (i) the power, direct or indirect, to cause the
          direction or management of such entity, whether by contract or
          otherwise, or (ii) ownership of fifty percent (50%) or more of the
          outstanding shares, or (iii) beneficial ownership of such entity.

          "You" (or "Your") shall mean an individual or Legal Entity
          exercising permissions granted by this License.

          "Source" form shall mean the preferred form for making modifications,
          including but not limited to software source code, documentation
          source, and configuration files.

          "Object" form shall mean any form resulting from mechanical
          transformation or translation of a Source form, including but
          not limited to compiled object code, generated documentation,
          and conversions to other media types.

          "Work" shall mean the work of authorship, whether in Source or
          Object form, made available under the License, as indicated by a
          copyright notice that is included in or attached to the work
          (an example is provided in the Appendix below).

          "Derivative Works" shall mean any work, whether in Source or Object
          form, that is based on (or derived from) the Work and for which the
          editorial revisions, annotations, elaborations, or other modifications
          represent, as a whole, an original work of authorship. For the purposes
          of this License, Derivative Works shall not include works that remain
          separable from, or merely link (or bind by name) to the interfaces of,
          the Work and Derivative Works thereof.

          "Contribution" shall mean any work of authorship, including
          the original version of the Work and any modifications or additions
          to that Work or Derivative Works thereof, that is intentionally
          submitted to Licensor for inclusion in the Work by the copyright owner
          or by an individual or Legal Entity authorized to submit on behalf of
          the copyright owner. For the purposes of this definition, "submitted"
          means any form of electronic, verbal, or written communication sent
          to the Licensor or its representatives, including but not limited to
          communication on electronic mailing lists, source code control systems,
          and issue tracking systems that are managed by, or on behalf of, the
          Licensor for the purpose of discussing and improving the Work, but
          excluding communication that is conspicuously marked or otherwise
          designated in writing by the copyright owner as "Not a Contribution."

          "Contributor" shall mean Licensor and any individual or Legal Entity
          on behalf of whom a Contribution has been received by Licensor and
          subsequently incorporated within the Work.

       2. Grant of Copyright License. Subject to the terms and conditions of
          this License, each Contributor hereby grants to You a perpetual,
          worldwide, non-exclusive, no-charge, royalty-free, irrevocable
          copyright license to reproduce, prepare Derivative Works of,
          publicly display, publicly perform, sublicense, and distribute the
          Work and such Derivative Works in Source or Object form.

       3. Grant of Patent License. Subject to the terms and conditions of
          this License, each Contributor hereby grants to You a perpetual,
          worldwide, non-exclusive, no-charge, royalty-free, irrevocable
          (except as stated in this section) patent license to make, have made,
          use, offer to sell, sell, import, and otherwise transfer the Work,
          where such license applies only to those patent claims licensable
          by such Contributor that are necessarily infringed by their
          Contribution(s) alone or by combination of their Contribution(s)
          with the Work to which such Contribution(s) was submitted. If You
          institute patent litigation against any entity (including a
          cross-claim or counterclaim in a lawsuit) alleging that the Work
          or a Contribution incorporated within the Work constitutes direct
          or contributory patent infringement, then any patent licenses
          granted to You under this License for that Work shall terminate
          as of the date such litigation is filed.

       4. Redistribution. You may reproduce and distribute copies of the
          Work or Derivative Works thereof in any medium, with or without
          modifications, and in Source or Object form, provided that You
          meet the following conditions:

          (a) You must give any other recipients of the Work or
              Derivative Works a copy of this License; and

          (b) You must cause any modified files to carry prominent notices
              stating that You changed the files; and

          (c) You must retain, in the Source form of any Derivative Works
              that You distribute, all copyright, patent, trademark, and
              attribution notices from the Source form of the Work,
              excluding those notices that do not pertain to any part of
              the Derivative Works; and

          (d) If the Work includes a "NOTICE" text file as part of its
              distribution, then any Derivative Works that You distribute must
              include a readable copy of the attribution notices contained
              within such NOTICE file, excluding those notices that do not
              pertain to any part of the Derivative Works, in at least one
              of the following places: within a NOTICE text file distributed
              as part of the Derivative Works; within the Source form or
              documentation, if provided along with the Derivative Works; or,
              within a display generated by the Derivative Works, if and
              wherever such third-party notices normally appear. The contents
              of the NOTICE file are for informational purposes only and
              do not modify the License. You may add Your own attribution
              notices within Derivative Works that You distribute, alongside
              or as an addendum to the NOTICE text from the Work, provided
              that such additional attribution notices cannot be construed
              as modifying the License.

          You may add Your own copyright statement to Your modifications and
          may provide additional or different license terms and conditions
          for use, reproduction, or distribution of Your modifications, or
          for any such Derivative Works as a whole, provided Your use,
          reproduction, and distribution of the Work otherwise complies with
          the conditions stated in this License.

       5. Submission of Contributions. Unless You explicitly state otherwise,
          any Contribution intentionally submitted for inclusion in the Work
          by You to the Licensor shall be under the terms and conditions of
          this License, without any additional terms or conditions.
          Notwithstanding the above, nothing herein shall supersede or modify
          the terms of any separate license agreement you may have executed
          with Licensor regarding such Contributions.

       6. Trademarks. This License does not grant permission to use the trade
          names, trademarks, service marks, or product names of the Licensor,
          except as required for reasonable and customary use in describing the
          origin of the Work and reproducing the content of the NOTICE file.

       7. Disclaimer of Warranty. Unless required by applicable law or
          agreed to in writing, Licensor provides the Work (and each
          Contributor provides its Contributions) on an "AS IS" BASIS,
          WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
          implied, including, without limitation, any warranties or conditions
          of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
          PARTICULAR PURPOSE. You are solely responsible for determining the
          appropriateness of using or redistributing the Work and assume any
          risks associated with Your exercise of permissions under this License.

       8. Limitation of Liability. In no event and under no legal theory,
          whether in tort (including negligence), contract, or otherwise,
          unless required by applicable law (such as deliberate and grossly
          negligent acts) or agreed to in writing, shall any Contributor be
          liable to You for damages, including any direct, indirect, special,
          incidental, or consequential damages of any character arising as a
          result of this License or out of the use or inability to use the
          Work (including but not limited to damages for loss of goodwill,
          work stoppage, computer failure or malfunction, or any and all
          other commercial damages or losses), even if such Contributor
          has been advised of the possibility of such damages.

       9. Accepting Warranty or Additional Liability. While redistributing
          the Work or Derivative Works thereof, You may choose to offer,
          and charge a fee for, acceptance of support, warranty, indemnity,
          or other liability obligations and/or rights consistent with this
          License. However, in accepting such obligations, You may act only
          on Your own behalf and on Your sole responsibility, not on behalf
          of any other Contributor, and only if You agree to indemnify,
          defend, and hold each Contributor harmless for any liability
          incurred by, or claims asserted against, such Contributor by reason
          of your accepting any such warranty or additional liability.

       END OF TERMS AND CONDITIONS

       APPENDIX: How to apply the Apache License to your work.

          To apply the Apache License to your work, attach the following
          boilerplate notice, with the fields enclosed by brackets "[]"
          replaced with your own identifying information. (Don't include
          the brackets!)  The text should be enclosed in the appropriate
          comment syntax for the file format. We also recommend that a
          file or class name and description of purpose be included on the
          same "printed page" as the copyright notice for easier
          identification within third-party archives.

       Copyright [yyyy] [name of copyright owner]

       Licensed under the Apache License, Version 2.0 (the "License");
       you may not use this file except in compliance with the License.
       You may obtain a copy of the License at

           https://www.apache.org/licenses/LICENSE-2.0

       Unless required by applicable law or agreed to in writing, software
       distributed under the License is distributed on an "AS IS" BASIS,
       WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
       See the License for the specific language governing permissions and
       limitations under the License.
