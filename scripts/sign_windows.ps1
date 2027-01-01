# Windows PowerShell 5.1. Run only after testing both portable archives.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Directory,
    [string]$KeyFile=(Join-Path $env:LOCALAPPDATA 'USMProject\Publishing\windows-v1.dpapi'),
    [switch]$IncludeLegacy,
    [switch]$ActionsKey
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Security, System.IO.Compression, System.IO.Compression.FileSystem
$launcher=Join-Path (Split-Path -Parent $PSScriptRoot) 'launcher'
$dir=(Resolve-Path -LiteralPath $Directory).Path
$version=[IO.File]::ReadAllText("$launcher\version.txt").Trim()
if(([version]$version).ToString(3) -cne $version){ throw 'Invalid version.' }
$expected=[IO.File]::ReadAllLines("$launcher\update-files.txt")
$public=[IO.File]::ReadAllText("$launcher\update-public.xml") -replace '\s',''
if($IncludeLegacy){
    $v1=[IO.File]::ReadAllLines("$launcher\update-files-v1.txt")
    $retired='build/windows/movie_bridge32.exe'
    $notice="$launcher\movie-retired.txt"
    $text=[Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($notice))
    if(!$text.Trim() -or $text.Length -gt 2048 -or $text -match '[^\x20-\x7e\r\n\t]|^MZ'){
        throw 'Expected a plain ASCII retirement notice.'
    }
    if($v1.Length -ne 21 -or $v1[-1] -cne 'OpenUSM.exe' -or $v1 -cnotcontains $retired){
        throw 'Unexpected v1 file list.'
    }
    # Read CLI resources as PE data only. Never load a launcher from a ZIP
    # into the signing process or run code from an archive.
    if(!('System.Reflection.PortableExecutable.PEReader' -as [type])){
        $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        $metadata=& $vswhere -latest -products '*' -find 'MSBuild\Current\Bin\Roslyn\System.Reflection.Metadata.dll' | Select-Object -First 1
        if(!$metadata){throw 'Install Visual Studio Build Tools with Roslyn to validate the v1 migration launcher.'}
        Add-Type -Path $metadata
    }
}

function Test-ReleaseArchive($Archive,[string[]]$Names,[string]$Edition){
    if(($Archive.Entries.FullName -join '|') -cne ($Names -join '|')){throw "Unexpected entries in $asset."}
    $remaining=512MB
    foreach($entry in $Archive.Entries){
        if($entry.Length -le 0 -or $entry.Length -gt $remaining){throw "Invalid entry size in $asset."}
        $remaining-=$entry.Length
    }
    $reader=[IO.StreamReader]::new($Archive.GetEntry('USMProject.edition').Open())
    try{if($reader.ReadToEnd().Trim() -cne $Edition){throw "Wrong edition in $asset."}}finally{$reader.Dispose()}
}

function Get-EntryDigest($Entry){
    $stream=$Entry.Open()
    try{return (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash}
    finally{$stream.Dispose()}
}

function Test-MigrationResources($Entry,[hashtable]$Required){
    $bytes=[IO.MemoryStream]::new([int]$Entry.Length)
    $pe=$null
    try{
        $inputFile=$Entry.Open()
        try{$inputFile.CopyTo($bytes)}finally{$inputFile.Dispose()}
        if($bytes.Length -ne $Entry.Length){throw 'Truncated migration launcher.'}
        $buffer=$bytes.GetBuffer()
        $bytes.Position=0
        $pe=[Reflection.PortableExecutable.PEReader]::new($bytes)
        $reader=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
        $resources=$pe.PEHeaders.CorHeader.ResourcesDirectory
        $base=0
        if(!$pe.PEHeaders.TryGetDirectoryOffset($resources,[ref]$base) -or $base -lt 0 -or
           $resources.Size -lt 4 -or $base+$resources.Size -gt $bytes.Length){throw 'Invalid resource directory.'}
        foreach($handle in $reader.ManifestResources){
            $resource=$reader.GetManifestResource($handle)
            $name=$reader.GetString($resource.Name)
            if(!$name.StartsWith('migration/',[StringComparison]::Ordinal)){continue}
            if(!$resource.Implementation.IsNil -or $name -cnotin $Required.Keys -or $resource.Offset -lt 0 -or
               $resource.Offset -gt $resources.Size-4){throw "Unexpected migration resource: $name"}
            $offset=[int]($base+$resource.Offset)
            $length=[BitConverter]::ToInt32($buffer,$offset)
            if($length -le 0 -or $length -gt $resources.Size-$resource.Offset-4){throw "Invalid migration resource: $name"}
            $data=[IO.MemoryStream]::new($buffer,($offset+4),$length,$false)
            try{
                if((Get-FileHash -InputStream $data).Hash -cne $Required[$name]){throw "Migration resource mismatch: $name"}
            }finally{$data.Dispose()}
            $Required.Remove($name)
        }
        if($Required.Count){throw "Missing migration resources: $($Required.Keys -join ', ')"}
    }finally{
        if($pe){$pe.Dispose()}
        $bytes.Dispose()
    }
}

function Test-LegacyPayload($Legacy,$Portable){
    $noticeHash=(Get-FileHash -LiteralPath $notice).Hash
    $required=@{'migration/movie-retired.txt'=$noticeHash}
    $shared=@($v1 | ForEach-Object {$_.Replace('OpenUSM','USMProject')})
    foreach($name in $expected){
        if($name -cnotin $shared){$required["migration/$name"]=Get-EntryDigest $Portable.GetEntry($name)}
    }
    if($required.Count -ne 8){throw 'Unexpected migration payload.'}
    foreach($entry in $Legacy.Entries){
        if($entry.FullName -ceq 'OpenUSM.exe'){Test-MigrationResources $entry $required; continue}
        $digest=if($entry.FullName -ceq $retired){$noticeHash}else{
            Get-EntryDigest $Portable.GetEntry($entry.FullName.Replace('OpenUSM','USMProject'))
        }
        if((Get-EntryDigest $entry) -cne $digest){throw "Legacy payload mismatch: $($entry.FullName)"}
    }
}

function New-SignedManifest([string]$Asset,[string]$Edition,[string]$Format){
    $path="$dir\$Asset.zip"
    $size=(Get-Item -LiteralPath $path).Length
    if($size -gt 256MB){throw 'Archive too large.'}
    $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    $header=@($Format,$Edition,$version,$size,$hash,'') -join [char]10
    $data=[Text.Encoding]::ASCII.GetBytes($header)
    $signature=$key.SignData($data,'SHA256')
    if(!$key.VerifyData($data,'SHA256',$signature)){throw 'Signature self-check failed.'}
    return $header+[Convert]::ToBase64String($signature)
}

$parameters=[Security.Cryptography.CspParameters]::new(24)
$parameters.Flags=[Security.Cryptography.CspProviderFlags]::CreateEphemeralKey
$key=[Security.Cryptography.RSACryptoServiceProvider]::new($parameters)
$key.PersistKeyInCsp=$false
$manifests=[ordered]@{}
try{
    if($ActionsKey){
        if(!$env:USMPROJECT_UPDATE_KEY -or $IncludeLegacy){throw 'Missing or invalid CI signing configuration.'}
        try{$blob=[Convert]::FromBase64String($env:USMPROJECT_UPDATE_KEY)}
        finally{$env:USMPROJECT_UPDATE_KEY=$null}
    }else{
        $blob=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $KeyFile).Path),$null,'CurrentUser')
    }
    try{$key.ImportCspBlob($blob)}finally{[Array]::Clear($blob,0,$blob.Length)}
    if($key.PublicOnly -or $key.ToXmlString($false) -cne $public){throw 'Wrong release key.'}
    foreach($edition in 'standard','original'){
        $asset=if($edition -eq 'standard'){'USMProject-Windows-Portable'}else{'USMProject-Original-Portable'}
        $path="$dir\$asset.zip"
        $archive=[IO.Compression.ZipFile]::OpenRead($path)
        try{
            Test-ReleaseArchive $archive $expected $edition
            $manifests[$asset]=New-SignedManifest $asset $edition 'USMProject-2'
            if($IncludeLegacy){
                $legacyAsset=$asset.Replace('-Portable','')
                $legacy=[IO.Compression.ZipFile]::OpenRead("$dir\$legacyAsset.zip")
                try{
                    Test-ReleaseArchive $legacy $v1 $edition
                    Test-LegacyPayload $legacy $archive
                    $manifests[$legacyAsset]=New-SignedManifest $legacyAsset $edition 'USMProject-1'
                }finally{$legacy.Dispose()}
            }
        }finally{$archive.Dispose()}
    }
}finally{$key.Dispose()}
$files=foreach($asset in $manifests.Keys){
    [IO.File]::WriteAllText("$dir\$asset.update",$manifests[$asset],[Text.Encoding]::ASCII)
    "$asset.zip"
    "$asset.update"
}
$checks=foreach($name in $files){
    (Get-FileHash -LiteralPath "$dir\$name" -Algorithm SHA256).Hash.ToLowerInvariant()+"  "+$name
}
[IO.File]::WriteAllLines("$dir\SHA256SUMS.txt",[string[]]$checks,[Text.Encoding]::ASCII)
$checks
