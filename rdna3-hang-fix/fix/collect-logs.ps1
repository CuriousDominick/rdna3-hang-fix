# Collects what a GPU-hang report needs into one zip on your Desktop.
#   powershell -ExecutionPolicy Bypass -File .\collect-logs.ps1
# Optional: -Path "D:\Games\VIctoryBogdy"  (or any other build's folder)   -Runs 3
# It copies the newest runtime logs, crash/hang reports and psohook.log, writes a system-info.txt,
# and replaces your Windows user name with "user" in every copied text file.
# It does NOT copy saves, settings secrets or anything outside the build folder.
param([string]$Path = (Join-Path $env:LOCALAPPDATA 'VIctoryBogdy'), [int]$Runs = 3)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path $Path)) { Write-Warning "Folder not found: $Path  (use -Path to point at your build's folder)"; Read-Host 'Press Enter to close' | Out-Null; return }

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$work = Join-Path $env:TEMP "rdna3-logs-$stamp"
New-Item -ItemType Directory $work | Out-Null
$all = Get-ChildItem $Path -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.FullName -notmatch '\\(storage|saves?|bogdy-cache|cache|game)\\' }

# newest runtime logs plus their .exit.json / .stdout.log / .launch.json
$logs = $all | Where-Object { $_.Name -match '(runtime\.log|^run-.*\.log(\.err)?)$' } | Sort-Object LastWriteTime -Descending | Select-Object -First $Runs
$picked = @()
foreach ($l in $logs) { $picked += $all | Where-Object { $_.DirectoryName -eq $l.DirectoryName -and $_.Name.StartsWith($l.Name) } }
# hang reports, crash logs and the hook log
$picked += $all | Where-Object { $_.Name -match '^(gpu-hang-.*\.txt|crashes\.log|stalls\.log|psohook\.log)$' -or $_.Name -match '\.crash\.log$' } |
           Sort-Object LastWriteTime -Descending | Select-Object -First 15
$picked = $picked | Sort-Object FullName -Unique

$user = $env:USERNAME
# only the user name inside paths (\Users\<name>\ and /Users/<name>/), so short names don't mangle the logs
$userRx = '(?i)([\\/]Users[\\/])' + [regex]::Escape($user) + '(?=[\\/])'
$i = 0
foreach ($f in $picked) {
  $rel = $f.FullName.Substring($Path.Length).TrimStart('\') -replace '[\\/:]', '_'
  $dst = Join-Path $work $rel
  if ($f.Length -gt 60MB) { Write-Warning "Skipped (too big): $($f.Name)"; continue }
  $text = [IO.File]::ReadAllText($f.FullName)
  $i++
  [IO.File]::WriteAllText($dst, ($text -replace $userRx, '$1user'))
}

# system info
$gpu = Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion, @{n='VRAM_MB';e={[int]($_.AdapterRAM/1MB)}}
$os = Get-CimInstance Win32_OperatingSystem
$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name
$ram = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB)
$info = @()
$info += "collected  $stamp"
$info += "windows    $($os.Caption) build $($os.BuildNumber)"
$info += "cpu        $cpu"
$info += "ram        $ram GB"
foreach ($g in $gpu) { $info += "gpu        $($g.Name)  driver $($g.DriverVersion)" }
$info += "folder     $($Path -replace $userRx, '$1user')"
$info += "env        PSOHOOK_MODE=$([Environment]::GetEnvironmentVariable('PSOHOOK_MODE','User'))"
foreach ($n in 'BOGDY_D3D12_DRED','BOGDY_AMD_DRED','LARP_D3D12_DRED','JAXE_D3D12_DRED','LARP_SKIP_PIPELINES','LARP_GUARD_MESH_INDIRECT') {
  $v = [Environment]::GetEnvironmentVariable($n, 'User'); if ($v) { $info += "env        $n=$v" }
}
# which fix files are in each version folder
foreach ($d in ($all | Where-Object Name -eq 'victory-amd.exe' | ForEach-Object DirectoryName | Sort-Object -Unique)) {
  $r = Join-Path $d 'shader-replace-amd'
  $n = if (Test-Path $r) { (Get-ChildItem $r -Filter '*.pixel.dxil').Count } else { 0 }
  $h = Test-Path (Join-Path $d 'mods\psohook.dll')
  $info += "install    $($d -replace $userRx, '$1user'): psohook=$h, replacement pixel shaders=$n"
}
$info += ''
$info += 'files:'
$info += ($picked | ForEach-Object { '  ' + ($_.FullName -replace $userRx, '$1user') + "  ($([int]($_.Length/1KB)) KB, $($_.LastWriteTime))" })
$info | Set-Content (Join-Path $work 'system-info.txt') -Encoding UTF8

$zip = Join-Path ([Environment]::GetFolderPath('Desktop')) "rdna3-logs-$stamp.zip"
Compress-Archive -Path "$work\*" -DestinationPath $zip -Force
Remove-Item $work -Recurse -Force
Write-Host ''
Write-Host "Done: $zip" -ForegroundColor Green
Write-Host "$i files. Attach this zip to your issue."
Read-Host 'Press Enter to close' | Out-Null
