# The portable ZIP is also the signed v2 update payload.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string]$Destination,
    [switch]$Original,
    [switch]$IncludeLegacy,
    [string]$SigningThumbprint = $env:USMPROJECT_SIGNING_THUMBPRINT,
    [string]$TimestampUrl = $env:USMPROJECT_TIMESTAMP_URL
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
$archiveName = if ($Original) { 'USMProject-Original-Portable.zip' } else { 'USMProject-Windows-Portable.zip' }
$names = [IO.File]::ReadAllLines("$launcher\update-files.txt")
if ($names[-1] -cne 'USMProject.exe' -or $names -cnotcontains 'USMProject.edition') {
    throw 'Missing launcher or edition marker in update-files.txt.'
}

# Portable builds use Roslyn with /deterministic+ rather than the Framework compiler.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$compiler = & $vswhere -latest -products '*' -find 'MSBuild\Current\Bin\Roslyn\csc.exe' | Select-Object -First 1
if (!$compiler) { throw 'Install the Roslyn C# compiler in Visual Studio Build Tools.' }

$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
[void][IO.Directory]::CreateDirectory($output)
# Sign temporary copies only. Never fall back to unsigned files on signing errors.
$signing = $SigningThumbprint -or $TimestampUrl
if ($signing) {
    if ($SigningThumbprint -notmatch '^[0-9A-Fa-f]{40}$' -or $TimestampUrl -notmatch '^https://') {
        throw 'Set a code-signing certificate thumbprint and an HTTPS RFC 3161 timestamp URL.'
    }
    $cert = Get-Item -LiteralPath "Cert:\CurrentUser\My\$SigningThumbprint" -ErrorAction Stop
    if (!$cert.HasPrivateKey -or $cert.NotAfter -lt (Get-Date) -or $cert.NotBefore -gt (Get-Date)) {
        throw 'The signing certificate is unavailable or outside its validity period.'
    }
    $kits = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'
    $tool = Get-ChildItem -Path "$kits\*\x64\signtool.exe" |
        Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
    if (!$tool) { throw 'Install SignTool from the Windows SDK.' }
} else {
    Write-Warning 'No Authenticode certificate configured. Windows cannot verify the publisher of unsigned executables.'
}

function Set-PublisherSignature([string]$Path) {
    & $tool.FullName sign /sha1 $SigningThumbprint /fd SHA256 /tr $TimestampUrl /td SHA256 $Path | Out-Host
    if ($LASTEXITCODE) { throw "Authenticode signing failed for $Path." }
    & $tool.FullName verify /pa /all /tw $Path | Out-Host
    if ($LASTEXITCODE) { throw "Authenticode verification failed for $Path." }
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate -or
        $signature.SignerCertificate.Thumbprint -ne $SigningThumbprint) {
        throw "Unexpected publisher or missing trusted timestamp in $Path."
    }
}

function New-WindowsArchive([string]$ArchiveName, [string[]]$Entries, [hashtable]$Sources, [switch]$Legacy) {
$target = Join-Path $output $archiveName
$pending = Join-Path $output ".$archiveName.$id.tmp"
$probe = Join-Path $work $archiveName
try {
    [void][IO.Directory]::CreateDirectory($probe)
    $stamp = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
    $archive = [IO.Compression.ZipFile]::Open($pending,[IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $Entries) {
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
        if ($archive.Entries.Count -ne $Entries.Length) { throw 'Wrong ZIP entry count.' }
        for ($i=0; $i -lt $Entries.Length; ++$i) {
            $name = $Entries[$i]
            $entry = $archive.Entries[$i]
            if ($entry.FullName -cne $name -or $entry.Length -le 0 -or $entry.Length -gt $remaining) {
                throw "Unexpected entry or size at $name"
            }
            $remaining -= $entry.Length
            # A v1 portable updater maps verified destination names before probing.
            $path = [IO.Path]::Combine($probe,$name.Replace('OpenUSM','USMProject'))
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$path)
            if ((Get-FileHash -LiteralPath $path).Hash -ne (Get-FileHash -LiteralPath $sources[$name]).Hash) {
                throw "Content mismatch: $name"
            }
            if ($env:OPENUSM_GAME_ICON -and $name -like '*.exe' -and $name -cne 'build/windows/movie_bridge32.exe') {
                Test-PackageIcon $path
            }
        }
    } finally { $archive.Dispose() }

    $info = [Diagnostics.ProcessStartInfo]::new("$probe\USMProject.exe","--update-probe $version $edition")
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
        if ($check.ExitCode -ne 0) {
            $report = Join-Path $probe '.launcher\diagnostic.txt'
            $detail = if ([IO.File]::Exists($report)) { [IO.File]::ReadAllText($report) } else { '' }
            throw "Launcher probe failed for $ArchiveName ($($check.ExitCode)). $detail"
        }
    } finally { $check.Dispose() }

    if ($Legacy) {
        # Probe the exact extracted update. The migration launcher must supply
        # every missing runtime file before it acknowledges the old installer.
        foreach ($name in $names) {
            if ($name -ceq 'USMProject.exe') { continue }
            if ((Get-FileHash -LiteralPath "$probe\$name").Hash -cne (Get-FileHash -LiteralPath "$built\$name").Hash) {
                throw "Migrated file differs from the portable package: $name"
            }
        }
    }

    # Leave the previous ZIP untouched until the entire new package has passed.
    if ([IO.File]::Exists($target)) { [IO.File]::Replace($pending,$target,[NullString]::Value) }
    else { [IO.File]::Move($pending,$target) }
    Write-Output $target
} finally {
    if ([IO.File]::Exists($pending)) { Remove-Item -LiteralPath $pending -Force }
}
}

# Keep staging and the launcher probe separate from the user's installation.
$id = [Guid]::NewGuid().ToString('N')
$work = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) "USMProject-package-$id"))
$built = Join-Path $work 'files'
try {
    & "$launcher\build.ps1" -Portable -Destination $built -Compiler $compiler -Original:$Original | Out-Host
    [IO.File]::WriteAllText("$built\USMProject.edition",$edition,[Text.Encoding]::ASCII)
    $sources = @{}
    foreach ($name in $names) {
        if ($name -cnotmatch '^(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*$' -or $sources.ContainsKey($name)) {
            throw "Invalid or duplicate update path: $name"
        }
        $path = Join-Path $built $name
        if ($name -cnotin 'USMProject.exe','USMProject.edition') {
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            Copy-Item -LiteralPath (Join-Path $repo $name) -Destination $path
        }
        $sources[$name] = $path
    }
    if ($signing) {
        foreach ($name in $names) {
            # Keep upstream FFmpeg bytes intact. The signed manifest covers the whole ZIP.
            if ($name -match '\.exe$|/usm_anim\.dll$') { Set-PublisherSignature $sources[$name] }
        }
    }
    New-WindowsArchive -ArchiveName $archiveName -Entries $names -Sources $sources
    if ($IncludeLegacy) {
        $legacyNames = [IO.File]::ReadAllLines("$launcher\update-files-v1.txt")
        $retired = 'build/windows/movie_bridge32.exe'
        if ($legacyNames.Length -ne 21 -or $legacyNames[-1] -cne 'OpenUSM.exe' -or $legacyNames -cnotcontains $retired) {
            throw 'Unexpected v1 file list.'
        }
        # This fixed v1 slot carries only a short, human-readable retirement notice.
        $notice = "$launcher\movie-retired.txt"
        $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($notice))
        if (!$text.Trim() -or $text.Length -gt 2048 -or $text -match '[^\x20-\x7e\r\n\t]|^MZ') {
            throw 'Expected a plain ASCII retirement notice.'
        }
        $migration = Join-Path $work 'migration'
        & "$launcher\build.ps1" -Portable -Destination $migration -Compiler $compiler -Original:$Original -MigrationRoot $built | Out-Host
        if ($signing) { Set-PublisherSignature "$migration\USMProject.exe" }
        $legacySources = @{}
        foreach ($name in $legacyNames) {
            $current = $name.Replace('OpenUSM','USMProject')
            if ($legacySources.ContainsKey($name)) { throw "Duplicate v1 entry: $name" }
            if ($name -ceq $retired) { $legacySources[$name] = $notice }
            elseif ($name -ceq 'OpenUSM.exe') { $legacySources[$name] = "$migration\USMProject.exe" }
            elseif ($names -ccontains $current) { $legacySources[$name] = $sources[$current] }
            else { throw "Unexpected v1 entry: $name" }
        }
        New-WindowsArchive -ArchiveName ($archiveName.Replace('-Portable.zip','.zip')) -Entries $legacyNames -Sources $legacySources -Legacy
    }
} finally {
    if ([IO.Directory]::Exists($work) -and (Resolve-Path -LiteralPath $work).ProviderPath -eq $work) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
