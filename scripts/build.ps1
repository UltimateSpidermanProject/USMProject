# Builds USMProject from Windows through WSL. Same arguments as build.sh:
#   powershell -ExecutionPolicy Bypass -File scripts\build.ps1 [deps|tests|windows|all] [filter]
# -Distro picks a WSL distribution other than the default one.
param([ValidateSet('deps', 'tests', 'windows', 'all')][string]$Mode = 'all', [string]$Filter = '', [string]$Distro = '')
$root = (Resolve-Path "$PSScriptRoot\..").Path
if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
  Write-Host 'WSL is needed to build from Windows: run "wsl --install -d Ubuntu-22.04" once. See docs\BUILDING.md.'
  exit 3
}
$pick = @(); if ($Distro) { $pick = @('-d', $Distro) }
if ($root -notmatch '^([A-Za-z]):\\') { Write-Host "Clone the repository on a local drive (it is in $root)."; exit 3 }
$linux = '/mnt/' + $root.Substring(0, 1).ToLower() + $root.Substring(2).Replace('\', '/')
$set = @()
foreach ($name in 'CLEAN', 'JOBS', 'SHARDS', 'OBJ', 'OUT') {
  $value = [Environment]::GetEnvironmentVariable($name); if ($value) { $set += "$name=$value" }
}
if ($env:OPENUSM_GAME -match '^([A-Za-z]):\\') {
  $set += 'OPENUSM_GAME=/mnt/' + $env:OPENUSM_GAME.Substring(0, 1).ToLower() + $env:OPENUSM_GAME.Substring(2).Replace('\', '/')
}
$tail = @(); if ($Filter) { $tail = @($Filter) }
& wsl.exe @pick -- env @set bash "$linux/scripts/build.sh" $Mode @tail
exit $LASTEXITCODE
