# Copies the FreeCharacterSwitch mod (native only: dlls/main.dll) into the game's UE4SS Mods folder.
# The game must be closed to replace the DLL. Debug mode is off by default: -Debug creates debug.txt (End key
# toggles the mod, and every switch attempt is traced in UE4SS.log); -NoDebug removes it.
param(
  [string]$GameDir = 'C:\Program Files (x86)\Steam\steamapps\common\DragonSword  Awakening',
  [switch]$Debug,
  [switch]$NoDebug,
  [string]$BuildDir = (Join-Path $PSScriptRoot "..\native\build")
)
$ErrorActionPreference = 'Stop'
$mods = Join-Path $GameDir 'DS\Binaries\Win64\ue4ss\Mods'
if (-not (Test-Path $mods)) { throw "UE4SS Mods folder not found: $mods (is UE4SS installed?)" }
$dst = Join-Path $mods 'FreeCharacterSwitch'
New-Item -ItemType Directory -Force (Join-Path $dst 'dlls') | Out-Null
if (-not (Test-Path (Join-Path $dst 'enabled.txt'))) { New-Item -ItemType File (Join-Path $dst 'enabled.txt') | Out-Null }
if ($Debug -and -not (Test-Path (Join-Path $dst 'debug.txt'))) { New-Item -ItemType File (Join-Path $dst 'debug.txt') | Out-Null; Write-Host 'Debug log on' }
if ($NoDebug) { Remove-Item (Join-Path $dst 'debug.txt') -ErrorAction SilentlyContinue; Write-Host 'Debug log off' }

$dll = Get-ChildItem $BuildDir -Recurse -Filter 'main.dll' -ErrorAction SilentlyContinue |
       Where-Object { $_.FullName -match 'Game__Shipping__Win64' } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$target = Join-Path $dst 'dlls\main.dll'
if (-not $dll) {
  throw 'No built DLL in native\build: build the native part first (see native\CMakeLists.txt)'
} elseif ((Test-Path $target) -and ((Get-FileHash $target).Hash -eq (Get-FileHash $dll.FullName).Hash)) {
  Write-Host 'Native part already up to date'
} elseif (Get-Process DSClient-Win64-Shipping -ErrorAction SilentlyContinue) {
  Write-Warning 'The game is running: close it, then run this again'
} else {
  Copy-Item $dll.FullName $target -Force
  Write-Host "Installed $target"
}
