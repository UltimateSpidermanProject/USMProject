# Shared by standalone builds and portable releases. The update key is separate.
function Get-PublisherConfig {
    param([string]$SigningThumbprint = $env:USMPROJECT_SIGNING_THUMBPRINT,
          [string]$TimestampUrl = $env:USMPROJECT_TIMESTAMP_URL)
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
    return @{Tool=$tool; SigningThumbprint=$SigningThumbprint; TimestampUrl=$TimestampUrl}
}

function Set-PublisherSignature {
    param([string]$Path, $Tool, [string]$SigningThumbprint, [string]$TimestampUrl)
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

function New-ProductVersionSource {
    $version = [IO.File]::ReadAllText("$PSScriptRoot\..\launcher\version.txt").Trim()
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Expected a three-part project version.' }
    $file = Join-Path ([IO.Path]::GetTempPath()) ("USMProject-" + [guid]::NewGuid().ToString('N') + '.cs')
    [IO.File]::WriteAllText($file, ('[assembly: System.Reflection.AssemblyFileVersion("{0}.0")]' +
        '[assembly: System.Reflection.AssemblyInformationalVersion("{0}")]') -f $version)
    return $file
}
