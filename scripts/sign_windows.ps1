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
        $asset=if($edition -eq 'standard'){'USMProject-Windows'}else{'USMProject-Original'}
        $path="$dir\$asset.zip"
        $archive=[IO.Compression.ZipFile]::OpenRead($path)
        try{
            if(($archive.Entries.FullName -join '|') -cne ($expected -join '|')){throw "Unexpected entries in $asset."}
            $reader=[IO.StreamReader]::new($archive.GetEntry('USMProject.edition').Open())
            try{if($reader.ReadToEnd().Trim() -cne $edition){throw "Wrong edition in $asset."}}finally{$reader.Dispose()}
            $size=(Get-Item -LiteralPath $path).Length
            if($size -gt 256MB){throw 'Archive too large.'}
            $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
            $header=@('USMProject-1',$edition,$version,$size,$hash,'') -join [char]10
            $data=[Text.Encoding]::ASCII.GetBytes($header)
            $signature=$key.SignData($data,'SHA256')
            if(!$key.VerifyData($data,'SHA256',$signature)){throw 'Signature self-check failed.'}
            [IO.File]::WriteAllText("$dir\$asset.update",$header+[Convert]::ToBase64String($signature),[Text.Encoding]::ASCII)
            $portable=[IO.Compression.ZipFile]::OpenRead("$dir\$asset-Portable.zip")
            try{
                if($portable.Entries.Count -ne $expected.Count){throw "Wrong portable file count in $asset."}
                for($i=0;$i -lt $expected.Count;$i++){
                    $name=$expected[$i].Replace('OpenUSM','USMProject')
                    $entry=$portable.Entries[$i]
                    $original=$archive.Entries[$i]
                    if($entry.FullName -cne $name -or $entry.Length -ne $original.Length){throw "Unexpected portable entry at $name."}
                    $sha=[Security.Cryptography.SHA256]::Create()
                    $a=$entry.Open(); $b=$original.Open()
                    try{
                        if([Convert]::ToBase64String($sha.ComputeHash($a)) -cne [Convert]::ToBase64String($sha.ComputeHash($b))){
                            throw "Portable file does not match the signed update at $name."
                        }
                    }finally{$a.Dispose();$b.Dispose();$sha.Dispose()}
                }
            }finally{$portable.Dispose()}
            $files+=@("$asset.zip","$asset.update","$asset-Portable.zip")
        }finally{$archive.Dispose()}
    }
}finally{$key.Dispose()}
$checks=foreach($name in $files){
    (Get-FileHash -LiteralPath "$dir\$name" -Algorithm SHA256).Hash.ToLowerInvariant()+"  "+$name
}
[IO.File]::WriteAllLines("$dir\SHA256SUMS.txt",[string[]]$checks,[Text.Encoding]::ASCII)
$checks
