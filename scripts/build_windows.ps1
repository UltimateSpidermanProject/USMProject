# BUILD.bat: builds everything on Windows with Microsoft's C++ tools. No WSL and no game data needed.
#   scripts\build_windows.ps1 [all]      all: also the unit tests and the command-line tools
# Result in build\windows and modtool\bin; log in build\build.log; CLEAN=1 starts over; JOBS=n limits the parallel jobs.
param([string]$What = '')
[Threading.Thread]::CurrentThread.CurrentUICulture = [Globalization.CultureInfo]::GetCultureInfo('en-US')
$env:VSLANG = '1033'
if ($What -notin '', 'all') {
  Write-Host 'Usage: BUILD.bat [all]' -ForegroundColor Red
  exit 1
}
. "$PSScriptRoot\game.ps1"
$ErrorActionPreference = 'Stop'
$build = Join-Path $OpenUsmRoot 'build'; $out = "$build\windows"; $log = "$build\build.log"
$wingetId = 'Microsoft.VisualStudio.2022.BuildTools'; $wingetVersion = '17.14.47'
$clock = [Diagnostics.Stopwatch]::StartNew()

# PowerShell's default error report uses the Windows display language.
trap {
  $cause = $_.Exception.GetBaseException()
  $line = $_.InvocationInfo.ScriptLineNumber
  $message = "Unexpected $($cause.GetType().Name) in build_windows.ps1 at line $line."
  if ($cause -is [IO.IOException] -and ($cause.HResult -band 0xffff) -in 32, 33) {
    $message = 'A build file is in use. Close any running game, launcher, mod manager or tests and try again.'
  }
  Write-Host "  BUILD FAILED: $message" -ForegroundColor Red
  try {
    [IO.File]::AppendAllText($log, "$($_.Exception)`r`n$($_.InvocationInfo.PositionMessage)`r`n")
    Write-Host "  Full log: $log" -ForegroundColor Yellow
  } catch { Write-Host '  Could not write the build log. Check folder permissions and free disk space.' }
  exit 1
}

function Write-BuildMessage([string]$Message, [string]$Color = 'White') {
  Write-Host "  $Message" -ForegroundColor $Color
  Write-Host ''
}
function Stop-Build([string]$Message) {
  Write-Host ''
  Write-BuildMessage "BUILD FAILED: $Message" 'Red'
  if (Test-Path -LiteralPath $log) {
    # Ninja can fail before cl.exe starts. Include its reason and localized MSVC errors.
    $errors = Select-String -LiteralPath $log -Encoding UTF8 -Pattern '^ninja: (?:fatal: |error: )|^CMake Error|\berror\b.*\b(?:C|D|LNK|RC|MSB|CS)\d{4,5}\b' |
      Select-Object -Last 8
    if ($errors) {
      foreach ($entry in $errors) { Write-Host "    $($entry.Line) (log line $($entry.LineNumber))" }
    } else {
      Get-Content -LiteralPath $log -Encoding UTF8 -Tail 8 | ForEach-Object { Write-Host "    $_" }
    }
    Write-BuildMessage "Full log: $log" 'Yellow'
  }
  exit 1
}

# ---- Tools ---------------------------------------------------------------------------------------
function Find-Tools {
  $where = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  if (-not (Test-Path -LiteralPath $where)) { return $null }
  $found = & $where -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
  if (-not $found) { return $null }
  $tools = @{ Root = $found; Vars = "$found\VC\Auxiliary\Build\vcvarsall.bat"; Csc = "$found\MSBuild\Current\Bin\Roslyn\csc.exe" }
  foreach ($pair in @('Cmake', 'cmake.exe', 'CMake\bin'), @('Ninja', 'ninja.exe', 'Ninja')) {
    $own = "$found\Common7\IDE\CommonExtensions\Microsoft\CMake\$($pair[2])\$($pair[1])"
    if (Test-Path -LiteralPath $own) { $tools[$pair[0]] = $own; continue }
    $other = Get-Command $pair[1] -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $other) { return $null }
    $tools[$pair[0]] = $other.Source
  }
  if (-not (Test-Path -LiteralPath $tools.Vars)) { return $null }
  return $tools
}

Write-Host ''
Write-Host '  OpenUSM' -ForegroundColor Red
Write-Host ''
$tools = Find-Tools
if (-not $tools) {
  Write-BuildMessage 'OpenUSM needs the free Microsoft C++ Build Tools.' 'Yellow'
  Write-Host '  1  Install with winget. This requires permission, a 2 GB download and about 7 GB of free disk space.'
  Write-Host '  2  Download the installer from https://visualstudio.microsoft.com/visual-cpp-build-tools/'
  Write-Host '     Select "Desktop development with C++" and run BUILD.bat again after installation.'
  Write-Host ''
  if ($env:OPENUSM_NO_PAUSE) { exit 3 }
  Write-Host '  Type 1 and press Enter to install, or press Enter to cancel.'
  $answer = [Console]::ReadLine()
  if ($answer -ne '1') { exit 3 }
  if (-not (Get-Command winget.exe -ErrorAction SilentlyContinue)) { Stop-Build 'winget was not found. Use option 2.' }
  # winget checks the SHA-256 of the installer against the one published for this version.
  & winget.exe install --id $wingetId --version $wingetVersion --exact --source winget `
    --override '--passive --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended'
  $tools = Find-Tools
  if (-not $tools) { Stop-Build 'The tools were not installed. Restart Windows and try again, or use option 2.' }
}

# The environment that vcvarsall.bat prepares for one kind of program.
function Get-ToolEnvironment([string]$Kind) {
  $file = "$build\env-$Kind.cmd"
  [IO.File]::WriteAllText($file, "@echo off`r`ncall `"$($tools.Vars)`" $Kind >nul 2>&1 || exit /b 1`r`nset`r`n", (New-Object Text.UTF8Encoding $false))
  # "cmd /u" writes Unicode, and a window of its own keeps the code page of this one.
  $start = New-Object Diagnostics.ProcessStartInfo $env:ComSpec, "/u /d /c .\env-$Kind.cmd"
  $start.WorkingDirectory = $build; $start.UseShellExecute = $false; $start.CreateNoWindow = $true
  $start.RedirectStandardOutput = $true; $start.StandardOutputEncoding = [Text.Encoding]::Unicode
  $process = [Diagnostics.Process]::Start($start)
  $lines = $process.StandardOutput.ReadToEnd() -split "`r?`n"
  $process.WaitForExit()
  if ($process.ExitCode -or $lines.Length -lt 10) { Stop-Build "vcvarsall could not set up the $Kind compiler environment." }
  $set = @{}
  foreach ($line in $lines) { $at = $line.IndexOf('='); if ($at -gt 0) { $set[$line.Substring(0, $at)] = $line.Substring($at + 1) } }
  return $set
}
$original = @{}; foreach ($item in Get-ChildItem Env:) { $original[$item.Name] = $item.Value }
function Use-ToolEnvironment([string]$Kind) {
  foreach ($name in $original.Keys) { [Environment]::SetEnvironmentVariable($name, $original[$name]) }
  $set = Get-ToolEnvironment $Kind
  foreach ($name in $set.Keys) { [Environment]::SetEnvironmentVariable($name, $set[$name]) }
  $env:VSLANG = '1033'  # messages in English: Ninja reads one of them
}
# Runs a program, keeps everything in the log and shows the progress of Ninja on one line.
function Invoke-Logged([string]$Program, [string[]]$Arguments) {
  $script:ninjaLoadFailed = $false
  $writer = New-Object IO.StreamWriter($log, $true, (New-Object Text.UTF8Encoding $false))
  $writer.WriteLine("> $Program $($Arguments -join ' ')")
  $kept = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  try {
    & $Program @Arguments 2>&1 | ForEach-Object {
      $line = "$_"; $writer.WriteLine($line)
      if ($line -match '^\s*ninja: error: .*loading .*?(?:rules|build)\.ninja') {
        $script:ninjaLoadFailed = $true
      } elseif ($line -match '^\[(\d+)/(\d+)\]') {
        $done = [int]$Matches[1]; $all = [int]$Matches[2]
        Write-Host ("`r    {0,3}%  {1}/{2}  {3:mm\:ss}   " -f [int](100 * $done / $all), $done, $all, $clock.Elapsed) -NoNewline
      }
    }
    return $LASTEXITCODE
  } finally { $ErrorActionPreference = $kept; $writer.Dispose(); Write-Host '' }
}

if ($env:CLEAN -eq '1' -and (Test-Path -LiteralPath "$build\obj-win")) { Remove-Item -LiteralPath "$build\obj-win" -Recurse -Force }
[void][IO.Directory]::CreateDirectory($out)
[IO.File]::WriteAllText($log, "OpenUSM $(Get-Date -Format s)`r`n$($tools.Root)`r`n")
# The compilers fail with some names, such as "D:\Games & more", and with very long ones: the project
# is then seen through a drive letter, which is taken away at the end.
$work = $OpenUsmRoot.TrimEnd('\'); $drive = ''
if ($work -notmatch '^[A-Za-z]:[\w \\.+-]*$' -or $work -match '[^\x20-\x7e]' -or $work.Length -gt 100) {
  $kept = "$build\drive.txt"
  $free = @('XWVUTSRQPONMLKJIHG'.ToCharArray() | ForEach-Object { "${_}:" } | Where-Object { -not [IO.Directory]::Exists("$_\") })
  $last = if ([IO.File]::Exists($kept)) { [IO.File]::ReadAllText($kept).Trim() } else { '' }
  $drive = if ($free -contains $last) { $last } else { $free | Select-Object -First 1 }
  if (-not $drive) { Stop-Build 'No drive letter is available for this path. Move the project to a short path such as C:\Games\OpenUSM.' }
  if ($drive -ne $last -and (Test-Path -LiteralPath "$build\obj-win")) { Remove-Item -LiteralPath "$build\obj-win" -Recurse -Force }
  [IO.File]::WriteAllText($kept, $drive)
  & subst.exe $drive $work
  if (-not [IO.Directory]::Exists("$drive\openusm")) { Stop-Build 'Could not map this folder. Move the project to a short path such as C:\Games\OpenUSM.' }
  $work = $drive
}
try {
$obj = "$work\build\obj-win"
[void][IO.Directory]::CreateDirectory("$obj\bridge")
if (Get-Process asset_viewer_win32, OpenUSMMods -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($OpenUsmRoot, 'OrdinalIgnoreCase') }) {
  Stop-Build 'Close the game and mod manager running from this folder and try again.'
}
$free = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
$jobs = if ($env:JOBS) { [int]$env:JOBS } else { [Math]::Max(1, [Math]::Min([Environment]::ProcessorCount, [int]($free / 0.8))) }

function Test-NinjaManifest {
  foreach ($file in "$obj\build.ninja", "$obj\CMakeFiles\rules.ninja") {
    $info = [IO.FileInfo]::new($file)
    if (-not $info.Exists -or $info.Length -eq 0) { return $false }
  }
  return $true
}

Write-BuildMessage '[1/4] Preparing the build'
Use-ToolEnvironment 'x64'
$iconPath=''
if ($env:OPENUSM_GAME_ICON) {
  if (!(Test-Path -LiteralPath $env:OPENUSM_GAME_ICON -PathType Leaf)) { Stop-Build 'OPENUSM_GAME_ICON must point to an existing .ico file.' }
  $iconPath=(Get-Item -LiteralPath $env:OPENUSM_GAME_ICON).FullName
  $env:OPENUSM_GAME_ICON=$iconPath
  $original['OPENUSM_GAME_ICON']=$iconPath
} else {
  $gameForIcon=Find-Game
  if ($gameForIcon -and [IO.File]::Exists("$gameForIcon\GameIcon.ico")) { $iconPath=Join-Path $gameForIcon 'GameIcon.ico' }
}
$configure = @('-S', "$work\openusm", '-B', $obj, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$($tools.Ninja)",
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl', '-DOPENUSM_VULKAN=ON', "-DOPENUSM_GAME_ICON=$iconPath")
$targets = if ($What -eq 'all') { @() } else { @('--target', 'asset_viewer_win32', 'usm_anim', 'pack_texture', 'pack_model') }
for ($attempt = 1; $attempt -le 2; $attempt++) {
  # CMake can report success with an incomplete pair of Ninja files. Also
  # handle a file becoming unavailable between this check and Ninja opening it.
  if (Invoke-Logged $tools.Cmake $configure) {
    if (-not $ninjaLoadFailed) { Stop-Build 'Could not configure the project.' }
  } elseif (Test-NinjaManifest) {
    Write-BuildMessage '[2/4] Building the game. The last file can take several minutes to compile.'
    if (-not (Invoke-Logged $tools.Cmake (@('--build', $obj, '-j', "$jobs") + $targets))) { break }
    if (-not $ninjaLoadFailed) { Stop-Build 'Could not build the game.' }
  }
  if ($attempt -eq 2) {
    Stop-Build 'Cannot read build.ninja or CMakeFiles\rules.ninja after retrying. Close other builds and extract the ZIP into a new writable folder.'
  }
  $retry = 'Ninja build files are missing or unreadable. Regenerating them once...'
  Write-BuildMessage $retry 'Yellow'
  [IO.File]::AppendAllText($log, $retry + [Environment]::NewLine)
  Start-Sleep -Milliseconds 500
}

Write-BuildMessage '[3/4] Building the movie helper'
Use-ToolEnvironment 'x64_x86'  # the decoder that comes with the game has 32 bits
# A trailing backslash in a quoted /Fo directory can escape the closing quote in Windows PowerShell.
$bridgeArgs = @('/nologo', '/std:c++17', '/O2', '/MT', '/EHsc', '/utf-8', '/DNOMINMAX', '/DUNICODE', '/D_UNICODE',
    "/Fo$obj\bridge\movie_bridge32.obj", "/Fe$obj\bridge\movie_bridge32.exe",
    "$work\openusm\tools\movie_bridge32.cpp", '/link', '/SUBSYSTEM:WINDOWS', 'shell32.lib', 'user32.lib')
if ($iconPath) {
  $resource = "$obj\bridge\OpenUSM.res"
  if (Invoke-Logged 'rc.exe' @('/nologo', '/fo', $resource, "$obj\OpenUSM.rc")) { Stop-Build 'Could not compile the movie helper icon.' }
  $bridgeArgs += $resource
}
if (Invoke-Logged 'cl.exe' $bridgeArgs) {
  Stop-Build 'Could not build the movie helper.'
}
foreach ($name in $original.Keys) { [Environment]::SetEnvironmentVariable($name, $original[$name]) }
Copy-Item -Path "$([Management.Automation.WildcardPattern]::Escape($obj))\*.exe", "$([Management.Automation.WildcardPattern]::Escape($obj))\*.dll" -Destination $out -Force
Copy-Item -LiteralPath "$obj\bridge\movie_bridge32.exe" -Destination $out -Force
Copy-Item -LiteralPath "$obj\licenses" -Destination $out -Recurse -Force

Write-BuildMessage '[4/4] Building the mod manager and launcher'
if (Invoke-Logged 'powershell.exe' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$work\modtool\build.ps1", '-Compiler', $tools.Csc)) {
  Stop-Build 'Could not build the mod manager. The game compiled successfully. You can run Play.cmd.'
}
$iconArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$work\launcher\build.ps1", '-Compiler', $tools.Csc)
$iconGame = Find-Game
if ($iconGame) { $iconArgs += @('-GameRoot', $iconGame) }
if (Invoke-Logged 'powershell.exe' $iconArgs) {
  Stop-Build 'Could not build the launcher (OpenUSM.exe).'
}
} finally { if ($drive) { Set-Location -LiteralPath $PSScriptRoot; & subst.exe $drive /D } }
Write-BuildMessage ('Build completed in {0:h\:mm\:ss}.' -f $clock.Elapsed) 'Green'
if (Find-Game) {
  Write-BuildMessage 'Double-click Play.cmd to play or Mods.cmd to manage mods.'
} else {
  Write-BuildMessage 'Run OpenUSM.exe and select the game folder containing USM.exe and Data.' 'Yellow'
}
exit 0
