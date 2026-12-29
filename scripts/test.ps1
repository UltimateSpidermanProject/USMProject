# Runs the Windows test suite and, when the game is there, the viewer checks.
#   powershell -ExecutionPolicy Bypass -File scripts\test.ps1 [-Only suite,city] [-Game <folder>] [-Campaign]
# Everything runs hidden and with a profile of its own: your saves are not touched.
param([string[]]$Only = @(), [string]$Game = '', [string]$Stage = '', [int]$TimeoutMinutes = 30, [switch]$Campaign)
$Only = @($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
. "$PSScriptRoot\game.ps1"
$root = $OpenUsmRoot
if (-not $Stage) { $Stage = "$root\build\windows" }
if (-not (Test-Path -LiteralPath "$Stage\USMProject_tests.exe")) { Write-Host "Nothing built in $Stage. Run 'BUILD.bat all' first."; exit 3 }
if (-not $Game) { $Game = Find-Game }
$logs = "$Stage\test"; New-Item -ItemType Directory -Force $logs | Out-Null
$packs = ''
if ($Game) {
  $packs = "$Game\Data\packs\pc"
  $env:OPENUSM_CORPUS = $packs; $env:OPENUSM_AMALGAPAK = "$Game\Data\packs\amalga_PC.PAK"
} else {
  Remove-Item Env:OPENUSM_CORPUS, Env:OPENUSM_AMALGAPAK -ErrorAction SilentlyContinue
}
$viewer = 'asset_viewer_win32.exe'
$tests = [ordered]@{
  suite    = @('USMProject_tests.exe', '')
  movies   = @('test_movie_win32.exe', ('"' + $Game + '"'))
  city     = @($viewer, "--city `"$packs`" --city-test --hidden --frames 1500")
  venom    = @($viewer, "--city `"$packs`" --city-test --city-venom --hidden --frames 1500")
  mission  = @($viewer, "--city `"$packs`" --mission-s01 --mission-test --hidden --frames 2")
  cutscene = @($viewer, "--city `"$packs`" --igc S02_IGC1_PACK:S02_Wk_IGC1 --hidden --frames 2")
  frontend = @($viewer, "--game `"$packs`" --frontend-test --hidden --frames 2")
}
if (Test-Path -LiteralPath "$root\USMProject\tools\remaster_viewer.inl") {
  $tests.remaster = @($viewer, "--city `"$packs`" --renderer vulkan --picture 3 --mission-s01 --mission-test --hidden --frames 2")
}
if ($Campaign) { $tests.campaign = @($viewer, "--game `"$packs`" --campaign-test --hidden --frames 2") }  # about 40 minutes
$unknown = @($Only | Where-Object { -not $tests.Contains($_) })
if ($unknown.Count) { Write-Host "Unknown test: $($unknown -join ', '). Known: $($tests.Keys -join ', ')"; exit 2 }
$failed = 0; $skipped = 0
$end = (Get-Date).AddMinutes($(if ($Campaign) { 90 } else { $TimeoutMinutes }))
# Shared graphics and audio devices can change the timing of a scripted probe.
# Run the probes one at a time with independent profile directories.
foreach ($name in $tests.Keys) {
  if ($Only.Count -and $Only -notcontains $name) { continue }
  $exe, $arguments = $tests[$name]
  if ($name -ne 'suite' -and -not $packs) { "{0,-9} SKIPPED (no game data)" -f $name; $skipped++; continue }
  $env:LOCALAPPDATA = "$logs\profiles\$name\local"
  $env:APPDATA = "$logs\profiles\$name\roaming"
  New-Item -ItemType Directory -Force $env:LOCALAPPDATA,$env:APPDATA | Out-Null
  $start = @{ FilePath = "$Stage\$exe"; WorkingDirectory = $Stage; PassThru = $true; WindowStyle = 'Hidden'
    RedirectStandardOutput = "$logs\$name.out"; RedirectStandardError = "$logs\$name.err" }
  if ($arguments) { $start.ArgumentList = $arguments }
  $process = Start-Process @start -ErrorAction Stop; $null = $process.Handle
  $left = [int][Math]::Max(1, ($end - (Get-Date)).TotalMilliseconds)
  if (-not $process.WaitForExit($left)) { $process.Kill(); "{0,-9} STOPPED: too long" -f $name; $failed++; continue }
  $process.WaitForExit()
  $log = if ($name -eq 'suite') { "$logs\$name.out" } else { "$logs\$name.err" }
  "{0,-9} exit={1} {2}" -f $name, $process.ExitCode, (Get-Content -LiteralPath $log -Tail 1)
  if ($process.ExitCode -ne 0) {
    $failed++
    if ($name -eq 'suite') {
      # Each failing test prints its name, then the assertion on the next line.
      Select-String -LiteralPath $log -SimpleMatch '[ FAIL ]' -Context 0,1 | ForEach-Object {
        $_.Line
        $_.Context.PostContext
      }
    }
    Get-Content -LiteralPath "$logs\$name.err" -Tail 20
  }
}
"FAILED=$failed SKIPPED=$skipped (logs: $logs)"
exit $failed
