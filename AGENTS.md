<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Zarch port

Goal: port the Archimedes game Zarch to Linux. First by running the original code on
an emulated machine (done), then gamepad, OpenGL 3.3 graphics, and VR (TODO.md).

- `src/arm/cpu.*` - ARM2 in user mode, 26-bit, with cycle counts; memory.
- `src/acorn/machine.*` - time, input, and the calls of RISC OS; there is no ROM.
- `src/acorn/vdu.*` - text output; `font.hpp` - the system font.
- `src/acorn/sound.*` - Sound_Control and the voices, translated from the RISC OS
  sources (gitlab.riscosopen.org, RiscOS/Sources/HWSupport/Sound; Apache-2.0).
- `src/acorn/adfs.*` - reads the disk.
- `src/main.cpp` - SDL3 front end, options, scripted input (`src/script.hpp`).
- `docs/game.md` - what is known about the disk and the code.

Rules:
- Never commit disk images or extracted game data.
- Test with `ctest --test-dir build` and `tests/smoke.sh DISK [OUTDIR]`; look at the
  screenshots. Headless runs are deterministic and much faster than real time.
