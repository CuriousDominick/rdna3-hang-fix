# RDNA3 (RX 7000) GPU-hang fixes for VIctory Bogdy (GTA VI), all in one:
#   1. psohook.dll (bogdy mod, PSOHOOK_MODE=cons0): turns conservative raster off on the one
#      pipeline that hangs the driver (mesh 38ad582f + pixel d42a2d8a).
#   2. 13 replacement pixel shaders for the LOD crossfade dither (no-drop or dissolve version).
#
# Just run it: it shows what is installed and asks what you want. Running it again switches versions.
#   powershell -ExecutionPolicy Bypass -File .\install.ps1
# Optional (no questions asked):  -Variant nodrop | -Variant dissolve | -Uninstall
# Other install folder:           -Path "D:\Games\VIctoryBogdy"
# Run it again after every bogdy update (each version has its own mods and shader-replace-amd folders).
param([ValidateSet('nodrop', 'dissolve')][string]$Variant = '', [switch]$Uninstall,
      [string]$Path = (Join-Path $env:LOCALAPPDATA 'VIctoryBogdy'))
$ErrorActionPreference = 'Stop'
$asked = $false
function Done { if ($script:asked) { Read-Host "`nPress Enter to close" | Out-Null } }

if (Get-Process victory-amd -ErrorAction SilentlyContinue) { Write-Warning 'Close the game first, then run this again.'; $asked = $true; Done; return }
if (-not (Test-Path $Path)) { Write-Warning "Folder not found: $Path  (use -Path to point at your VIctoryBogdy folder)"; $asked = $true; Done; return }

$here = $PSScriptRoot
$hook = Join-Path $here 'psohook.dll'
$hookHash = (Get-FileHash $hook).Hash
$names = Get-ChildItem (Join-Path $here 'shaders\nodrop') -Filter '*.pixel.dxil' | ForEach-Object Name
$hashes = @{}
foreach ($v in 'nodrop', 'dissolve') {
  foreach ($n in $names) { $hashes["$v|$n"] = (Get-FileHash (Join-Path $here "shaders\$v\$n")).Hash }
}
$exeDirs = Get-ChildItem $Path -Recurse -Filter 'victory-amd.exe' -ErrorAction SilentlyContinue | ForEach-Object DirectoryName | Sort-Object -Unique
if (-not $exeDirs) { Write-Warning "No victory-amd.exe found under $Path"; $asked = $true; Done; return }

function ShaderState($dir) {
  $r = Join-Path $dir 'shader-replace-amd'
  $c = @{ nodrop = 0; dissolve = 0; other = 0; missing = 0 }
  foreach ($n in $names) {
    $f = Join-Path $r $n
    if (-not (Test-Path $f)) { $c.missing++; continue }
    $h = (Get-FileHash $f).Hash
    if ($h -eq $hashes["nodrop|$n"]) { $c.nodrop++ } elseif ($h -eq $hashes["dissolve|$n"]) { $c.dissolve++ } else { $c.other++ }
  }
  if ($c.nodrop -eq $names.Count) { return 'nodrop' }
  if ($c.dissolve -eq $names.Count) { return 'dissolve' }
  if ($c.missing -eq $names.Count) { return 'none' }
  return ('mixed ({0} no-drop, {1} dissolve, {2} other, {3} missing)' -f $c.nodrop, $c.dissolve, $c.other, $c.missing)
}
function HookState($dir) {
  $m = Join-Path $dir 'mods\psohook.dll'
  if (-not (Test-Path $m)) { return 'not installed' }
  if ((Get-FileHash $m).Hash -eq $hookHash) { return 'installed' }
  return 'installed (different build)'
}

$mode = [Environment]::GetEnvironmentVariable('PSOHOOK_MODE', 'User')
Write-Host ''
Write-Host 'RDNA3 GPU-hang fix for VIctory Bogdy (cons0 hook + 13 fade shaders)' -ForegroundColor Cyan
foreach ($d in $exeDirs) {
  Write-Host "  $d"
  Write-Host ("      hook: {0}    shaders: {1}" -f (HookState $d), (ShaderState $d))
}
Write-Host ("  PSOHOOK_MODE = {0}" -f $(if ($mode) { $mode } else { '(not set)' }))

if ($Uninstall) { $choice = 'uninstall' }
elseif ($Variant) { $choice = $Variant }
else {
  $asked = $true
  Write-Host ''
  Write-Host 'What do you want?'
  Write-Host '  1) Full fix, no-drop shaders  - most stable (recommended). Objects pop between detail levels.'
  Write-Host '  2) Full fix, dissolve shaders - keeps the smooth fade. Far fewer hangs than stock, but not zero.'
  Write-Host '  3) Uninstall everything       - remove the hook and shaders, restore anything replaced'
  Write-Host '  Q) Quit'
  $a = (Read-Host 'Choose 1, 2, 3 or Q').Trim().ToUpper()
  switch ($a) { '1' { $choice = 'nodrop' } '2' { $choice = 'dissolve' } '3' { $choice = 'uninstall' } default { Write-Host 'Nothing changed.'; Done; return } }
}
Write-Host ''

foreach ($d in $exeDirs) {
  # the first version of the hook was a version.dll next to the exe; remove it so it can't load twice
  $v = Join-Path $d 'version.dll'
  if ((Test-Path $v) -and ((Get-FileHash $v).Hash -eq $hookHash)) { Remove-Item $v -Force; Write-Host "Removed the old version.dll hook from $d" }

  $mods = Join-Path $d 'mods'
  $r = Join-Path $d 'shader-replace-amd'
  $bak = Join-Path $d 'shader-replace-amd-backup-fadefix'

  if ($choice -eq 'uninstall') {
    $m = Join-Path $mods 'psohook.dll'
    if (Test-Path $m) { Remove-Item $m -Force }
    foreach ($n in $names) { $f = Join-Path $r $n; if (Test-Path $f) { Remove-Item $f -Force } }
    if (Test-Path $bak) { Copy-Item "$bak\*" $r -Force; Remove-Item $bak -Recurse -Force; Write-Host "  restored the earlier shader files in $r" }
    Write-Host "Removed the hook and shaders from $d" -ForegroundColor Green
    continue
  }

  # 1) hook
  if (-not (Test-Path $mods)) { New-Item -ItemType Directory $mods | Out-Null }
  Copy-Item $hook (Join-Path $mods 'psohook.dll') -Force

  # 2) shaders
  if (-not (Test-Path $r)) { New-Item -ItemType Directory $r | Out-Null }
  foreach ($n in $names) {
    $f = Join-Path $r $n
    if (Test-Path $f) {
      $h = (Get-FileHash $f).Hash
      $ours = ($h -eq $hashes["nodrop|$n"]) -or ($h -eq $hashes["dissolve|$n"])
      # back up someone else's file once, never our own (so switching versions is just a swap)
      if (-not $ours -and -not (Test-Path (Join-Path $bak $n))) { New-Item -ItemType Directory $bak -Force | Out-Null; Copy-Item $f $bak }
    }
    Copy-Item (Join-Path $here "shaders\$choice\$n") $f -Force
  }
  Write-Host ("Installed into {0}: hook + {1} {2} shaders" -f $d, $names.Count, $choice) -ForegroundColor Green
}

if ($choice -eq 'uninstall') {
  [Environment]::SetEnvironmentVariable('PSOHOOK_MODE', $null, 'User')
  Write-Host 'PSOHOOK_MODE removed.'
} else {
  [Environment]::SetEnvironmentVariable('PSOHOOK_MODE', 'cons0', 'User')
  Write-Host 'PSOHOOK_MODE=cons0 set.'
}
Write-Host ''
Write-Host 'Done. Start the game from the launcher (a fresh launcher picks up PSOHOOK_MODE).'
Write-Host 'Run this again any time to switch versions or uninstall.'
Done
