# Verify Steam/Playnite arguments through the real launcher, with a recording child.
param([Parameter(Mandatory=$true)][string]$Game)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$work=Join-Path ([IO.Path]::GetTempPath()) ('USMProject direct '+[guid]::NewGuid().ToString('N'))
$bin=Join-Path $work 'build\windows'
[void][IO.Directory]::CreateDirectory($bin)
Write-Output "Direct launch test in $work"
[IO.File]::WriteAllText("$work\game_folder.txt",(Get-Item -LiteralPath $Game).FullName)
foreach($path in Get-Content -LiteralPath "$root\launcher\update-files.txt"){
    if($path -like 'build/windows/*.dll'){[IO.File]::WriteAllBytes((Join-Path $work $path),[byte[]]@())}
}
Add-Type -OutputAssembly "$bin\asset_viewer_win32.exe" -OutputType ConsoleApplication -TypeDefinition @'
using System;
using System.IO;
class Recorder {
    public static void Main(string[] args) {
        File.WriteAllLines("received.txt",args);
        File.WriteAllText("gpu.txt",Environment.GetEnvironmentVariable("USMPROJECT_GPU") ?? "");
        System.Threading.Thread.Sleep(200);
        File.WriteAllText("returned.txt","ok");
    }
}
'@
function Test-DirectMode([string]$Mode,[int]$Expected,[string]$Picture,[string]$Gpu='auto'){
    $stdout=Join-Path $bin 'received.txt'
    $done=Join-Path $bin 'returned.txt'
    [IO.File]::WriteAllText($stdout,'')
    [IO.File]::WriteAllText($done,'')
    $p=Start-Process -FilePath "$work\USMProject.exe" -ArgumentList $Mode -WorkingDirectory $work -WindowStyle Hidden -PassThru
    $null=$p.Handle
    if(!$p.WaitForExit(90000)){$p.Kill();throw "Unexpected menu or timeout for $Mode"}
    $p.WaitForExit()
    if($p.ExitCode -ne $Expected){throw "$Mode exit $($p.ExitCode)"}
    $received=[IO.File]::ReadAllLines($stdout)
    if($Expected -eq 0){
        if([IO.File]::ReadAllText("$bin\gpu.txt") -ne $Gpu){throw "Incorrect GPU preference for $Mode"}
        $packs=Join-Path (Get-Item -LiteralPath $Game).FullName 'Data\packs\pc'
        if($received[1] -ne $packs -or !(($received -join ' ').Contains("--renderer vulkan $Picture --language ")) -or
           $received -notcontains '--mods-dir' -or [IO.File]::ReadAllText($done) -ne 'ok'){throw "Incorrect launch for $Mode"}
    }elseif($received.Length -ne 0){throw "Unexpected game process for $Mode"}
    Write-Output "PASS $Mode ($Expected)"
}
$originalOnly=!(Test-Path -LiteralPath "$root\USMProject\tools\remaster_viewer.inl")
if(!$originalOnly){
    & "$root\launcher\build.ps1" -Destination $work -GameRoot $Game
    Test-DirectMode '--remaster' 0 '--remaster-ui --balanced-picture'
    Test-DirectMode '--original' 0 '--retail-ui --picture 0'
    [void][IO.Directory]::CreateDirectory("$work\.launcher")
    [IO.File]::WriteAllText("$work\.launcher\gpu-preference.txt","nvidia")
    Test-DirectMode '--original' 0 '--retail-ui --picture 0' 'nvidia'
    Test-DirectMode '--remaster' 0 '--remaster-ui --balanced-picture' 'nvidia'
    [IO.File]::WriteAllText("$work\.launcher\gpu-preference.txt","not-a-gpu")
    Test-DirectMode '--remaster' 0 '--remaster-ui --balanced-picture'
    Test-DirectMode '--remaster --original' 3 ''
}
& "$root\launcher\build.ps1" -Original -Destination $work -GameRoot $Game
Test-DirectMode '--original' 0 '--retail-ui --picture 0'
Test-DirectMode '--remaster' 5 ''
