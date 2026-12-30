# RDNA3 hang fix

Fixes and tracking for the **GPU hangs on AMD RX 7000 (RDNA3) cards** in the GTA VI PC builds:
the picture freezes, then the game closes with `DXGI_ERROR_DEVICE_HUNG` (`0x887A0006` / `0x887A0005`),
or on larp-based builds a ~20 s freeze followed by a crash at `larp-image+0x23cf683`.

This isn't a bug in one build. The same few game shaders hang the AMD driver on RDNA3, and they
show up in crash reports from **VIctory Bogdy, larp, vodka-rdna, jaxe and Darner** with the same hashes.
This repo collects the fixes and the reports in one place.

Unofficial, not made by any build's devs. Remove it once your build ships its own fix.

> **Status (Dec 20, 2026):**
> - **VIctory Bogdy** (old build and v3.0.0, RX 7900 XT): full fix tested (psohook + shader replacements).
> - **VIctory Bogdy 3.4 and newer:** these load d3d12 at runtime, so psohook before 1.3 logged
>   `D3D12CreateDevice import NOT found` and did nothing. **RDNA-FIX-1.3** hooks d3d12.dll directly. Please report back.
> - **vodka-rdna 1.5.0-pre.2:** full fix tested (drag and drop into `shader-replace`). psohook is tested there.
> - **larp, jaxe, Darner:** not tested yet. If you try it on another build, please report back either way.

## What causes the hangs (so far)

1. **One pipeline built with conservative rasterization**: mesh `38ad582f523fd7cf` + pixel `d42a2d8a9d2c954a`.
   Turning conservative raster off on that one pipeline fixes it. Distant power lines draw very slightly thinner.
2. **13 LOD-crossfade pixel shaders.** The game fades objects between detail levels with a dithered `discard`.
   In indirect mesh-shader draws on RDNA3 that can hang the driver. Seen around trees and foliage, docks and
   cargo ships, and when objects break or fall. Full list in [KNOWN_HASHES.md](KNOWN_HASHES.md).

There may be more. Every hang report with a named draw either confirms one of these or finds a new one.

## The fix (VIctory Bogdy)

Download the latest zip from **[Releases](../../releases)**. It has two versions:

- **nodrop** (recommended, most stable): the dither drop is removed. Objects pop between detail levels instead of fading.
- **dissolve**: keeps the smooth fade by rejecting pixels with depth instead of `discard`. Far fewer hangs than stock, but not zero.

Both include `psohook.dll`, a bogdy mod that turns conservative raster off on the one power-line pipeline above.
It's on by default; no environment variable needed (`PSOHOOK_MODE=off` turns it off).

Unlike skip lists (`LARP_SKIP_PIPELINES=...`), this doesn't stop anything from drawing, so no walls,
fences or street lamps go missing.

### Install (drag and drop)
1. Close the game, then download the zip from **[Releases](../../releases)** and extract it.
2. Open your bogdy folder (the one with `victory-amd.exe`). Press **Win+R** and paste:
   - v3.0.0: `%LOCALAPPDATA%\VIctoryBogdy\launcher\versions\v3.0.0` (newer versions: same path with their version number)
   - Old build: `%LOCALAPPDATA%\VIctoryBogdy`
3. From the version you picked (`nodrop` or `dissolve`), copy the **`mods`** and **`shader-replace-amd`** folders
   into your bogdy folder and choose **Replace the files in the destination**. You should end up with:
   - `mods\psohook.dll`
   - `shader-replace-amd\` with the 13 `.pixel.dxil` files
4. Start the game. `psohook.log` appears next to `victory-amd.exe` and should say `cons0=1`, then either
   `D3D12CreateDevice import found and hooked` (older bogdy) or `D3D12CreateDevice hooked in ...d3d12.dll` (3.4+),
   then `hooked device: CreatePipelineState=yes`.

- **Switch versions:** copy the other version's `shader-replace-amd` folder over yours.
- **Uninstall:** delete `mods\psohook.dll` and the 13 shader files.
- **After a bogdy update:** copy the files into the new version's folder too (each version has its own).
- **Used the old installer or a `version.dll` copy?** Delete that `version.dll` next to `victory-amd.exe`.
- **On bogdy 3.4+ and your log says `import NOT found`?** That's psohook 1.2 or older: replace `mods\psohook.dll` with the one from 1.3.

The older installer (`Install.bat`) is still in [`fix/`](fix) if you prefer it. Details and checksums: [fix/README.md](fix/README.md).

### Other builds
The shader replacements are **confirmed working on vodka-rdna 1.5.0-pre.2** (one tester so far). Everything else below is untested.

- **larp / vodka-rdna:** they load replacement shaders from a `shader-replace` folder next to `vodka.exe`
  (or the folder in `LARP_SHADER_REPLACE`), with the same file names as bogdy (`<hash>.pixel.dxil`).
  You can try copying the 13 files from `fix/shaders/nodrop` into it. They check each replacement against
  their own translation and keep their normal shader if it doesn't fit, so the worst case should be that it
  does nothing. The cons0 hook only runs in bogdy; on these builds the `38ad582f` pipeline is still covered by
  the skip list for now (`LARP_SKIP_PIPELINES=38ad582f523fd7cf`).
- **jaxe / Darner:** not checked yet.

If you try it, open an issue with your logs so we know whether the replacements were used.

## Reporting a hang

1. **Turn on crash reports (DRED)** for your build, then fully restart its launcher:
   - VIctory Bogdy old build: `BOGDY_D3D12_DRED=1`
   - VIctory Bogdy v3.x: `BOGDY_AMD_DRED=1`
   - larp / vodka-rdna: `LARP_D3D12_DRED=1` (or the launcher's Diagnostic Mode)
   - jaxe: `JAXE_D3D12_DRED=1`

   For bogdy, in PowerShell:
   ```
   [Environment]::SetEnvironmentVariable('BOGDY_AMD_DRED','1','User')
   [Environment]::SetEnvironmentVariable('BOGDY_D3D12_DRED','1','User')
   ```
2. Play until it hangs.
3. Double-click **`Collect-Logs.bat`** (in the fix zip, or `fix/` here). It makes `rdna3-logs-<date>.zip` on your Desktop with the
   newest runtime logs, crash/hang reports, `psohook.log` and your card/driver info. Your Windows user name in file
   paths is replaced with `user`. Saves are not included.
   For any other build, run it in PowerShell with your build's folder:
   `powershell -ExecutionPolicy Bypass -File .\collect-logs.ps1 -Path "X:\your\build"`
4. Open a **GPU hang report** issue and attach the zip.

**Tip:** the old bogdy build names the exact draw (`indirect [mesh ..., pixel ...]`). v3.0.0 often only says
`no marker`. If you can reproduce a hang at a fixed spot, running it once on the old build is how new shaders get found.

## Building it yourself
- Hook: `x86_64-w64-mingw32-gcc -shared -O2 -o psohook.dll psohook.c version.def -static-libgcc` (in `fix/src`).
- Shaders: the HLSL for each version is in `fix/src/shaders/<nodrop|dissolve>/<hash>.hlsl`, converted from bogdy's own
  translation of the game shader with only the dither part changed (search for `LOD dither`).
  Build with DXC: `dxc -T ps_6_6 -E main -HV 2021 <hash>.hlsl -Fo <hash>.pixel.dxil`.
  With DXC 1.8.2407 they rebuild byte-for-byte into the shipped files (checksums in `fix/SHA256SUMS.txt`).

## Related threads
- VIctory Bogdy: https://git.victorybogdy.com/victory-bogdy/victory-bogdy/issues/303 (also #53, #181)
- vodka-rdna: https://github.com/VGLALALA/vodka-rdna/issues/138
