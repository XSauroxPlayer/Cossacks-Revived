# Builds dist\Cossacks-Revived.zip, a patch for the player's own copy of the game (run build.bat and
# tools\build.py first).
#
# The zip never contains the game: no exe, no ALL.GSC, no music, movies or language packs. It holds our ddraw.dll,
# dplayx.dll, the launcher Cossacks.exe and the default ini for the European Wars folder, the same DLLs and ini for
# the expansion folders ArtOfWar\ and BackToWar\ with our Italian translation (lang\it\mods.gs1), the readme and
# the license. The build fails if any of them is missing.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$game = Join-Path $root 'game'
$build = Join-Path $root 'wrapper\build'
$dist = Join-Path $root 'dist'
$zip = Join-Path $dist 'Cossacks-Revived.zip'
$sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe'

# path in the zip -> file it comes from
$files = [ordered]@{
    'ddraw.dll'           = Join-Path $build 'ddraw\Release\ddraw.dll'
    'dplayx.dll'          = Join-Path $build 'dplayx\Release\dplayx.dll'
    'Cossacks.exe'        = Join-Path $build 'launcher\Release\Cossacks.exe'
    'CossacksRevived.ini' = Join-Path $root 'wrapper\CossacksRevived.ini'
    'README-Revived.txt'  = Join-Path $root 'docs\README-Revived.txt'
    'LICENSE-Revived.txt' = Join-Path $root 'LICENSE'
}
foreach ($exp in 'ArtOfWar', 'BackToWar') {
    $files["$exp\ddraw.dll"] = $files['ddraw.dll']
    $files["$exp\dplayx.dll"] = $files['dplayx.dll']
    $files["$exp\CossacksRevived.ini"] = $files['CossacksRevived.ini']
    $files["$exp\lang\it\mods.gs1"] = Join-Path $game "$exp\lang\it\mods.gs1"
}
$missing = $files.Values | Where-Object { -not (Test-Path -LiteralPath $_) } | Sort-Object -Unique
if ($missing) { throw "missing: $($missing -join ', ')" }
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

$stage = Join-Path $dist 'stage'
if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
foreach ($f in $files.Keys) {
    $to = Join-Path $stage $f
    New-Item -ItemType Directory -Force (Split-Path $to -Parent) | Out-Null
    Copy-Item -LiteralPath $files[$f] $to
}

if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Push-Location $stage
try {
    & $sevenZip a -tzip -mx=9 $zip '*' | Out-Null
    if ($LASTEXITCODE) { throw "7-Zip failed ($LASTEXITCODE)" }
} finally { Pop-Location }
Remove-Item -LiteralPath $stage -Recurse -Force

$item = Get-Item $zip
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
"{0}  {1:N0} bytes  SHA-256 {2}" -f $item.Name, $item.Length, $hash
