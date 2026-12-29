# Test the scripts embedded in each portable launcher without starting the UI.
$ErrorActionPreference = 'Stop'
$source = Split-Path -Parent $PSScriptRoot
$id = [Guid]::NewGuid().ToString('N')
$scratch = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) "USMProject-repair-$id"))
$icon = $env:OPENUSM_GAME_ICON

function Assert-RepairResult([string]$Expected) {
    $actual = $repair.Invoke($null, @($root)).ToString()
    if ($actual -ne $Expected) { throw "$edition expected $Expected, got $actual at line $($MyInvocation.ScriptLineNumber)" }
}
function Read-BuildScript([string]$Path) {
    [IO.File]::ReadAllText($Path).Replace("`r`n","`n")
}

[void][IO.Directory]::CreateDirectory($scratch)
try {
    $env:OPENUSM_GAME_ICON = $null
    foreach ($edition in 'standard', 'original') {
        $root = "$scratch\$edition with spaces"
        & "$source\launcher\build.ps1" -Portable -Original:($edition -eq 'original') -Destination $root | Out-Null
        $assembly = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes("$root\USMProject.exe"))
        $repair = $assembly.GetType('USMProject.BuildRepair', $true).GetMethod('Run', [Reflection.BindingFlags]'Static,NonPublic')
        $bat = "$root\BUILD.bat"
        $ps = "$root\scripts\build_windows.ps1"
        [IO.File]::WriteAllText("$root\USMProject.edition", $edition)
        Assert-RepairResult Unchanged
        if ([IO.File]::Exists($bat) -or [IO.Directory]::Exists("$root\scripts")) { throw 'Portable install changed.' }

        # A source install can also have the edition marker after an update.
        foreach ($file in 'scripts\game.ps1','launcher\build.ps1','USMProject\CMakeLists.txt') {
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName("$root\$file"))
            Copy-Item -LiteralPath "$source\$file" -Destination "$root\$file"
        }
        Assert-RepairResult Unchanged
        if ([IO.File]::Exists($bat) -or [IO.File]::Exists($ps)) { throw 'Legacy source tree changed.' }
        [void][IO.Directory]::CreateDirectory("$root\USMProject\tools")
        [IO.File]::WriteAllText("$root\USMProject\tools\movie_win32.h", '// x64 movie runtime')
        [IO.File]::WriteAllText("$root\.git", 'gitdir: elsewhere')
        $null = $repair.Invoke($null, @($root))
        if ([IO.File]::Exists($bat) -or [IO.File]::Exists($ps)) { throw 'Git worktree changed.' }
        [IO.File]::Delete("$root\.git")
        $link = "$scratch\$edition junction"
        try { New-Item -ItemType Junction -Path $link -Target $root | Out-Null }
        catch { Write-Output "SKIP  junction unavailable on this volume" }
        if ([IO.Directory]::Exists($link)) {
            try {
                $null = $repair.Invoke($null, @($link))
                if ([IO.File]::Exists($bat) -or [IO.File]::Exists($ps)) { throw 'Repair followed a junction.' }
            } finally { [IO.Directory]::Delete($link) }
        }
        Assert-RepairResult Repaired
        foreach ($file in 'BUILD.bat','scripts\build_windows.ps1') {
            if ((Read-BuildScript "$root\$file") -cne (Read-BuildScript "$source\$file")) { throw "Wrong payload for $file." }
        }
        Assert-RepairResult Unchanged

        # Recognize official checkouts with either line ending.
        $current = Read-BuildScript $bat
        $legacy = $current.Replace('launcher and mod manager', 'launcher, movie helper and mod manager')
        foreach ($newline in "`n", "`r`n") {
            [IO.File]::WriteAllText($bat, $legacy.Replace("`n", $newline))
            $lock = [IO.File]::Open($bat, 'Open', 'Read', 'None')
            try { Assert-RepairResult Retry } finally { $lock.Dispose() }
            Assert-RepairResult Repaired
            if ((Read-BuildScript $bat) -cne $current) { throw 'Legacy batch file was not upgraded.' }
        }
        [IO.File]::WriteAllText($ps, '# my custom build')
        [IO.File]::WriteAllText($bat, 'rem local changes')
        Assert-RepairResult Preserved
        if ([IO.File]::ReadAllText($ps) -cne '# my custom build' -or [IO.File]::ReadAllText($bat) -cne 'rem local changes') {
            throw 'Local edits changed.'
        }
        Write-Output "PASS  $edition  build script repair"
    }
} finally {
    $env:OPENUSM_GAME_ICON = $icon
    $dir = Get-Item -LiteralPath $scratch -Force
    if ($dir.FullName -ne $scratch -or $dir.Name -ne "USMProject-repair-$id" -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected test directory.' }
    Remove-Item -LiteralPath $dir.FullName -Force -Recurse
}
