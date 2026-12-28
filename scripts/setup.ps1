# SETUP: remembers where the player's copy of the game is. It never changes, moves or deletes anything in it.
#   powershell -ExecutionPolicy Bypass -File scripts\setup.ps1 [folder] [-Copy]     -Copy: copy it into pc\ as well
param([string]$Folder = '', [switch]$Copy)
. "$PSScriptRoot\game.ps1"
$interactive = $env:OPENUSM_SETUP -eq '1'

function Say([string]$English, [string]$Spanish, [string]$Color = 'Gray') {
  Write-Host "  $English" -ForegroundColor $Color
  Write-Host "  $Spanish" -ForegroundColor $Color
  Write-Host ''
}
function Leave([int]$Code) {
  if ($interactive) { Write-Host '  Press Enter to close.  /  Enter para cerrar.'; [void][Console]::ReadLine() }
  exit $Code
}
function Select-Folder {
  Add-Type -AssemblyName System.Windows.Forms
  $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
  $dialog.Description = 'Ultimate Spider-Man (PC): the folder that contains USM.exe and Data  /  la carpeta que contiene USM.exe y Data'
  $dialog.ShowNewFolderButton = $false
  $owner = New-Object System.Windows.Forms.Form -Property @{ TopMost = $true }
  if ($dialog.ShowDialog($owner) -eq 'OK') { return $dialog.SelectedPath }
  return ''
}
# What was dropped on the .bat. Windows does not quote a path such as D:\Games&Co, so the
# command line of the console is used before the first argument, which would be cut.
function Get-Dropped {
  $found = @()
  if ($env:OPENUSM_RAW -match '(?i)drop your game folder here\.bat"?\s+(.+?)\s*$') {
    $rest = $Matches[1]
    if ($rest -match '^"([^"]+)"') { $found += $Matches[1] }
    $rest = $rest.TrimEnd('"')
    $found += $rest
    $found += ($rest -split ' (?=[A-Za-z]:\\)')[0]
  }
  $found += $env:OPENUSM_ARG
  foreach ($item in $found) { if ($item -and ([IO.Directory]::Exists($item) -or [IO.File]::Exists($item))) { return $item } }
  return ($found | Where-Object { $_ } | Select-Object -First 1)
}

Write-Host ''
Write-Host '  USMProject' -ForegroundColor Red
Write-Host ''
if (-not $Folder) { $Folder = Get-Dropped }
if (-not $Folder) {
  $now = Find-Game
  if ($now) { Say "Now using: $now" "Ahora se usa: $now" 'Green' }
  Say 'Drag the folder of your own copy of Ultimate Spider-Man (PC) and drop it on this file.' `
      'Solta la carpeta de tu propia copia de Ultimate Spider-Man (PC) sobre este archivo.' 'White'
  if (-not $interactive) { exit 2 }
  Write-Host '  1  Choose the folder in a window          /  Elegir la carpeta en una ventana'
  Write-Host '  2  Choose it and copy it into pc\ (1.6 GB) /  Elegirla y copiarla a pc\ (1,6 GB)'
  Write-Host '     Enter: close                            /  Enter: cerrar'
  $answer = [Console]::ReadLine()
  if ($answer -eq '2') { $Copy = $true } elseif ($answer -ne '1') { exit 0 }
  $Folder = Select-Folder
  if (-not $Folder) { exit 0 }
}

$game = Resolve-GameFolder $Folder
if (-not $game) {
  Say "The PC game was not found in: $Folder" "No se encontro el juego de PC en: $Folder" 'Red'
  $other = $false
  try { $other = @(Get-ChildItem -LiteralPath $Folder -Recurse -Depth 4 -File -ErrorAction SilentlyContinue |
      Where-Object { $_.Extension -match '^\.(iso|xbe|PS2PACK|XBPACK|GCPACK|gcm)$' } | Select-Object -First 1).Count -gt 0 } catch { }
  if ($other) { Say 'That looks like a console version. USMProject needs the PC one.' 'Eso parece una version de consola. USMProject necesita la de PC.' 'Yellow' }
  Say 'It is the folder that contains USM.exe and Data. If it only has an installer, install the game first.' `
      'Es la carpeta que contiene USM.exe y Data. Si solo tiene un instalador, instala primero el juego.'
  Leave 1
}
$problems = @(Get-GameProblems $game)
if ($problems.Count) {
  Say "This copy is incomplete: $game" "Esta copia esta incompleta: $game" 'Red'
  Write-Host '  Missing / Falta:'
  $problems | ForEach-Object { Write-Host "    $_" }
  Write-Host ''
  Leave 1
}
if ($Copy) {
  $target = Join-Path $OpenUsmRoot 'pc\Ultimate Spider-Man'
  if ($game -ne $target) {
    if ([IO.Directory]::Exists($target)) { Say "There is already something in $target" "Ya hay algo en $target" 'Red'; Leave 1 }
    Say "Copying to $target ..." "Copiando a $target ..."
    & robocopy.exe $game.TrimEnd('\') $target /E /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8 -or @(Get-GameProblems $target).Count) { Say 'The copy failed. Is the disk full?' 'La copia fallo. Hay lugar en el disco?' 'Red'; Leave 1 }
    $game = $target
  }
}
try { [IO.File]::WriteAllText($OpenUsmGameFile, $game) } catch {
  Say "Could not write $OpenUsmGameFile. Move the project to a folder of yours, such as Documents." `
      "No se pudo escribir $OpenUsmGameFile. Move el proyecto a una carpeta tuya, como Documentos." 'Red'
  Leave 1
}
Say "Game found: $game" "Juego encontrado: $game" 'Green'
if ([IO.File]::Exists((Join-Path $OpenUsmRoot 'build\windows\asset_viewer_win32.exe'))) {
  Say 'Ready: double-click Play.cmd.' 'Listo: doble clic en Play.cmd.' 'White'
} else {
  Say 'Now double-click BUILD.bat.' 'Ahora doble clic en BUILD.bat.' 'White'
}
Leave 0
