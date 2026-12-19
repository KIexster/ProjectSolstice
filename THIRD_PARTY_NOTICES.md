# Third-party notices

Project Solstice is distributed under GPL-3.0-only. It is built on the following projects.

## Project Sunrise

Source: https://github.com/stanuwu/Sunrise (base commit `ec2df8bd`, version 0.6.0).
License: GPL-3.0. Copyright: stan (stanuwu) and the Sunrise contributors. The full git history is
kept in this repository. The original README with its credits is in `docs/upstream/SUNRISE_README.md`.

## Project Dawn

Source: https://github.com/isinternets/Dawn (code ported from `production` @ `f58981c`, v1.7.2 era,
through Project Rising). License: GPL-3.0. Copyright: isinternets and the Dawn contributors.
Ported parts include the third-person camera, Loadout Studio, title screen layers and the installer.

## Sundial

Source: https://github.com/KyleThmpsn/sundial. License: GPL-3.0-only. Copyright: KyleThmpsn and the
Sundial contributors. Adapted code reaches Solstice through Dawn; see `Sunrise/vendor/sundial/NOTICE.md`
and `rising/licenses/Dawn-Sundial-NOTICE.md`.
## SunriseMissions

Source: https://github.com/stanuwu/SunriseMissions (revision `f360baf2b49f2da0840140c994d28adfa62f50f4`).
License: GPL-3.0, the same as Project Sunrise. The repository does not yet carry a LICENSE file; its
author, stan (stanuwu), confirmed to the Project Solstice maintainer that it is licensed like Sunrise
(see ADR-008). Copyright: stan (stanuwu) and the SunriseMissions contributors, including Confetti3 and
Gage Fulwood. The full installer adds the unmodified `.lua` files to `bin\x64\Solstice\scripts` when
they are missing.

`mods/solstice.homecoming-escenas` holds a modified copy of `mission_towerfall/mission_towerfall.lua` from
that revision. The changes are in `mods/patches/homecoming-escenas.diff` and are licensed under GPL-3.0.

## SQLite

Sunrise compiles SQLite 3.53.4 into the production DLL. SQLite is dedicated to the public domain.
The unmodified sources and notice are retained under `Sunrise/vendor/sqlite`.
The notice is also embedded in the DLL.

Source and archive checksum: `Sunrise/vendor/sqlite/NOTICE.txt`.
Upstream dedication: [SQLite copyright](https://www.sqlite.org/copyright.html).

## Microsoft Detours

Sunrise compiles the minimal Microsoft Detours runtime sources into the single production DLL. No
separate Detours library or DLL is distributed.

Copyright (c) Microsoft Corporation

All rights reserved.

MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## Dear ImGui

Sunrise compiles the Dear ImGui sources into the single production DLL. The upstream notice is
retained at `Sunrise/vendor/imgui/LICENSE.txt` and embedded in the DLL as a resource.

The MIT License (MIT)

Copyright (c) 2014-2026 Omar Cornut

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## Lua

Sunrise compiles the Lua 5.4.8 interpreter library sources into the single production DLL. The
standalone `lua` and `luac` tools are not included. The upstream notice is retained at
`Sunrise/vendor/lua/LICENSE` and embedded in the DLL as a resource.

Copyright (C) 1994-2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
