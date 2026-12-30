param([string]$Destination = (Join-Path $PSScriptRoot '..'),[string]$Compiler,[switch]$Original,[string]$GameRoot,[string]$Cover,[switch]$Portable,[string]$MigrationRoot,[switch]$Sign)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\scripts\publisher.ps1"
if ($Sign) { $publisher = Get-PublisherConfig }

if(!$Compiler){ $Compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe' }
if(!(Test-Path -LiteralPath $Compiler)){ $Compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe' }
if(!(Test-Path -LiteralPath $Compiler)){ throw 'The .NET Framework compiler was not found.' }
[void][IO.Directory]::CreateDirectory($Destination)
$exe=Join-Path $Destination "USMProject.exe"
$opts=@('/nologo','/target:winexe','/platform:anycpu','/optimize+','/warnaserror+','/codepage:65001','/r:System.Drawing.dll','/r:System.Windows.Forms.dll',"/out:$exe","/resource:$PSScriptRoot\pc-files.tsv,pc.tsv")
if($Original -or (Test-Path -LiteralPath (Join-Path $Destination 'USMProject\tools\edition_original.h')) -and !(Test-Path -LiteralPath (Join-Path $Destination 'USMProject\tools\remaster_viewer.inl'))){$opts+='/define:ORIGINAL'}
$opts+=@('/r:System.IO.Compression.dll',"/resource:$PSScriptRoot\version.txt,version.txt","/resource:$PSScriptRoot\update-files.txt,update-files.txt","/resource:$PSScriptRoot\update-public.xml,updates.xml")
# The verified launcher carries the two source repair files.
$opts+=@("/resource:$PSScriptRoot\..\BUILD.bat,BUILD.bat","/resource:$PSScriptRoot\..\scripts\build_windows.ps1,build_windows.ps1","$PSScriptRoot\BuildRepair.cs")
$opts+=@("$PSScriptRoot\LauncherPad.cs","$PSScriptRoot\ProjectPaths.cs","$PSScriptRoot\GpuAdapter.cs")
if($MigrationRoot){
    if(!$Portable){throw 'Only the v1 transition package can include the movie runtime.'}
    # v1 accepts exactly 21 files. Its signed launcher carries the seven
    # additional files from the same build as ordinary .NET resources.
    $opts+=@('/define:MOVIE_MIGRATION',"$PSScriptRoot\MovieMigration.cs",
             "/resource:$PSScriptRoot\movie-retired.txt,migration/movie-retired.txt")
    $legacy=@(Get-Content -LiteralPath "$PSScriptRoot\update-files-v1.txt" | ForEach-Object { $_.Replace('OpenUSM','USMProject') })
    $extra=@(Get-Content -LiteralPath "$PSScriptRoot\update-files.txt" | Where-Object {$_ -cnotin $legacy})
    if ($extra.Count -ne 7) {throw 'The transition launcher needs the five movie libraries and both license texts.'}
    foreach($name in $extra){
        $path=Join-Path $MigrationRoot $name
        $opts+="/resource:$path,migration/$name"
    }
}
if($Portable -and $Compiler -match '[\\/]Roslyn[\\/]csc\.exe$'){$opts+='/deterministic+'}
if($env:OPENUSM_GAME_ICON){
    $icon=Get-Item -LiteralPath $env:OPENUSM_GAME_ICON
    $opts+="/win32icon:$($icon.FullName)"
}elseif(!$Portable){
    if(!$GameRoot -and (Test-Path -LiteralPath (Join-Path $Destination "game_folder.txt"))){
        $GameRoot=[IO.File]::ReadAllText((Join-Path $Destination "game_folder.txt")).Trim()
    }
    if(!$GameRoot){$GameRoot=$env:OPENUSM_GAME}
    if($GameRoot){
        $icon=Join-Path $GameRoot 'GameIcon.ico'
        if(Test-Path -LiteralPath $icon -PathType Leaf){$opts+="/win32icon:$icon"}
    }
}
if(!$Portable -and $Cover){
    $opts+="/resource:$Cover,loading.png"
}else{
    # First launch must also work in a portable ZIP without the docs folder.
    $preview=Join-Path $PSScriptRoot '..\docs\media\screenshots\rooftop.jpg'
    if(!(Test-Path -LiteralPath $preview -PathType Leaf)){throw "Missing launcher background: $preview"}
    $opts+="/resource:$preview,rooftop.jpg"
}
$versionSource = New-ProductVersionSource
try {
    $opts += $versionSource
    & $Compiler @opts "$PSScriptRoot\Game.cs" "$PSScriptRoot\Window.cs" "$PSScriptRoot\PerformanceDialog.cs" "$PSScriptRoot\Appearance.cs" "$PSScriptRoot\Words.cs" "$PSScriptRoot\ComicCover.cs" "$PSScriptRoot\FolderPick.cs" "$PSScriptRoot\UpdateService.cs" "$PSScriptRoot\UpdatePackage.cs" "$PSScriptRoot\UpdateInstaller.cs"
    if($LASTEXITCODE){ throw "Could not compile USMProject.exe (exit code $LASTEXITCODE)." }
    if ($Sign) { Set-PublisherSignature -Path $exe @publisher }
} finally {
    [IO.File]::Delete($versionSource)
}
Write-Output $exe
