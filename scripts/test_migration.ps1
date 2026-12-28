# Windows PowerShell 5.1. Run against trusted, locally built packages only.
# Example: scripts\test_migration.ps1 -Directory C:\release-tests [-Original] [-Signed]
# Needs git tag v1.0.5 and package_windows.ps1 -IncludeLegacy. No network or signing credentials.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Directory, [switch]$Original, [switch]$Signed)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$edition = if ($Original) { 'original' } else { 'standard' }
$asset = if ($Original) { 'USMProject-Original' } else { 'USMProject-Windows' }
$legacy = (Get-Item -LiteralPath "$Directory\$asset.zip").FullName
if ($Signed) { $manifest = (Get-Item -LiteralPath "$Directory\$asset.update").FullName }
$portable = (Get-Item -LiteralPath "$Directory\$asset-Portable.zip").FullName
$target = [IO.File]::ReadAllText("$repo\launcher\version.txt").Trim()
if ([version]$target -le [version]'1.0.5') { throw 'The test package must be newer than v1.0.5.' }

# Stream the exact historical source bytes. Redirection in Windows PowerShell
# would re-encode the C# and the embedded file list as UTF-16.
function Export-V1File([string]$Name) {
    $info = [Diagnostics.ProcessStartInfo]::new('git.exe', "show v1.0.5:launcher/$Name")
    $info.WorkingDirectory = $repo
    $info.RedirectStandardOutput = $true
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $git = [Diagnostics.Process]::Start($info)
    try {
        $output = [IO.File]::OpenWrite("$scratch\$Name")
        try { $git.StandardOutput.BaseStream.CopyTo($output) } finally { $output.Dispose() }
        $git.WaitForExit()
        if ($git.ExitCode) { throw "Cannot read v1.0.5:launcher/$Name. Check the local git tag." }
    } finally { $git.Dispose() }
}

$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (![IO.File]::Exists($compiler)) { throw 'The .NET Framework x64 compiler is required.' }
$id = [Guid]::NewGuid().ToString('N')
# The historical installer has .NET Framework's MAX_PATH limit. Some sandbox
# accounts already use more than 100 characters for their temporary directory.
$temp = [IO.Path]::GetTempPath()
if ($temp.Length -gt 65) { $temp = Join-Path $repo 'build' }
$scratch = [IO.Path]::GetFullPath((Join-Path $temp "USMProject-migration-$id"))
$key = $null
New-Item -ItemType Directory -Path $scratch | Out-Null
try {
    foreach ($name in 'UpdatePackage.cs','UpdateInstaller.cs','update-files.txt','version.txt') {
        Export-V1File $name
    }
    if ($Signed) {
        Export-V1File 'update-public.xml'
        Copy-Item -LiteralPath "$scratch\update-public.xml" -Destination "$scratch\updates.xml"
    } else {
        $parameters = [Security.Cryptography.CspParameters]::new(24)
        $parameters.Flags = [Security.Cryptography.CspProviderFlags]::CreateEphemeralKey
        $key = [Security.Cryptography.RSACryptoServiceProvider]::new(2048, $parameters)
        $key.PersistKeyInCsp = $false
        [IO.File]::WriteAllText("$scratch\updates.xml", $key.ToXmlString($false), [Text.Encoding]::ASCII)
    }
    Copy-Item -LiteralPath "$PSScriptRoot\MigrationTests.cs" -Destination $scratch
    Push-Location -LiteralPath $scratch
    try {
        $options = @('/nologo','/warnaserror+','/codepage:65001','/out:MigrationTests.exe',
            '/r:System.IO.Compression.dll','/resource:updates.xml,updates.xml',
            '/resource:version.txt,version.txt','/resource:update-files.txt,update-files.txt')
        if ($Original) { $options += '/define:ORIGINAL' }
        & $compiler @options UpdatePackage.cs UpdateInstaller.cs MigrationTests.cs
        if ($LASTEXITCODE) { throw 'Could not compile v1.0.5 migration fixture.' }

        $hash = (Get-FileHash -LiteralPath $legacy -Algorithm SHA256).Hash.ToLowerInvariant()
        $size = (Get-Item -LiteralPath $legacy).Length
        foreach ($layout in 'USMProject','OpenUSM') {
            foreach ($scenario in 'absent','present','conflict','rollback') {
                if ($Signed -and $scenario -eq 'rollback') { continue } # requires a synthetic version
                $root = "$scratch\$layout $scenario"
                $cache = "$root\.launcher\updates"
                [void][IO.Directory]::CreateDirectory($cache)
                Copy-Item -LiteralPath "$scratch\MigrationTests.exe" -Destination $root
                Copy-Item -LiteralPath $legacy -Destination "$cache\release.zip"
                # A signed but mismatched target must trigger the real probe's rollback.
                $version = if ($scenario -eq 'rollback') { '999.0.0' } else { $target }
                if ($Signed) {
                    Copy-Item -LiteralPath $manifest -Destination "$cache\release.update"
                } else {
                    $header = @('USMProject-1',$edition,$version,$size,$hash,'') -join [char]10
                    $signature = $key.SignData([Text.Encoding]::ASCII.GetBytes($header),'SHA256')
                    [IO.File]::WriteAllText("$cache\release.update",$header+[Convert]::ToBase64String($signature),[Text.Encoding]::ASCII)
                }
                & "$root\MigrationTests.exe" "$layout.exe" $scenario $portable $version $hash
                if ($LASTEXITCODE) { throw "Failed migration for $edition / $layout / $scenario" }
            }
        }
    } finally { Pop-Location }
} finally {
    if ($key) { $key.Dispose() }
    $dir = Get-Item -LiteralPath $scratch -Force
    if ($dir.FullName -ne $scratch -or $dir.Name -ne "USMProject-migration-$id" -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected temporary directory. Cleanup aborted.'
    }
    Remove-Item -LiteralPath $dir.FullName -Recurse -Force
}
