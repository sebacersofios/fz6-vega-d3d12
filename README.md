# fz6-vega-d3d12

**Experimental Direct3D 12 graphics-compatibility layer for AMD Vega GPUs.** It lets Forza Horizon 6 (PC, Microsoft Store / Xbox app) run on a Radeon Vega 8 integrated GPU by translating D3D12 *Enhanced Barriers* into legacy resource barriers.

> **Status: experimental, validated on one machine.** It was developed with the assistance of AI coding agents (OpenAI Codex and Anthropic Claude Code) under the direction and testing of the repository owner. It is not affiliated with, endorsed by or supported by Microsoft, Xbox Game Studios, Playground Games or AMD. Use it at your own risk.

> [!IMPORTANT]
> **You must upgrade the RAM. This is not supported on the stock 8 GB configuration.** On a Ryzen APU, system RAM is also the GPU's video memory. This was only made to work on a notebook upgraded to **24 GB**. See [Install and uninstall](#install-and-uninstall).

## Contents

- [Why](#why)
- [How it works](#how-it-works)
- [Methodology](#methodology)
- [The 259 recorded barrier patterns](#the-259-recorded-barrier-patterns)
- [Results](#results)
  - [Recommended graphics settings](#recommended-graphics-settings-and-frame-rate-measurements)
- [Revisions 7n and 7o](#revisions-7n-and-7o)
- [Install and uninstall](#install-and-uninstall)
- [Building](#building)
- [Test benches](#test-benches)
- [Known limitations](#known-limitations)
- [Repository layout](#repository-layout)
- [Credits](#credits)
- [License](#license)

## Why

Forza Horizon 6 creates its device through the D3D12 Agility SDK (1.619) and records every resource transition with `ID3D12GraphicsCommandList7::Barrier`, the Enhanced Barriers API. The Radeon Vega driver reports `EnhancedBarriersSupported = FALSE`. Without a translation layer the game stops at start-up with error **FHE11**.

This project provides a proxy `d3d12.dll`, placed next to the game executable. It keeps the native device and every native capability as reported. The only thing it adds is a translation of the enhanced barriers the game records into the legacy `ResourceBarrier` model that the Vega driver implements. It does not fake hardware features: `CheckFeatureSupport` results are passed through unchanged, including `EnhancedBarriersSupported = FALSE`.

## How it works

```
forzahorizon6.exe
   └─ d3d12.dll (this proxy)        exports D3D12CreateDevice / D3D12GetInterface, forwards the rest
        └─ C:\Windows\System32\d3d12.dll + game's Agility SDK D3D12Core.dll (native, unmodified)
             └─ AMD Vega driver (legacy barriers only)
```

| Component | File | Role |
|---|---|---|
| Export table and forwarders | `vega/d3d12.def`, `vega/forwarders.S` | Mirror the Windows `d3d12.dll` exports (ordinals 99–117). Exports that are not implemented are resolved in the system DLL and tail-called. |
| Device interception | `vega/proxy.cpp` | Creates the native device (legacy export and Agility `DeviceFactory`), verifies the adapter (`1002:1638`) and patches selected vtable slots of the device, command lists and queues. |
| Resource creation hooks | `vega/proxy.cpp` | `CreateCommittedResource3`, `CreatePlacedResource2` and `CreateReservedResource2` (layout-based) are created with the equivalent legacy APIs and an initial legacy state. 2D textures are tagged for state tracking. |
| Barrier translator | `vega/barriers.hpp` | A pure, `constexpr`-testable mapping from `D3D12_BARRIER_LAYOUT` / `D3D12_BARRIER_ACCESS` / `D3D12_BARRIER_SYNC` to `D3D12_RESOURCE_STATES`, per queue type (direct, compute, copy). |
| State tracking | `vega/proxy.cpp` | Per command list and per subresource: the state after each barrier, and the state the list assumes at its start. At `ExecuteCommandLists` the real published state is compared, and fix-up transitions are inserted at the start of the batch or right before the list that needs them. |
| Rejection | `vega/proxy.cpp` | A barrier without a verified translation is never guessed. It is logged with its full pattern, and the command list is marked so the queue refuses the submission. |

Translation rules worth noting:

- **Layouts to states.** Each layout maps to a legacy state valid for the queue type. `COMMON` layouts with promotable accesses (shader resource, copy source/destination) use legacy `COMMON` plus implicit promotion. `GENERIC_READ` layouts whose state does not cover the requested reads use the state of exactly those reads, for example `DEPTH_READ | NON_PIXEL | PIXEL_SHADER_RESOURCE`.
- **Activation.** An `UNDEFINED → X` transition becomes an aliasing barrier plus `DiscardResource` per region (render target and depth targets).
- **Decaying textures.** Simultaneous-access streaming textures follow the legacy decay and promotion rules. They start every submission in `COMMON`, and acquire or release barriers with `SYNC_NONE` emit nothing.
- **Copy queue.** Tracked subresources publish `COMMON` after a copy batch, and global barriers become `(null, null)` aliasing barriers.
- **Buffers.** Barriers with `SYNC_NONE` on one side emit nothing, because buffers always promote and decay. Other buffer barriers become UAV or global barriers.

## Methodology

1. **Iterate against the real game.** Each attempt installed a single candidate DLL, launched the game, watched it, and reverted the installation (`scripts/test-forza-vega.ps1`). The proxy log recorded every barrier pattern and every rejection with its context. Nineteen attempts were needed. Each new failure was isolated from the log, reproduced in a bench, fixed, and the fix was proven by a bench that fails on the previous revision and passes on the new one.
2. **Compile-time verification.** `vega/compile_checks.cpp` checks the COM vtable offsets and the translator cases with `static_assert`. `vega/pattern_coverage.cpp` replays all 259 barrier patterns recorded in the game through the `constexpr` translator. A pattern without a translation fails the build.
3. **Isolated GPU benches.** `vega/DepthColorProbe.cs` drives the real Vega driver through the proxy. It recreates each pattern observed in the game, checks the bytes read back, and runs once with the game's Agility SDK and once with the system runtime plus the D3D12 debug layer. The debug-layer run must report no errors or corruption.
4. **Passive in-game monitoring.** `tools/monitor-pasivo.ps1` samples Windows performance counters every 5 s: CPU, GPU engines, memory, shared GPU memory, ACPI thermal zones, battery and responsiveness. It also follows the proxy log and the Windows event log, without touching the game.

Windows security stayed enabled during the whole project: Defender, the firewall, the anti-cheat and, except where noted, Smart App Control. Nothing in this project bypasses or modifies them.

## The 259 recorded barrier patterns

Attempts 8–19 logged every distinct `(type, queue, sync, access, layout, flags, resource class)` combination that the game sent to `Barrier`. They are stored in `vega/patterns-8-19.txt`; per-attempt deltas are in `patterns-8-16/17/18.txt`.

| Group | Count |
|---|---|
| Global barriers, direct queue | 1 |
| Texture barriers, direct queue | 221 |
| Texture barriers, copy queue | 5 |
| Buffer barriers, direct queue | 32 |
| **Total** | **259** |

Resource classes:

| Class | Meaning |
|---|---|
| 0 | Untracked |
| 1 | Tracked placed or reserved |
| 2 | Tracked committed |
| 3 | Decaying (simultaneous-access streaming) |

All 259 translate in their recorded class (`pattern_coverage.cpp`, checked by every build). Two subsets are checked separately:

- **Superseded (5):** render-target and depth activations recorded as "untracked" in early attempts. They are rejected in that class by design, because those textures have been tracked since revision 7j. The same patterns in the tracked class do translate.
- **Decaying candidates (41):** texture patterns without RT/DS/UAV flags. They are also verified as decaying textures, because the game may stream them.

No compute-queue patterns and no split barriers were observed.

## Results

Hardware and software:

- **CPU / GPU:** AMD Ryzen 7 5800U with Radeon Vega 8 (`1002:1638`, 512 MB carve-out)
- **RAM:** 24 GB DDR4-3200 (8 + 16 GB, asymmetric)
- **OS and driver:** Windows 11 Pro build 26300, AMD driver 31.0.21927.6001
- **Game:** Forza Horizon 6 3.498.592.0, Agility SDK 1.619.2

**Functional result.**
- **Attempt 19 (revision 7n):** the world loaded and the car was driven in real time with **0 rejected barriers**, no device removal and no driver reset.
- **Two later play sessions** by the owner: 10.5 min with 7n and 21.7 min with 7o. Both had 0 rejections, no TDR and no crash events, and the game always responded.

### Performance comparison 7n vs 7o

Passive monitoring, 5-second samples, first 150 s excluded, one-minute blocks. `z` is the difference divided by the combined standard error; |z| < 2 means the difference is within measurement variability. Script: `tools/comparar-sesiones.ps1`.

| Metric (mean per minute) | 7n (detailed log) | 7o (reduced log) | z |
|---|---|---|---|
| GPU 3D engine utilisation | 96.3 % | 95.4 % | −0.5 |
| Game CPU (% of 16 threads) | 18.9 % | 18.9 % | −0.1 |
| Busiest logical CPU | 49.1 % | 49.2 % | 0.0 |
| Game working set | 8.7 GB | 8.6 GB | −1.5 |
| Shared GPU memory used by the game | 4.3 GB | 4.2 GB | −2.2 \* |
| Dedicated VRAM used by the game | 403 MB | 418 MB | 1.6 |
| Proxy log written | 7.3 MB in 10.5 min (~89 `fflush`/s) | 8.4 KB in 21.7 min (startup only) | — |

\* Slow-moving system metrics. Their one-minute blocks are autocorrelated, and they depend on system state and map area, so they are not attributed to the revision.

Findings:

- **The GPU is the bottleneck:** the 3D engine sits at 95–100 % in both revisions.
- **The CPU is not:** it runs at about 1.5 GHz because the APU shares its power budget with the GPU, and the busiest thread stays around 50 %. Neither are memory (about 6 GB free) or temperature (no passive thermal limit was hit).
- **Logging cost:** each detailed log line costs about 6.2 µs (`tools/costo-registro.ps1`). That adds up to about 0.35 s of CPU per 10 minutes.
- **The only clear gain of 7o is disk writes (−99.9 %).** Every CPU and GPU difference has |z| < 1, and the owner perceived no difference in smoothness.

> **Important:** frame rate and frame times were **not measured directly**. The owner only watched the Xbox Game Bar FPS counter, and no frame-time capture (for example PresentMon) was made. Texture-streaming stutter cannot be seen at a 5-second sampling interval. Each revision was measured in one session, with different durations, battery state and routes. These results support "no measurable difference in CPU or GPU load", not a precise FPS comparison.

Full data: `evidence/` (samples, summaries, proxy logs, events) and `docs/es/INFORME-RENDIMIENTO.md`.

### Recommended graphics settings and frame-rate measurements

A second stage measured frame rate directly on the same machine, with revision 7n. It used:

- the game's built-in 60 s benchmark;
- AMD ADL sensors every 250 ms;
- PresentMon 2.6.1.

| Settings (1366×768 native, TAA, VSync off) | GPU FPS (avg / 1 % low) | Latency |
|---|---|---|
| Starting point: "Low" preset | 19.2 / 14.9 | 163 ms |
| "P2": Low preset with very low geometry and car reflections, no SSR, no volumetric fog, no lens effects, low shading, very low particles (**shadows kept**) | 22.1 / 17.2 | 141 ms |
| **P2 + CAS "Quality" (recommended)** | **28.0 / 20.5** | **112 ms** |

Findings:

- The cost per frame is mostly fixed: about 35 ms plus about 13 ms per megapixel. Lowering the resolution alone does not reach 30 FPS.
- FSR 3.1.5 costs 12–22 ms more per frame than CAS or TAA on this GPU, so it is not recommended.
- The APU stays at about 14 W, and the GPU at 1.25–1.3 GHz. Disabling CPU boost or capping the CPU gives the GPU no extra power.
- Results vary by about ±8 % between game sessions for a cause that was not identified. Only compare settings within one session.

Each configuration was measured in a single run, on one machine.

The full guide is in Spanish: [`docs/es/GUIA-CONFIGURACION-VEGA8.md`](docs/es/GUIA-CONFIGURACION-VEGA8.md). It covers settings, all results, method and limitations. The data is in `evidence/rendimiento-etapa2-20261206/` and the tools are in `tools/`.

## Revisions 7n and 7o

| | **7n (recommended)** | 7o (logging variant) |
|---|---|---|
| Barrier translation | Reference | Identical |
| Logging | Detailed, always on (~6000 lines/min) | Startup, warnings and rejections. The detailed mode can be enabled with `fz6-vega-diagnostico.txt` next to the DLL or with `FZ6_VEGA_DIAGNOSTICO=1`. |
| Benches | 25 PASS (Agility), 26 PASS (debug layer) | Same results, line by line |
| In-game | Attempt 19 + 10.5 min session | 21.7 min session |
| Smart App Control | **Loads with SAC on** | **Blocked by SAC** (Code Integrity event 3077, error 4551). Needs SAC off. |
| SHA-256 | `3083704A33DEF84D98AD92899777C39732AB3CFCFFE6CE11EC699AA8CC26A227` | `DF12B86DA1811D3FB1229D6296CF4A4E4F8D2252B61C0C10E25A3D0A20CDDED7` |

**Use 7n for daily play with Smart App Control on.** 7o showed no conclusive performance improvement. It is kept as an optimised-logging variant.

The DLLs are unsigned. For unsigned code, Smart App Control relies on a per-file cloud reputation prediction and does not support per-file exceptions. 7n happened to be allowed and 7o was not; the two binaries are equivalent in every property Windows inspects. See `docs/es/INVESTIGACION-SAC.md`. The only stable way around this is to sign the binaries with a publicly trusted code-signing certificate, which this project does not have.

Source code:

- **7o:** this tree (`vega/proxy.cpp`).
- **7n:** tag `rev-7n`. It differs from 7o only in the logging gates of `vega/proxy.cpp`.

## Install and uninstall

Requirements:

- **A RAM upgrade is required. The stock 8 GB configuration is not supported.** On an APU, system RAM is also video memory. It worked on a notebook upgraded to **24 GB of RAM** (8 + 16 GB). These laptops usually ship with 8 GB. The Vega has only 512 MB of dedicated memory. Windows lets it use up to half of system RAM as shared video memory, which dxdiag reports as 11.9 GB here. During play the game used about 4.3 GB of that shared memory and about 8.7 GB of RAM. With 8 GB of RAM the GPU would get only about 4 GB of shared memory, less than the game used here. **Whether it works on a stock 8 GB machine is unknown, because it was not tested.** 16 GB was not tested either.
- Forza Horizon 6 installed from the Microsoft Store or the Xbox app in `C:\XboxGames\Forza Horizon 6\Content`. Change `carpetaJuego` in `package/paquete.json` if yours is elsewhere.
- Windows PowerShell 5.1, which is included with Windows. Administrator rights are not required.

The easiest way to get it is the ZIP attached to the latest [release](https://github.com/sebacersofios/fz6-vega-d3d12/releases/latest). It contains the same files as the `package/` folder. The `package/` folder is ready to use. Its scripts and documents are in Spanish; `package/LEEME.md` is the full guide.

| Action | Command (double-click or run from `package/`) |
|---|---|
| Install (7n by default) | `Instalar.cmd` |
| Install a specific revision | `Instalar.cmd -Revision 7n` or `Instalar.cmd -Revision 7o` |
| Check status and game updates | `Comprobar.cmd` |
| Launch the game after checking | `IniciarForza.cmd`, or launch normally from the Xbox app |
| Toggle detailed logging (7o) | `Diagnostico.cmd -Activar` / `-Desactivar` |
| Passive monitoring of a session | `MonitorPasivo.cmd -Etiqueta "my route"` |
| Uninstall | `Desinstalar.cmd` |

The installer:

1. Verifies the SHA-256 of the packaged DLL.
2. Compares the installed game with the validated fingerprint: version, executable size and Agility SDK hash. If they differ, it **stops and asks for confirmation**.
3. Only replaces a `d3d12.dll` that belongs to this project.
4. Runs a load test that reports whether Smart App Control would block the DLL, without changing any setting.
5. Copies the DLL, verifies the copy, and logs every action to `%LOCALAPPDATA%\Fz6Vega\bitacora.txt`.

The uninstaller removes only a DLL whose hash belongs to this project, which leaves the game as the Store installed it.

After every game update, run `Comprobar.cmd`. An unvalidated version may use new barrier patterns. Any rejection is reported in `%TEMP%\fz6-vega-<PID>.log`.

## Building

Requirements:

- MSYS2 UCRT64 with GCC (tested with 16.2.0) at `C:\msys64\ucrt64\bin`. Pass `-Compiler <path to g++.exe>` to use another location.
- PowerShell.

```powershell
.\build-vega.ps1
```

The build:

1. Runs the compile-time checks: COM ABI and translator cases.
2. Runs the 259-pattern coverage check.
3. Produces `bld/d3d12.dll`, plus `bld/vega-probe.exe` and `bld/vega-probe.dll` for the bench. It installs nothing.

A freshly built DLL has a new hash. Smart App Control may block it until it gains reputation or is signed.

## Test benches

| Bench | How to run | What it checks |
|---|---|---|
| Compile-time checks | `build-vega.ps1` | vtable offsets, translator cases, all 259 recorded patterns |
| D3D12 GPU benches | `pwsh -File scripts/run-bench.ps1 -Proxy bld\d3d12.dll [-SystemDebug] [-Only streaming\|compute\|partial\|placed\|depth]` | 25 checks against the real driver (26 with the debug layer), with pixel and byte read-back (see below) |
| Isolated bench with Defender scan | `scripts/test-vega-isolated.ps1 [-SystemDebug]` | Same benches; scans the DLL with Defender first |
| Native probe | `bld/vega-probe.exe <proxy dll> <Agility dir\>` | Feature reporting, copies, rejection and recovery, tile and placed aliasing |
| In-game attempt | `scripts/test-forza-vega.ps1 -Hash <sha256> -Attempt <n>` | Installs, launches, watches and reverts. Results go to `out/`. |

The GPU bench scenarios:

- texture aliasing through shared tiles and placed resources, R16_FLOAT render target and UAV activation, and state fix-up lists across two command lists in one batch;
- depth discard and reactivation within one batch, with a full global barrier;
- buffer `SYNC_NONE` acquire and release on the copy, compute and direct queues;
- committed render target activation;
- MSAA 4x placed render target and depth activation;
- per-mip transitions with mixed published state;
- BC7 reserved streaming texture uploaded on the copy queue;
- compute-queue UAV activation;
- single-mip discard;
- BC4 placed texture created in `COMMON` and uploaded on the copy queue (attempt 17);
- depth `DEPTH_STENCIL_WRITE → DIRECT_QUEUE_GENERIC_READ` with depth and shader reads (attempt 18);
- debug-layer cleanliness.

## Known limitations

- **Tested scope:** validated only on a Radeon Vega 8 (Ryzen 7 5800U) with Forza Horizon 6 3.498.592.0 and Agility SDK 1.619.2. Other Vega or GCN GPUs, other drivers and other game versions are untested.
- **Memory (RAM upgrade required, stock 8 GB not supported):** only tested with 24 GB of RAM, which gives the Vega 11.9 GB of shared video memory. The game used 4.3 GB of it. A stock 8 GB machine gives the GPU about 4 GB, and nobody knows whether the game runs there. 16 GB was not tested either.
- **Unimplemented translations:** the following are rejected on purpose, with a log entry:
  - split barriers (`BEGIN_ONLY` / `END_ONLY`);
  - streaming textures with UAV or RT usage;
  - castable formats;
  - simultaneous-access textures created in layouts other than `COMMON` / `UNDEFINED`;
  - RT/DS activation outside the direct queue.

  None of them was observed in the game. A rejection stops the submission, so the game shows an error instead of rendering incorrectly.
- **Game updates** may introduce new barrier patterns. The installer and `Comprobar.cmd` warn when the game no longer matches the validated fingerprint.
- **Smart App Control** blocks unsigned DLLs whose hash has no reputation. 7n loads with SAC on today; that may change, and the check script tests it on every run.
- **Anti-cheat and online play:** the project never touches or bypasses the anti-cheat. Loading a proxy DLL into a game with online features is still at your own risk.
- **Performance:** the GPU is the limit, and the translator adds no measurable load. About 20 FPS with the Low preset and about 28 FPS with the recommended settings in the built-in benchmark; results vary by about ±8 % between game sessions (see [Recommended graphics settings](#recommended-graphics-settings-and-frame-rate-measurements)).

## Repository layout

```
vega/        translator, proxy, export table, forwarders, compile-time checks, recorded patterns, GPU bench (C#)
scripts/     bench runners and the in-game attempt helper
tools/       passive monitor, session summary and comparison, logging-cost micro-benchmark, ADL sensor and benchmark tools
package/     ready-to-use installer package with the 7n and 7o DLLs (Spanish)
docs/es/     technical reports and development log (Spanish)
evidence/    anonymised proxy logs, attempt journals, monitoring data and analyses
```

## Credits

- **Original proxy concept and export layout:** [IMXNOOBX/fz6-proxy](https://github.com/IMXNOOBX/fz6-proxy), a fork of [Megadroidgames/Forza-Horizon-6-RX-580-FH201-FH205-Fix](https://github.com/Megadroidgames/Forza-Horizon-6-RX-580-FH201-FH205-Fix). This project started from IMXNOOBX's release-1 (`47b4d5a`). Those repositories publish no license, so **none of their files are included here**; see [NOTICE.md](NOTICE.md).
- **Development:** Vega translator, benches, tooling and documentation written with the assistance of **OpenAI Codex** and **Anthropic Claude Code**, directed and tested in-game by the repository owner.
- Direct3D 12, the Agility SDK and the Enhanced Barriers specification are by Microsoft. Forza Horizon 6 is a trademark of Microsoft; this project ships no game files.

## License

The original code and documentation in this repository are released under the [MIT License](LICENSE). This covers only the files in this repository. Third-party names and trademarks belong to their owners.
