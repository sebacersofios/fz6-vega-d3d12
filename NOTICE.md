# Notices and licence audit

## Upstream projects (not redistributed)

This project started from [IMXNOOBX/fz6-proxy](https://github.com/IMXNOOBX/fz6-proxy), release-1, commit
`47b4d5a6d0bf9630b7863634c0a238b712064fbb`. That repository is a fork of
[Megadroidgames/Forza-Horizon-6-RX-580-FH201-FH205-Fix](https://github.com/Megadroidgames/Forza-Horizon-6-RX-580-FH201-FH205-Fix).

As of December 2026, **neither repository declares a license**: GitHub reports `license: null`, and there
are no LICENSE, COPYING or NOTICE files. Without a license, their code cannot be redistributed. For that
reason:

- **None of their files are included in this repository or in its history.** That covers `src/`, `caps/`,
  `tests/`, their READMEs, the Visual Studio solution and the GitHub workflows.
- The Vega translator (`vega/`) is a separate implementation. An audit of exact line matches found only
  Microsoft API identifiers (`D3D12_BARRIER_LAYOUT_*` constants), trivial declarations
  (`D3D12_HEAP_DESC heap_desc{};`) and the names of two forwarding helpers.
- The export table (`vega/d3d12.def`) was regenerated from the export table of the Windows `d3d12.dll`,
  read with `objdump -p`. It lists Microsoft's public export names and ordinals.
- The forwarding thunks (`vega/forwarders.S`) are an independent GNU-assembler implementation of the same
  approach: they save the register arguments, resolve the export in the system DLL and tail-call it.

What we owe the upstream projects is the idea of a proxy `d3d12.dll` for Forza Horizon 6 on GPUs
without Enhanced Barriers, and the initial project structure. Thank you.

## Third-party code inside the binaries

`package/dll/*/d3d12.dll` was built with MSYS2 UCRT64 GCC 16.2.0 and statically links:

| Component | License | Text |
|---|---|---|
| mingw-w64 winpthreads | MIT, plus BSD-style notices for derived parts | `package/THIRD-PARTY-LICENSES/winpthreads-COPYING.txt` |
| mingw-w64 runtime (CRT startup code) | Mostly public domain, with the exceptions and licences listed in the text | `package/THIRD-PARTY-LICENSES/mingw-w64-runtime-COPYING.txt` |
| GCC runtime (libgcc, libstdc++) | GPLv3 with the GCC Runtime Library Exception | `package/THIRD-PARTY-LICENSES/gcc-COPYING.RUNTIME.txt`, `gcc-COPYING3.txt` |

At run time the DLL uses the Universal CRT, DXGI and the Windows or Agility SDK D3D12 runtime that are
already on the system. None of them are redistributed.

## Not included

- **Game files:** no Forza Horizon 6 executables, DLLs, Agility SDK binaries, assets or screenshots are
  included. Logs contain only resource descriptions, barrier patterns and API results observed at run time.
- **Personal data:** user names, local paths, the host name and e-mail addresses were removed from the
  logs and documents. The published history starts from a clean commit.

## AI assistance

The translator, benches, tooling and documentation were written with the assistance of OpenAI Codex
and Anthropic Claude Code, under the direction of the repository owner, who also ran every in-game test.

## Trademarks

Direct3D, DirectX, Windows, Xbox and Forza Horizon are trademarks of Microsoft. Radeon and Vega are
trademarks of Advanced Micro Devices. This project is not affiliated with or endorsed by either company.
