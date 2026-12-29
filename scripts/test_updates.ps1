# Offline package tests for both editions. Run with Windows PowerShell 5.1.
# No game installation, release files, credentials or network access required.
$ErrorActionPreference = 'Stop'
$launcher = Join-Path (Split-Path -Parent $PSScriptRoot) 'launcher'
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $compiler)) {
    $compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe'
}
if (!(Test-Path -LiteralPath $compiler)) { throw 'The .NET Framework compiler is required.' }

$id = [Guid]::NewGuid().ToString('N')
$scratch = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) "USMProject-tests-$id"))
$key = $null
New-Item -ItemType Directory -Path $scratch | Out-Null
try {
    # Only the public half of this one-run test key is embedded in the test assembly.
    $parameters = [Security.Cryptography.CspParameters]::new(24)
    $parameters.Flags = [Security.Cryptography.CspProviderFlags]::CreateEphemeralKey
    $key = [Security.Cryptography.RSACryptoServiceProvider]::new(2048, $parameters)
    $key.PersistKeyInCsp = $false
    [IO.File]::WriteAllText("$scratch\updates.xml", $key.ToXmlString($false), [Text.Encoding]::ASCII)
    [IO.File]::WriteAllText("$scratch\version.txt", '1.9.7', [Text.Encoding]::ASCII)
    Copy-Item -LiteralPath "$launcher\UpdatePackage.cs", "$launcher\UpdateInstaller.cs", "$launcher\update-files.txt", "$PSScriptRoot\UpdateTests.cs" -Destination $scratch
    Push-Location -LiteralPath $scratch
    try {
        $readers = @()
        foreach ($edition in 'standard', 'original') {
            $dll = "UpdateTests-$edition-$id.dll"
            $options = @('/nologo', '/target:library', '/warnaserror+', '/codepage:65001', "/out:$dll",
                '/r:System.IO.Compression.dll', '/resource:updates.xml,updates.xml',
                '/resource:version.txt,version.txt', '/resource:update-files.txt,update-files.txt')
            if ($edition -eq 'original') { $options += '/define:ORIGINAL' }
            & $compiler @options UpdatePackage.cs UpdateInstaller.cs UpdateTests.cs
            if ($LASTEXITCODE) { throw "Could not compile package tests for $edition." }
            # Loading bytes keeps the DLL unlocked for cleanup even on a failing assertion.
            $assembly = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes("$scratch\$dll"))
            $tests = $assembly.GetType('USMProject.UpdateTests', $true)
            $tests::Run($key, $scratch, $edition)
            $readers += $tests
        }
        # Round trip both synthetic archives through the real signing script.
        # All resources and the temporary test key stay inside this fixture.
        Add-Type -AssemblyName System.Security
        [void][IO.Directory]::CreateDirectory("$scratch\launcher")
        [void][IO.Directory]::CreateDirectory("$scratch\scripts")
        Copy-Item -LiteralPath "$PSScriptRoot\sign_windows.ps1" -Destination "$scratch\scripts"
        Copy-Item -LiteralPath "$scratch\update-files.txt" -Destination "$scratch\launcher"
        Copy-Item -LiteralPath "$scratch\updates.xml" -Destination "$scratch\launcher\update-public.xml"
        [IO.File]::WriteAllText("$scratch\launcher\version.txt", '1.10.0', [Text.Encoding]::ASCII)
        $blob = $key.ExportCspBlob($true)
        try {
            $protected = [Security.Cryptography.ProtectedData]::Protect($blob, $null, 'CurrentUser')
            [IO.File]::WriteAllBytes("$scratch\test.dpapi", $protected)
        } finally { [Array]::Clear($blob, 0, $blob.Length) }
        & "$scratch\scripts\sign_windows.ps1" -Directory $scratch -KeyFile "$scratch\test.dpapi" | Out-Null
        foreach ($reader in $readers) { $reader::CheckSignedRelease($scratch) }
        if ([IO.File]::ReadAllLines("$scratch\SHA256SUMS.txt").Length -ne 4) { throw 'Wrong release file count.' }
        Write-Output 'PASS  both portable ZIPs signed and verified by the matching v2 updater'
    } finally {
        Pop-Location
    }
} finally {
    if ($key) { $key.Dispose() }
    $dir = Get-Item -LiteralPath $scratch -Force
    if ($dir.FullName -ne $scratch -or $dir.Name -ne "USMProject-tests-$id" -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected temporary directory. Cleanup aborted.'
    }
    Remove-Item -LiteralPath $dir.FullName -Force -Recurse
}
