# Finds the player's copy of the game. Used by the other scripts:  . "$PSScriptRoot\game.ps1"
# The folder of the game is the one that contains Data\packs.
$OpenUsmRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$OpenUsmGameFile = Join-Path $OpenUsmRoot 'game_folder.txt'

function Test-GameFolder([string]$Folder) {
  if (-not $Folder) { return $false }
  try { return [IO.File]::Exists([IO.Path]::Combine($Folder, 'Data\packs\amalga_PC.PAK')) } catch { return $false }
}

# In this order: OPENUSM_GAME, the folder saved by SETUP, pc\, a folder inside pc\.
function Find-Game {
  $places = @($env:OPENUSM_GAME)
  if ([IO.File]::Exists($OpenUsmGameFile)) { $places += [IO.File]::ReadAllText($OpenUsmGameFile).Trim() }
  $pc = Join-Path $OpenUsmRoot 'pc'
  $places += $pc
  if ([IO.Directory]::Exists($pc)) { $places += [IO.Directory]::GetDirectories($pc) }
  foreach ($place in $places) { if (Test-GameFolder $place) { return $place } }
  return ''
}

# From whatever was dropped: the folder of the game, one that contains it, or something inside it.
function Resolve-GameFolder([string]$Item) {
  if (-not $Item) { return '' }
  try { $item = [IO.Path]::GetFullPath($Item.Trim().Trim('"')) } catch { return '' }
  $folder = if ([IO.File]::Exists($item)) { [IO.Path]::GetDirectoryName($item) } else { $item }
  if (-not [IO.Directory]::Exists($folder)) { return '' }
  $up = $folder
  for ($i = 0; $i -lt 5 -and $up; $i++) {
    if (Test-GameFolder $up) { return $up.TrimEnd('\') + $(if ($up -match '^[A-Za-z]:\\?$') { '\' }) }
    $up = [IO.Path]::GetDirectoryName($up)
  }
  try { foreach ($inside in [IO.Directory]::GetDirectories($folder)) { if (Test-GameFolder $inside) { return $inside } } } catch { }
  return ''
}

# What is missing in a copy of the game. An empty list means that it is complete.
function Get-GameProblems([string]$Folder) {
  $packs = [IO.Path]::Combine($Folder, 'Data\packs\pc')
  foreach ($name in 'Data\packs\pc\GAME.PCPACK', 'Data\packs\pc\CITY_ARENA.PCPACK', 'Data\packs\pc\SPIDERMANLOGO.PCPACK',
    'Data\packs\pc\string_hash_dictionary.txt', 'Data\usm_lte.usm', 'binkw32.dll') {
    if (-not [IO.File]::Exists([IO.Path]::Combine($Folder, $name))) { $name }
  }
  foreach ($name in 'Data\Sound', 'Data\movies') { if (-not [IO.Directory]::Exists([IO.Path]::Combine($Folder, $name))) { "$name\" } }
  if ([IO.Directory]::Exists($packs)) {
    $count = [IO.Directory]::GetFiles($packs, '*.PCPACK').Length
    if ($count -lt 600) { "Data\packs\pc\*.PCPACK ($count / 618)" }
  }
}
