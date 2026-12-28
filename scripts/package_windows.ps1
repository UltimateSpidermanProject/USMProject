# Package an already built Windows tree. No game installation or signing key is used.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string]$Destination,
    [switch]$Original
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if ($env:OPENUSM_GAME_ICON) { Add-Type -AssemblyName System.Drawing }

# Compare the icon Windows actually displays, including transparency. This catches
# a stale native build when only the portable launcher was rebuilt with the icon.
function Get-IconPixels($Icon) {
    $bitmap = $Icon.ToBitmap()
    $stream = [IO.MemoryStream]::new()
    try {
        $bitmap.Save($stream, [Drawing.Imaging.ImageFormat]::Png)
        return [Convert]::ToBase64String($stream.ToArray())
    } finally { $stream.Dispose(); $bitmap.Dispose() }
}

function Test-PackageIcon([string]$Path) {
    $actual = [Drawing.Icon]::ExtractAssociatedIcon($Path)
    if (!$actual) { throw "Missing Windows icon in $Path" }
    $expected = $null
    try {
        $expected = [Drawing.Icon]::new((Get-Item -LiteralPath $env:OPENUSM_GAME_ICON).FullName, $actual.Size)
        if ((Get-IconPixels $expected) -cne (Get-IconPixels $actual)) {
            throw "Unexpected Windows icon in $Path. Rebuild with the same OPENUSM_GAME_ICON before packaging."
        }
    } finally {
        if ($expected) { $expected.Dispose() }
        $actual.Dispose()
    }
}

$repo = Split-Path -Parent $PSScriptRoot
$launcher = Join-Path $repo 'launcher'
$version = [IO.File]::ReadAllText("$launcher\version.txt").Trim()
if (([version]$version).ToString(3) -cne $version) { throw "Invalid release version: $version" }
$edition = if ($Original) { 'original' } else { 'standard' }
$asset = if ($Original) { 'USMProject-Original.zip' } else { 'USMProject-Windows.zip' }
$names = [IO.File]::ReadAllLines("$launcher\update-files.txt")
if ($names -cnotcontains 'OpenUSM.exe' -or $names -cnotcontains 'USMProject.edition') {
    throw 'Missing launcher or edition marker in update-files.txt.'
}

# Portable builds use Roslyn with /deterministic+ rather than the Framework compiler.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$compiler = & $vswhere -latest -products '*' -find 'MSBuild\Current\Bin\Roslyn\csc.exe' | Select-Object -First 1
if (!$compiler) { throw 'Install the Roslyn C# compiler in Visual Studio Build Tools.' }

$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
[void][IO.Directory]::CreateDirectory($output)
$target = Join-Path $output $asset
$id = [Guid]::NewGuid().ToString('N')
$pending = Join-Path $output ".$asset.$id.tmp"
$work = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) "USMProject-package-$id"))
$built = Join-Path $work 'launcher'
$probe = Join-Path $work 'probe'
try {
    [void][IO.Directory]::CreateDirectory($probe)
    & "$launcher\build.ps1" -Portable -Destination $built -Compiler $compiler -Original:$Original | Out-Host
    [IO.File]::WriteAllText("$built\USMProject.edition",$edition,[Text.Encoding]::ASCII)

    # The manifest is ordered. Never enumerate an output directory or include its metadata.
    $sources = @{}
    $stamp = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
    $archive = [IO.Compression.ZipFile]::Open($pending,[IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $names) {
            if ($name -cnotmatch '^(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*$' -or $sources.ContainsKey($name)) {
                throw "Invalid or duplicate update path: $name"
            }
            $base = if ($name -cin 'OpenUSM.exe','USMProject.edition') { $built } else { $repo }
            $sources[$name] = [IO.Path]::Combine($base,$name)
            $entry = $archive.CreateEntry($name,[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime = $stamp
            $inputFile = [IO.File]::OpenRead($sources[$name])
            try {
                $entryStream = $entry.Open()
                try { $inputFile.CopyTo($entryStream) } finally { $entryStream.Dispose() }
            } finally { $inputFile.Dispose() }
        }
    } finally { $archive.Dispose() }

    # Check UpdatePackage's size limits, exact names, order and extracted bytes.
    if ((Get-Item -LiteralPath $pending -Force).Length -gt 256MB) { throw 'ZIP exceeds 256 MiB.' }
    $remaining = 512MB
    $archive = [IO.Compression.ZipFile]::OpenRead($pending)
    try {
        if ($archive.Entries.Count -ne $names.Length) { throw 'Wrong ZIP entry count.' }
        for ($i=0; $i -lt $names.Length; ++$i) {
            $name = $names[$i]
            $entry = $archive.Entries[$i]
            if ($entry.FullName -cne $name -or $entry.Length -le 0 -or $entry.Length -gt $remaining) {
                throw "Unexpected entry or size at $name"
            }
            $remaining -= $entry.Length
            $path = [IO.Path]::Combine($probe,$name)
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$path)
            if ((Get-FileHash -LiteralPath $path).Hash -ne (Get-FileHash -LiteralPath $sources[$name]).Hash) {
                throw "Content mismatch: $name"
            }
            if ($env:OPENUSM_GAME_ICON -and $name -like '*.exe') { Test-PackageIcon $path }
        }
    } finally { $archive.Dispose() }

    $info = [Diagnostics.ProcessStartInfo]::new("$probe\OpenUSM.exe","--update-probe $version $edition")
    $info.WorkingDirectory = $probe
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.WindowStyle = 'Hidden'
    $check = [Diagnostics.Process]::Start($info)
    try {
        if (!$check.WaitForExit(60000)) {
            $check.Kill()
            $check.WaitForExit()
            throw 'Launcher probe timed out.'
        }
        if ($check.ExitCode -ne 0) { throw "Launcher probe failed ($($check.ExitCode))." }
    } finally { $check.Dispose() }

    # Leave the previous ZIP untouched until the entire new package has passed.
    if ([IO.File]::Exists($target)) { [IO.File]::Replace($pending,$target,[NullString]::Value) }
    else { [IO.File]::Move($pending,$target) }
    Write-Output $target
} finally {
    if ([IO.File]::Exists($pending)) { Remove-Item -LiteralPath $pending -Force }
    if ([IO.Directory]::Exists($work) -and (Resolve-Path -LiteralPath $work).ProviderPath -eq $work) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
