# Runs dmcr.exe from game\ on a hidden desktop of its own (tools/deskrun.c): nothing appears on the user's screen,
# the real mouse and keyboard are untouched, the game is silent (CS_MUTE).
# Our ddraw.dll saves the frames it shows to game\shots every -ShotsEvery seconds (CS_SHOTS); the log is
# game\ddraw_log.txt, printed at the end. Input: -Script "6:click 512,300;9:key 27" (CS_TEST_SCRIPT, seconds after
# the first display mode, virtual screen coordinates: click / rclick / move x,y, key <vk>, text abc, altenter,
# deactivate, activate).
# Usage: powershell -File tools/run_test.ps1 [-Seconds 40] [-ShotsEvery 2] [-LogLevel 2] [-Script "..."]
#        [-Ini "display.mode=window;display.game_resolution=1920x1080"] [-ModeDat "1920 1080 0 0 0 0 50 5 1 2"]
#        [-Extra @{CS_X="1"}] [-WinShots 5] [-Game dist\Cossacks] [-Sound]
param([int]$Seconds = 40, [int]$ShotsEvery = 2, [int]$LogLevel = 2, [string]$Ini = "", [hashtable]$Extra = @{},
      [int]$WinShots = 0, [string]$Script = "", [string]$ModeDat = "", [switch]$Sound, [string]$Game = "game")

$root = Split-Path -Parent $PSScriptRoot
$dir = Join-Path $root $Game
$deskrun = Join-Path $root "wrapper\build\Release\deskrun.exe"
$out = Join-Path $root "scratch\test"
New-Item -ItemType Directory -Force $out | Out-Null
if (Get-Process dmcr -ErrorAction SilentlyContinue) { Write-Error "Cossacks is already running"; exit 1 }

Remove-Item (Join-Path $dir "shots\*") -ErrorAction SilentlyContinue
$env:CS_LOG_LEVEL = $LogLevel
$env:CS_SHOTS = $ShotsEvery
$env:CS_TEST_INPUT = "1"
$env:CS_TEST_SCRIPT = $Script
$env:CS_MUTE = if ($Sound) { "0" } else { "1" }
# the game on the hidden desktop must never hold the user's cursor (ClipCursor is session-wide)
$env:CS_CAPTURE = "0"
foreach ($k in $Extra.Keys) { Set-Item "env:$k" $Extra[$k] }

$iniPath = Join-Path $dir "CossacksRevived.ini"
$iniBackup = Get-Content $iniPath -Raw
$modePath = Join-Path $dir "mode.dat"
$modeBackup = if (Test-Path $modePath) { Get-Content $modePath -Raw } else { $null }
if ($ModeDat) { Set-Content $modePath $ModeDat }
foreach ($set in ($Ini -split ';' | Where-Object { $_ })) {
    # "section.key=value"
    $sk, $value = $set -split '=', 2
    $section, $key = $sk -split '\.', 2
    $lines = Get-Content $iniPath
    $in = $false; $done = $false
    $lines = foreach ($l in $lines) {
        if ($l -match '^\[(.+)\]') { $in = $matches[1] -eq $section }
        if ($in -and -not $done -and $l -match "^$key=") { "$key=$value"; $done = $true } else { $l }
    }
    Set-Content $iniPath $lines
}

Remove-Item (Join-Path $out "win_*.bmp") -ErrorAction SilentlyContinue
& $deskrun $Seconds $WinShots $out (Join-Path $dir "dmcr.exe")
"exit code $LASTEXITCODE"
Set-Content $iniPath $iniBackup -NoNewline
if ($ModeDat) { if ($null -ne $modeBackup) { Set-Content $modePath $modeBackup -NoNewline } else { Remove-Item $modePath } }
foreach ($k in $Extra.Keys) { Remove-Item "env:$k" }
"--- ddraw_log.txt"
Get-Content (Join-Path $dir "ddraw_log.txt") -Tail 120
"--- shots"
Get-ChildItem (Join-Path $dir "shots") -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Name
