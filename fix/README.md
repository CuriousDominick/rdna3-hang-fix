# RDNA3 GPU-hang fix for VIctory Bogdy (GTA VI): all fixes in one

For RX 7000 (RDNA3) cards that get random `DXGI_ERROR_DEVICE_HUNG` / driver timeouts
(black screen, game closes, "GPU device removed"). See issue #303 (also #53, #181).
Works on the old build and on v3.0.0. Tested on VIctory Bogdy only so far.

## What's in it
1. **`psohook.dll` (cons0 hook).** A bogdy mod that turns conservative rasterization off on
   the one pipeline that hangs the driver (mesh `38ad582f` + pixel `d42a2d8a`). Nothing else is
   changed. Cost: distant power lines draw very slightly thinner.
2. **13 replacement pixel shaders.** GTA VI fades objects between detail levels with a dithered
   `discard`; on RDNA3 that can hang the driver, often when trees, foliage or props are fading
   (it has hung when breaking trees and near the docks). These are bogdy's own translated shaders with only that part
   changed. Two versions:
   - **no-drop** (recommended, most stable): the dither drop is removed. Objects pop between
     detail levels instead of dissolving.
   - **dissolve**: keeps the smooth fade by rejecting dithered pixels with depth instead of
     `discard`. Far fewer hangs than stock, but not zero.

## Install
1. Close the game.
2. Extract this zip anywhere.
3. Double-click **`Install.bat`**.
   (Or in PowerShell in this folder: `powershell -ExecutionPolicy Bypass -File .\install.ps1`)
4. It shows what each bogdy version has installed now, then asks:
   `1` full fix with no-drop shaders, `2` full fix with dissolve shaders, `3` uninstall everything.
   **Run it again any time to switch** between no-drop and dissolve or to uninstall.

It installs into every bogdy version it finds under `%LOCALAPPDATA%\VIctoryBogdy`
(the old build's main folder and `launcher\versions\<version>`):
`mods\psohook.dll`, the shaders in `shader-replace-amd`, and the user variable `PSOHOOK_MODE=cons0`.
Any other shader file with the same name is backed up first and put back on uninstall.
An old `version.dll` copy of the hook is removed automatically.
Installed somewhere else? Run `install.ps1 -Path "X:\your\VIctoryBogdy"`.

**After every bogdy update, run it again**: each version has its own folders.

## Check it works
- `psohook.log` next to the running `victory-amd.exe` should show `cons0=1`, one of
  `D3D12CreateDevice import found and hooked` (older bogdy) or `D3D12CreateDevice hooked in ...\d3d12.dll`
  (bogdy 3.4+, which loads d3d12 at runtime), then `hooked device: CreatePipelineState=yes` and
  `modified pipeline created -> 0x00000000`.
- The newest runtime log should list `shader replaced hash="..."` lines:
  ```
  Get-ChildItem "$env:LOCALAPPDATA\VIctoryBogdy" -Recurse -Filter "*runtime.log" | Sort LastWriteTime | Select -Last 1 | Select-String "shader replaced hash" | Select -Last 20
  ```
  A warning `quad mask variant: none for a replaced pixel program` is expected; very thin
  distant details in those draws can look slightly thicker.

## If it still hangs
Double-click `Collect-Logs.bat`: it zips your newest logs and card info to your Desktop (user name removed from paths).
Turn on crash reports before playing (PowerShell, then restart the launcher):
```
[Environment]::SetEnvironmentVariable('BOGDY_D3D12_DRED','1','User')
```
On v3.0.0 the report often says `no marker`. The old build names the draw
(`indirect [mesh ..., pixel ...]`), which is how the 13th shader was found. Post the zip in a hang report at https://github.com/CuriousDominick/rdna3-hang-fix/issues (or in #303).

## Tested
RX 7900 XT, Adrenalin 26.12.1 (32.0.32031.5009), Windows 11 25H2.
- cons0 hook: before, a hang every session 1 to 7.5 min in; after, 3 h 21 min with no hang.
  Confirmed by others in #303.
- Fade shaders: the log-stack spot by the lake that hung within seconds no longer hangs
  instantly. The 13th shader (`a5650efa`) was found with a docks/cargo-ship save and is
  still being tested.

## Files and checksums
- `psohook.dll` SHA-256 `ad2021a349e4ef0d57c7d4ce3b4ded1e16df4afa3bedd7642ef16b21b8bc436e`.
  Source in `src/`; build it yourself:
  `x86_64-w64-mingw32-gcc -shared -O2 -o psohook.dll psohook.c version.def -static-libgcc`
- Shaders: 271a87c54ac648a5, b5640b1075483a54, 6590393ed93ff071, ef111e39488b7561,
  794198ca2f7c9b67, 1b76a3859a228436, 26319e68357cef57, 89069e131eabee03, 35625827a266650a,
  d5bd4e47430e3b15, 04c03f1fbca6e95a, b8df138593588098, a5650efaef2741c6.
  Checksums in `SHA256SUMS.txt`.

## Changes
- **1.3:** works on bogdy 3.4+. Those builds don't import `D3D12CreateDevice` (they load d3d12.dll at runtime),
  so the import patch found nothing. psohook now keeps the import patch for older builds and otherwise
  hooks `d3d12.dll!D3D12CreateDevice` itself; the hook removes itself once the device is hooked. If d3d12.dll
  was already loaded before psohook, it makes one throwaway device to hook the shared device vtable.
  Nothing else changed (same pipelines, same cons0 fix).

Unofficial, not made by the bogdy devs. Remove it once bogdy ships a fix.
