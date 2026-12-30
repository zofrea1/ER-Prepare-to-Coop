# Notices

## Prepare to Co-op for Elden Ring

Copyright (C) 2026 zofrea1

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
more details. You should have received a copy of the GNU General Public License along with this program (the
file `LICENSE.txt`). If not, see <https://www.gnu.org/licenses/>.

### Additional permission under GNU GPL version 3 section 7

If you modify this Program, or any covered work, by linking or combining it with Elden Ring (or a modified version
of the game) or any of the libraries and components it loads (including the Steamworks API, Direct3D 12, DXGI and
the DirectX libraries, the Epic Online Services SDK, Wwise and Bink Video), containing parts covered by the terms of
their respective licenses, the licensors of this Program grant you additional permission to convey the resulting work.
The Corresponding Source of such a combination need not include the source code of those works.

## Included works under other terms

All of them are built into `er_prepare_to_coop.dll`. Their license files are in the download.

- **FPS Unlock for Dark Souls 1** (the `fps-unlock` submodule; its settings page, log, translation and overlay
  files): MIT License, Copyright (c) 2026 zofrea1. See `FPS-Unlock-LICENSE.txt` (in the source,
  `third_party/fps-unlock/LICENSE`). Its files remain available under the MIT License on their own.
- **dearxan** 0.5.8 (its release library, `dearxan.lib`, fetched and SHA-256 checked by
  `tools/fetch_dearxan.ps1`; its header is `third_party/dearxan/include/dearxan.h`): MIT License or Apache
  License 2.0, at your option, Copyright (c) 2025 William Tremblay (tremwil). See `dearxan-LICENSE-MIT.txt` and
  `dearxan-LICENSE-APACHE.txt` (in the source, in `third_party/dearxan`). The library also holds the compiled
  code of the Rust crates dearxan uses and of the Rust standard library, under the MIT License, BSD-2-Clause
  (atomic-wait) and, for the standard library's compiler_builtins, MIT AND Apache-2.0 WITH LLVM-exception; their
  list and notices are in `dearxan-THIRD-PARTY.txt`.
- **SafetyHook** 0.7.0 (`third_party/safetyhook`, the amalgamated `safetyhook.hpp`/`safetyhook.cpp` of commit
  19223663, unmodified): Boost Software License 1.0 (the license file names no copyright holder; the project is
  cursey's). See `SafetyHook-LICENSE.txt`.
- **Zydis** 4.1.0 with **Zycore** (`third_party/zydis`, the official amalgamated `Zydis.c`/`Zydis.h` of commit
  569320ad, unmodified): MIT License, Copyright (c) 2014-2024 Florian Bernd, Joel Höner (Zycore: 2018-2024). See
  `Zydis-LICENSE.txt` and `Zycore-LICENSE.txt`.
Elden Ring is a trademark of Bandai Namco Entertainment Inc. This mod is not affiliated with or endorsed by
Bandai Namco Entertainment or FromSoftware.

## Credits

Prepare to Co-op is inspired by Yui's co-op mods. No code of those mods is used.

The frame rate page follows uberhalit's *Elden Ring FPS Unlocker and More* (MIT License): that tool's source showed
where the game keeps its frame time, its fullscreen refresh rate, its camera's field of view and its speed. The code is
our own.
