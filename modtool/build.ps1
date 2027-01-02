# Builds the mod manager with the C# compiler of Visual Studio or its Build Tools. BUILD.bat calls it.
#   powershell -ExecutionPolicy Bypass -File modtool\build.ps1 [-Test]
# The program ends up in modtool\bin. Nothing is downloaded and the user's profile is not touched.
[CmdletBinding()]
param(
    [string]$Compiler,    # csc.exe; otherwise it is looked for
    [string]$References,  # folder with the assemblies of .NET Framework 4.7.2 or later; otherwise those of Windows
    [string]$Work,
    [switch]$Test,
    [switch]$Sign
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\..\scripts\publisher.ps1"
if ($Sign) { $publisher = Get-PublisherConfig }

$repo=Split-Path -Parent $PSScriptRoot
if(!$Compiler){
    $where="${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if(Test-Path -LiteralPath $where){$Compiler=& $where -latest -products * -find 'MSBuild\Current\Bin\Roslyn\csc.exe' | Select-Object -First 1}
    if(!$Compiler){throw 'The C# compiler was not found: run BUILD.bat, which says how to install it.'}
}
if(!$References){
    $References=@('v4.7.2','v4.8','v4.8.1' | ForEach-Object {"${env:ProgramFiles(x86)}\Reference Assemblies\Microsoft\Framework\.NETFramework\$_"}) +
        "$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319" | Where-Object {Test-Path -LiteralPath "$_\System.Windows.Forms.dll"} | Select-Object -First 1
}
if(!$Work){$Work=Join-Path $repo 'build\modtool'}
$work=[System.IO.Path]::GetFullPath($Work)
$env:OPENUSM_MODTOOL_WORK=$work
$env:TEMP="$work\tmp"
$env:TMP=$env:TEMP
$env:LOCALAPPDATA="$work\profile"
$env:APPDATA="$work\roaming"
$output="$PSScriptRoot\bin"
$src="$PSScriptRoot\src"
foreach($dir in @($env:TMP,$env:LOCALAPPDATA,$env:APPDATA,$output)){
    [System.IO.Directory]::CreateDirectory($dir) | Out-Null
}
if(!(Test-Path -LiteralPath $Compiler -PathType Leaf)){throw "The compiler was not found: $Compiler"}
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root="$repo\USMProject\mods_examples"
$previewFile=Join-Path $root 'gameplay_previews.txt'
$previewIds=[IO.File]::ReadAllLines($previewFile)
$examples=Get-ChildItem -LiteralPath $root -Directory | Where-Object {
    $_.Name -notin $previewIds -and $_.Name -notlike '_*' -and (Test-Path -LiteralPath (Join-Path $_.FullName 'mod.json') -PathType Leaf)
} | Sort-Object Name
if(!($examples)){throw "There are no examples in $root"}
$zipfile=Join-Path $env:TMP ("examples-"+[guid]::NewGuid().ToString("N")+'.zip')
$zip=[IO.Compression.ZipFile]::Open($zipfile,'Create')
try {
    foreach($example in $examples){
        if(($example.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Links are not supported.'}
        foreach($file in (Get-ChildItem -LiteralPath $example.FullName -File -Recurse | Sort-Object FullName)){
            if(($file.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Links are not supported.'}
            $name=$file.FullName.Substring($root.Length+1).Replace('\','/')
            $entry=$zip.CreateEntry($name,'Optimal')
            $entry.LastWriteTime=[DateTimeOffset]::Parse('2000-01-01T00:00:00Z')
            $out=$entry.Open()
            try {
                $inputStream=$file.OpenRead()
                try { $inputStream.CopyTo($out) } finally { $inputStream.Dispose() }
            } finally { $out.Dispose() }
        }
    }
} finally { $zip.Dispose() }
$exe=Join-Path $output 'USMProjectMods.exe'
$icon=if($env:OPENUSM_GAME_ICON){(Get-Item -LiteralPath $env:OPENUSM_GAME_ICON).FullName}else{"$src\icon.ico"}
$options=@('/noconfig','/nostdlib+','/nologo','/langversion:latest','/unsafe+','/platform:x64','/target:winexe','/warnaserror+','/optimize+','/utf8output','/codepage:65001','/deterministic+','/debug-',"/out:$exe","/win32icon:$icon","/win32manifest:$src\app.manifest","/resource:$zipfile,USMProject.Examples.zip","/resource:$previewFile,USMProject.GameplayPreviews.txt")
foreach($assembly in 'mscorlib','System','System.Core','System.Windows.Forms','System.Drawing','System.Web.Extensions','System.Web','System.Xml','System.Data','System.IO.Compression','System.IO.Compression.FileSystem','System.Numerics'){
    $file=Join-Path $References "$assembly.dll"
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing: $file"}
    $options+="/reference:$file"
}
$options+="$repo\launcher\ProjectPaths.cs"
$options+=@(Get-ChildItem -LiteralPath $src -Recurse -Filter '*.cs' -File | Sort-Object FullName | ForEach-Object {$_.FullName})
$versionSource = New-ProductVersionSource
try {
    $options += $versionSource
    & $Compiler @options
    if($LASTEXITCODE -ne 0){throw "The compiler ended with code $LASTEXITCODE"}
    if ($Sign) { Set-PublisherSignature -Path $exe @publisher }
} finally {
    [IO.File]::Delete($versionSource)
}
Copy-Item -LiteralPath "$PSScriptRoot\LICENSE" -Destination $output -Force
$anim="$repo\build\windows\usm_anim.dll"
if(Test-Path -LiteralPath $anim){
    Copy-Item -LiteralPath $anim -Destination $output -Force
    if ($Sign) { Set-PublisherSignature -Path "$output\usm_anim.dll" @publisher }
    $licenses=Join-Path (Split-Path -Parent $anim) 'licenses'
    if(Test-Path -LiteralPath $licenses){Copy-Item -LiteralPath $licenses -Destination $output -Recurse -Force}
}
else{Write-Output "Without $anim the viewer does not play animations: build USMProject first."}
Write-Output "$exe  /  $(@($examples).Count) examples"
if($Test){
    $result=Start-Process -FilePath $exe -WindowStyle Hidden -WorkingDirectory $output -Wait -PassThru -ArgumentList '--self-test'
    Get-Content -LiteralPath "$work\test.log" -Encoding UTF8
    if($result.ExitCode -ne 0){throw "The test failed ($($result.ExitCode))"}
}
