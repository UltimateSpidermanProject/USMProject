# Windows integration tests for the real build script, using only a tiny CMake project.
# Run from Windows PowerShell or pwsh. Requires the same Visual Studio tools as BUILD.bat.
[CmdletBinding()]
param(
    [string]$SourceRoot,
    [string]$OutputRoot,
    [ValidateSet('recovery','configure','compiler','healthy')][string[]]$Only = @('recovery','configure','compiler','healthy')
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
    # Exercise Windows PowerShell quoting when building and staging in a path with spaces.
    $root = Join-Path $run "$scenario path"
    foreach ($dir in 'scripts','USMProject','modtool','launcher') {
        [void][IO.Directory]::CreateDirectory((Join-Path $root $dir))
    }
    Copy-Item -LiteralPath $source,$game -Destination "$root\scripts"
    # Only the C# frontends are stubs. Both CMake generators, cl, link,
    # staging and the build script itself run unchanged.
    foreach ($dir in 'launcher','modtool') {
        'param([string]$Compiler); [IO.File]::WriteAllText("$PSScriptRoot\built.txt",$Compiler)' |
            Set-Content -LiteralPath "$root\$dir\build.ps1" -Encoding Ascii
    }
    @'
cmake_minimum_required(VERSION 3.20)
project(build_fixture LANGUAGES CXX)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Expected a 64-bit build")
endif()
message(STATUS "Fetching verified FFmpeg test fixture")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/licenses")
file(WRITE "${CMAKE_BINARY_DIR}/licenses/generator.txt" "${CMAKE_GENERATOR}")
# A stale object tree must never supply this file to a new build.
file(WRITE "${CMAKE_BINARY_DIR}/movie_bridge32.exe" "object directory marker")
add_executable(asset_viewer_win32 main.cpp)
add_executable(pack_model main.cpp)
add_executable(pack_texture main.cpp)
add_library(usm_anim SHARED anim.cpp)
add_library(movie_runtime SHARED anim.cpp)
add_dependencies(asset_viewer_win32 movie_runtime)
'@ | Set-Content -LiteralPath "$root\USMProject\CMakeLists.txt" -Encoding Ascii
    if ($scenario -eq 'configure') {
        Add-Content -LiteralPath "$root\USMProject\CMakeLists.txt" -Value 'message(FATAL_ERROR "USMPROJECT_EXPECTED_CONFIGURE_FAILURE")' -Encoding Ascii
    }
    $cpp = if ($scenario -eq 'compiler') { '#error USMPROJECT_EXPECTED_COMPILER_FAILURE' } else { @('#include "fixture.h"', 'int main() { return RESULT; }') }
    Set-Content -LiteralPath "$root\USMProject\fixture.h" -Value '#define RESULT 0' -Encoding Ascii
    Set-Content -LiteralPath "$root\USMProject\main.cpp" -Value $cpp -Encoding Ascii
    Set-Content -LiteralPath "$root\USMProject\anim.cpp" -Value '__declspec(dllexport) int anim() { return 0; }' -Encoding Ascii
    $legacy = "$root\build\windows\movie_bridge32.exe"
    if ($scenario -eq 'healthy') {
        [void][IO.Directory]::CreateDirectory("$root\build\windows")
        [IO.File]::WriteAllText($legacy,'old output marker')
    }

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
    if ($scenario -eq 'configure') {
        if ($code -eq 0 -or $log -notmatch 'USMPROJECT_EXPECTED_CONFIGURE_FAILURE' -or
            $console -notmatch 'USMPROJECT_EXPECTED_CONFIGURE_FAILURE' -or $fallback -or $log -match 'Regenerating|NMake Makefiles') {
            throw "Unexpected handling of configuration error in $root. $console"
        }
        Write-Output 'PASS CMake configuration error shown in console and log without retry'
        continue
    }
    if ($scenario -eq 'compiler') {
        if ($code -eq 0 -or $log -notmatch 'USMPROJECT_EXPECTED_COMPILER_FAILURE' -or $fallback -or $log -match 'NMake Makefiles') {
            throw "Unexpected handling of compiler error in $root. $console"
        }
        Write-Output 'PASS compiler error preserved without NMake retry'
        continue
    }
    if ($code -ne 0) { throw "Build failed in $root. $console" }
    if ($console -notmatch 'Fetching verified FFmpeg test fixture') { throw 'Missing SDK download status' }
    if ($scenario -eq 'healthy') {
        if ([IO.File]::ReadAllText($legacy) -ne 'old output marker' -or $console -notmatch 'previous build left movie_bridge32.exe') {
            throw "Expected existing helper to be left untouched with a warning in $root"
        }
        Write-Output 'PASS previous output detected and preserved without copying the stale helper'
    } elseif (Test-Path -LiteralPath $legacy) {
        throw "Unexpected 32-bit movie helper in $root"
    }
    foreach ($file in 'asset_viewer_win32.exe','usm_anim.dll','pack_model.exe','pack_texture.exe','movie_runtime.dll') {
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
        Set-Content -LiteralPath "$root\USMProject\fixture.h" -Value '#error USMPROJECT_HEADER_REBUILD' -Encoding Ascii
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
