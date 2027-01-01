# Windows PowerShell 5.1. This job never executes files from the release bundles.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Directory,
    [Parameter(Mandatory=$true)][ValidateSet('Sign','Rehearse','Verify')][string]$Mode
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dir=(Resolve-Path -LiteralPath $Directory).Path
$version=[IO.File]::ReadAllText("$root\launcher\version.txt").Trim()
$public=[IO.File]::ReadAllText("$root\launcher\update-public.xml")
$assets=@('USMProject-Windows.update','USMProject-Original.update','ffmpeg-8.1.4.tar.xz')
if($Mode -ne 'Verify'){
    $signer="$PSScriptRoot\sign_windows.ps1"
    if($Mode -eq 'Rehearse'){
        # Override the public key in a disposable fixture, never in the checkout.
        $scratch=Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString('N'))
        [void][IO.Directory]::CreateDirectory("$scratch\launcher")
        [void][IO.Directory]::CreateDirectory("$scratch\scripts")
        Copy-Item -LiteralPath $signer -Destination "$scratch\scripts"
        $signer="$scratch\scripts\sign_windows.ps1"
        Copy-Item -LiteralPath "$root\launcher\version.txt","$root\launcher\update-files.txt" -Destination "$scratch\launcher"
        $testKey=[Security.Cryptography.RSACryptoServiceProvider]::new(3072)
        $testKey.PersistKeyInCsp=$false
        try{
            $public=$testKey.ToXmlString($false)
            [IO.File]::WriteAllText("$scratch\launcher\update-public.xml",$public)
            $env:USMPROJECT_UPDATE_KEY=[Convert]::ToBase64String($testKey.ExportCspBlob($true))
        }finally{$testKey.Dispose()}
    }
    try{ & $signer -Directory $dir -ActionsKey }
    finally{ $env:USMPROJECT_UPDATE_KEY=$null }
}

$rsa=[Security.Cryptography.RSACryptoServiceProvider]::new()
$rsa.PersistKeyInCsp=$false
try{
    $rsa.FromXmlString($public)
    foreach($edition in 'standard','original'){
        $name=if($edition -eq 'standard'){'USMProject-Windows-Portable'}else{'USMProject-Original-Portable'}
        $zip=Get-Item -LiteralPath "$dir\$name.zip"
        $hash=(Get-FileHash -LiteralPath $zip.FullName).Hash.ToLowerInvariant()
        $header=@('USMProject-2',$edition,$version,$zip.Length,$hash,'') -join [char]10
        $manifest=[IO.File]::ReadAllText("$dir\$name.update")
        if(!$manifest.StartsWith($header,[StringComparison]::Ordinal)){throw "Invalid manifest for $edition."}
        $signature=[Convert]::FromBase64String($manifest.Substring($header.Length))
        if(!$rsa.VerifyData([Text.Encoding]::ASCII.GetBytes($header),'SHA256',$signature)){
            throw "Signature verification failed for $edition."
        }
        $assets+="$name.zip","$name.update"
    }
}finally{$rsa.Dispose()}
if($Mode -ne 'Verify'){
    $checks=foreach($file in $assets){
        (Get-FileHash -LiteralPath "$dir\$file").Hash.ToLowerInvariant()+"  "+$file
    }
    [IO.File]::WriteAllLines("$dir\SHA256SUMS.txt",[string[]]$checks,[Text.Encoding]::ASCII)
}
Write-Host "Verified both $version update signatures ($Mode)."
