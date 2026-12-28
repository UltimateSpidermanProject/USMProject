# Windows integration tests for the real build script, using only a tiny CMake project.
# Run from Windows PowerShell or pwsh. Requires the same Visual Studio tools as BUILD.bat.
[CmdletBinding()]
param(
    [string]$SourceRoot,
    [string]$OutputRoot,
    [ValidateSet('recovery','compiler','healthy')][string[]]$Only = @('recovery','compiler','healthy')
)
$ErrorActionPreference = 'Stop'
if (!$SourceRoot) { $SourceRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')) }
if (!$OutputRoot) { $OutputRoot = Join-Path $SourceRoot 'build' }
$source = (Get-Item -LiteralPath (Join-Path $SourceRoot 'scripts\build_windows.ps1')).FullName
$game = (Get-Item -LiteralPath (Join-Path $SourceRoot 'scripts\game.ps1')).FullName
$run = (New-Item -ItemType Directory -Path (Join-Path $OutputRoot ('build-test-' + [Guid]::NewGuid().ToString('N').Substring(0,8)))).FullName
Write-Output "Build fixtures in $run"
# The header test expects a nonzero exit. Keep it local to the child process
# so the GitHub Actions PowerShell wrapper never inherits that exit code.
function Invoke-FixtureBuild([Diagnostics.ProcessStartInfo]$StartInfo, [string]$LogFile) {
    $proc = [Diagnostics.Process]::Start($StartInfo)
    try {
        $stdout = $proc.StandardOutput.ReadToEndAsync()
        $stderr = $proc.StandardError.ReadToEndAsync()
        $proc.WaitForExit()
        $console = $stdout.Result + $stderr.Result
        [IO.File]::WriteAllText($LogFile,$console)
        return $proc.ExitCode
    } finally { $proc.Dispose() }
}
foreach ($scenario in $Only) {
    # Exercise Windows PowerShell quoting of cl.exe arguments for the x86 movie helper.
    $root = Join-Path $run "$scenario path"
    foreach ($dir in 'scripts','openusm\tools','modtool','launcher') {
        [void][IO.Directory]::CreateDirectory((Join-Path $root $dir))
    }
    Copy-Item -LiteralPath $source,$game -Destination "$root\scripts"
    # Only the C# frontends are stubs. Both CMake generators, cl, link, the
    # switch to x86, staging and the build script itself run unchanged.
    foreach ($dir in 'launcher','modtool') {
        'param([string]$Compiler); [IO.File]::WriteAllText("$PSScriptRoot\built.txt",$Compiler)' |
            Set-Content -LiteralPath "$root\$dir\build.ps1" -Encoding Ascii
    }
    @'
cmake_minimum_required(VERSION 3.20)
project(build_fixture LANGUAGES CXX)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/licenses")
file(WRITE "${CMAKE_BINARY_DIR}/licenses/generator.txt" "${CMAKE_GENERATOR}")
add_executable(asset_viewer_win32 main.cpp)
add_executable(pack_model main.cpp)
add_executable(pack_texture main.cpp)
add_library(usm_anim SHARED anim.cpp)
'@ | Set-Content -LiteralPath "$root\openusm\CMakeLists.txt" -Encoding Ascii
    $cpp = if ($scenario -eq 'compiler') { '#error USMPROJECT_EXPECTED_COMPILER_FAILURE' } else { @('#include "fixture.h"', 'int main() { return RESULT; }') }
    Set-Content -LiteralPath "$root\openusm\fixture.h" -Value '#define RESULT 0' -Encoding Ascii
    Set-Content -LiteralPath "$root\openusm\main.cpp" -Value $cpp -Encoding Ascii
    Set-Content -LiteralPath "$root\openusm\anim.cpp" -Value '__declspec(dllexport) int anim() { return 0; }' -Encoding Ascii
    @'
#include <windows.h>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return 0; }
'@ | Set-Content -LiteralPath "$root\openusm\tools\movie_bridge32.cpp" -Encoding Ascii

    # Inject only the observed I/O failure, after each successful CMake run.
    # Use a private PowerShell process so the breakpoint never affects other builds.
    @'
param([string]$Scenario)
$ErrorActionPreference = 'Stop'
$env:JOBS = '2'
$env:OPENUSM_NO_PAUSE = '1'
$env:CLEAN = $env:OPENUSM_GAME = $env:OPENUSM_GAME_ICON = $null
if ($Scenario -eq 'recovery') {
    $global:fixtureRules = [IO.Path]::GetFullPath("$PSScriptRoot\build\obj-win\CMakeFiles\rules.ninja")
    $global:faultCount = 0
    $null = Set-PSBreakpoint -Command Test-NinjaManifest -Action {
        if ($global:faultCount -lt 2 -and [IO.File]::Exists($global:fixtureRules)) {
            $global:faultCount++
            Rename-Item -LiteralPath $global:fixtureRules -NewName "rules.$PID.attempt$global:faultCount"
        }
    }
}
& "$PSScriptRoot\scripts\build_windows.ps1"
exit $LASTEXITCODE
'@ | Set-Content -LiteralPath "$root\run.ps1" -Encoding Ascii
    $start = [Diagnostics.ProcessStartInfo]::new('powershell.exe',('-NoProfile -NonInteractive -ExecutionPolicy Bypass -File .\run.ps1 ' + $scenario))
    $start.WorkingDirectory = $root
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $code = Invoke-FixtureBuild $start "$root\console.txt"
    $console = [IO.File]::ReadAllText("$root\console.txt")
    $log = [IO.File]::ReadAllText("$root\build\build.log")
    $fallback = Test-Path -LiteralPath "$root\build\obj-win-nmake"
    if ($scenario -eq 'compiler') {
        if ($code -eq 0 -or $log -notmatch 'USMPROJECT_EXPECTED_COMPILER_FAILURE' -or $fallback -or $log -match 'NMake Makefiles') {
            throw "Unexpected handling of compiler error in $root. $console"
        }
        Write-Output 'PASS compiler error preserved without NMake retry'
        continue
    }
    if ($code -ne 0) { throw "Build failed in $root. $console" }
    $objDir = if ($fallback) { 'obj-win-nmake' } else { 'obj-win' }
    if ((Get-Item -LiteralPath "$root\build\$objDir\bridge\movie_bridge32.obj").Length -eq 0) {
        throw "Empty movie helper object in $root"
    }
    foreach ($file in 'asset_viewer_win32.exe','usm_anim.dll','pack_model.exe','pack_texture.exe','movie_bridge32.exe') {
        if ((Get-Item -LiteralPath "$root\build\windows\$file").Length -eq 0) { throw "Empty $file in $root" }
    }
    foreach ($dir in 'launcher','modtool') {
        if (!(Test-Path -LiteralPath "$root\$dir\built.txt")) { throw "$dir build skipped" }
    }
    $generator = [IO.File]::ReadAllText("$root\build\windows\licenses\generator.txt")
    if ($scenario -eq 'recovery') {
        if ([regex]::Matches($log,'Cannot read .+rules\.ninja \(FileNotFoundException\)').Count -ne 2) { throw 'Missing fault diagnostics' }
        if (!$fallback -or $generator -ne 'NMake Makefiles') { throw "Expected NMake, got $generator" }
        Write-Output 'PASS two missing rules.ninja files recovered through NMake and staged all outputs'
        # Make sure a localized compiler still tracks changed headers after recovery.
        Set-Content -LiteralPath "$root\openusm\fixture.h" -Value '#error USMPROJECT_HEADER_REBUILD' -Encoding Ascii
        $rebuild = Invoke-FixtureBuild $start "$root\rebuild.txt"
        if ($rebuild -eq 0 -or [IO.File]::ReadAllText("$root\build\build.log") -notmatch 'USMPROJECT_HEADER_REBUILD') {
            throw "NMake missed the changed header in $root"
        }
        Write-Output 'PASS incremental NMake build noticed a header edit'
    } else {
        if ($fallback -or $generator -ne 'Ninja') { throw "Expected Ninja, got $generator" }
        Write-Output 'PASS healthy Ninja build staged all outputs'
    }
}
