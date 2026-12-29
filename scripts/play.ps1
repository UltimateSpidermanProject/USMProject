# Starts the game.   scripts\play.ps1 [original|remaster]
param([string]$Edition = '')
. "$PSScriptRoot\game.ps1"
$exe = Join-Path $OpenUsmRoot 'build\windows\asset_viewer_win32.exe'
if (-not [IO.File]::Exists($exe)) {
  Write-Host '  The game is not built yet: double-click BUILD.bat.'
  Write-Host '  Falta compilar el juego: doble clic en BUILD.bat.'
  exit 1
}
$game = Find-Game
if (-not $game) {
  Write-Host '  Your copy of the game was not found: drop its folder on "SETUP - drop your game folder here.bat".'
  Write-Host '  No se encontro tu copia del juego: solta su carpeta sobre "SETUP - drop your game folder here.bat".'
  exit 1
}
$mods = Join-Path $OpenUsmRoot 'USMProject\mods'
$legacy = Join-Path $OpenUsmRoot 'openusm\mods'
if (![IO.Directory]::Exists($mods) -and [IO.Directory]::Exists($legacy)) { $mods = $legacy }
[void][IO.Directory]::CreateDirectory($mods)
$remaster = [IO.File]::Exists((Join-Path $OpenUsmRoot 'USMProject\tools\remaster_viewer.inl'))
$choice = if ($Edition -eq 'original') { '--retail-ui --picture 0 ' } elseif ($Edition -eq 'remaster' -and $remaster) { '--remaster-ui --picture 3 ' } else { '' }
$line = '--game "{0}" {1}--dev-menu --mods-dir "{2}"' -f [IO.Path]::Combine($game, 'Data\packs\pc'), $choice, $mods
if ($env:OPENUSM_DRY_RUN) { Write-Host $line; exit 0 }
Start-Process -FilePath $exe -ArgumentList $line -WorkingDirectory ([IO.Path]::GetDirectoryName($exe))
