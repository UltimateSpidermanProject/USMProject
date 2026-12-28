# Windows PowerShell 5.1. Run only after testing both portable archives.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Directory,
    [string]$KeyFile=(Join-Path $env:LOCALAPPDATA 'USMProject\Publishing\windows-v1.dpapi')
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Security, System.IO.Compression, System.IO.Compression.FileSystem
$launcher=Join-Path (Split-Path -Parent $PSScriptRoot) 'launcher'
$dir=(Resolve-Path -LiteralPath $Directory).Path
$version=[IO.File]::ReadAllText("$launcher\version.txt").Trim()
if(([version]$version).ToString(3) -cne $version){ throw 'Invalid version.' }
$expected=[IO.File]::ReadAllLines("$launcher\update-files.txt")
$public=[IO.File]::ReadAllText("$launcher\update-public.xml") -replace '\s',''
$parameters=[Security.Cryptography.CspParameters]::new(24)
$parameters.Flags=[Security.Cryptography.CspProviderFlags]::CreateEphemeralKey
$key=[Security.Cryptography.RSACryptoServiceProvider]::new($parameters)
$key.PersistKeyInCsp=$false
$files=@()
try{
    $blob=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $KeyFile).Path),$null,'CurrentUser')
    try{$key.ImportCspBlob($blob)}finally{[Array]::Clear($blob,0,$blob.Length)}
    if($key.PublicOnly -or $key.ToXmlString($false) -cne $public){throw 'Wrong release key.'}
    foreach($edition in 'standard','original'){
        $asset=if($edition -eq 'standard'){'USMProject-Windows-Portable'}else{'USMProject-Original-Portable'}
        $path="$dir\$asset.zip"
        $archive=[IO.Compression.ZipFile]::OpenRead($path)
        try{
            if(($archive.Entries.FullName -join '|') -cne ($expected -join '|')){throw "Unexpected entries in $asset."}
            $remaining=512MB
            foreach($entry in $archive.Entries){
                if($entry.Length -le 0 -or $entry.Length -gt $remaining){throw "Invalid entry size in $asset."}
                $remaining-=$entry.Length
            }
            $reader=[IO.StreamReader]::new($archive.GetEntry('USMProject.edition').Open())
            try{if($reader.ReadToEnd().Trim() -cne $edition){throw "Wrong edition in $asset."}}finally{$reader.Dispose()}
            $size=(Get-Item -LiteralPath $path).Length
            if($size -gt 256MB){throw 'Archive too large.'}
            $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
            $header=@('USMProject-2',$edition,$version,$size,$hash,'') -join [char]10
            $data=[Text.Encoding]::ASCII.GetBytes($header)
            $signature=$key.SignData($data,'SHA256')
            if(!$key.VerifyData($data,'SHA256',$signature)){throw 'Signature self-check failed.'}
            [IO.File]::WriteAllText("$dir\$asset.update",$header+[Convert]::ToBase64String($signature),[Text.Encoding]::ASCII)
            $files+=@("$asset.zip","$asset.update")
        }finally{$archive.Dispose()}
    }
}finally{$key.Dispose()}
$checks=foreach($name in $files){
    (Get-FileHash -LiteralPath "$dir\$name" -Algorithm SHA256).Hash.ToLowerInvariant()+"  "+$name
}
[IO.File]::WriteAllLines("$dir\SHA256SUMS.txt",[string[]]$checks,[Text.Encoding]::ASCII)
$checks
