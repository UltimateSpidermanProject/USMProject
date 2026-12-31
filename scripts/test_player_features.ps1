# Windows integration check. Run in a separate PowerShell process after BUILD.bat.
# The isolated copy has its own profile, no real songs and no installed mods.
param([Parameter(Mandatory=$true)][string]$Game,[switch]$FourK)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$packs=Join-Path $Game 'Data\packs\pc'
if (!(Test-Path -LiteralPath "$packs\VENOM_SPIDER.PCPACK")) {throw 'Expected a complete PC game folder'}
$work=Join-Path ([IO.Path]::GetTempPath()) ('USMProject-player-'+[guid]::NewGuid().ToString('N'))
$bin=Join-Path $work 'build\windows'
$env:LOCALAPPDATA="$work\profile"
$env:APPDATA="$work\profile\roaming"
$env:USMPROJECT_REPORT_TEST='1'
foreach($folder in @($bin,$env:APPDATA,"$work\mods","$work\CustomMusic\FreeRoam","$work\CustomMusic\Combat")){
    [void][IO.Directory]::CreateDirectory($folder)
}
Copy-Item "$root\build\windows\*.dll","$root\build\windows\asset_viewer_win32.exe" -Destination $bin
Write-Output "Logs in $work"
function Invoke-PlayerCheck([string]$Name,[string]$Arguments,[string]$Expected){
    $file="$work\$Name"
    $p=Start-Process -FilePath "$bin\asset_viewer_win32.exe" -WindowStyle Hidden -PassThru -WorkingDirectory $bin -ArgumentList $Arguments -RedirectStandardOutput "$file.out" -RedirectStandardError "$file.err"
    $null=$p.Handle # Keep the handle for ExitCode on Windows PowerShell 5.1.
    if (!$p.WaitForExit(180000)) { $p.Kill(); throw "Timeout in $Name" }
    $p.WaitForExit()
    if ($p.ExitCode -ne 0 -or !([IO.File]::ReadAllText("$file.out") -match $Expected)){throw "Failed $Name. See $file.out and $file.err"}
    $report=[IO.File]::ReadAllText("$work\Diagnostics\USMProject-$($p.Id).txt")
    if ($report -notmatch 'GPU=' -or $report -notmatch 'Engine exit=0' -or $report.Contains($work)){throw "Review diagnostics for $Name"}
    if ($Name -like '4k-*' -and $report -notmatch 'extent=3840x2160 requested=3840x2160 drawn=3840x2160 scaled=0 dpi_aware=1'){
        throw "The 4K frame did not reach a native, DPI-aware surface. See $file.out"
    }
    Write-Output "PASS $Name"
}
$env:USMPROJECT_TEST_VENOM_SUITS='1'
$interfaces=@('retail')
if(Test-Path -LiteralPath "$root\USMProject\tools\remaster_viewer.inl"){$interfaces+='remaster'}
foreach($ui in $interfaces){
    $options='--city "{0}" --city-venom --renderer vulkan --{1}-ui --hidden --frames 3 --mods-dir "{2}\mods"' -f $packs,$ui,$work
    Invoke-PlayerCheck "venom-$ui" $options 'VENOM_SUITS_TEST equipped=2 preview=2 health=ok position=ok'
}
$env:USMPROJECT_TEST_VENOM_SUITS=$null
# Optional GPU check. Render beyond the initial fade on a real 4K swapchain,
# even on a smaller desktop. The HUD remains at output size in every case.
if ($FourK) {
    $env:USMPROJECT_TEST_4K='1'
    $city='--city "{0}" --renderer vulkan --hidden --frames 125 --no-mods --msaa 1' -f $packs
    try {
        Invoke-PlayerCheck '4k-original' "$city --retail-ui --picture 0" 'VULKAN_SWAPCHAIN width=3840 height=2160'
        if ($interfaces -contains 'remaster') {
            $enhanced="$city --remaster-ui --picture 1"
            Invoke-PlayerCheck '4k-auto' "$enhanced --picture-scale 0" 'VULKAN_ENHANCED size=3840x2160 full=3840x2160'
            Invoke-PlayerCheck '4k-capped' "$enhanced --picture-scale 0 --auto-height 1440" 'VULKAN_ENHANCED size=2560x1440 full=3840x2160'
            Invoke-PlayerCheck '4k-fixed' "$enhanced --picture-scale 50 --auto-height 1440" 'VULKAN_ENHANCED size=1920x1080 full=3840x2160'
        }
    } finally {
        $env:USMPROJECT_TEST_4K=$null
    }
}
# MPEG-1 Layer III silence at 44.1 kHz. Exercise stereo and mono decoders.
$frame=[byte[]]::new(417)
$frame[0]=255; $frame[1]=251; $frame[2]=144
[IO.File]::WriteAllBytes("$work\CustomMusic\FreeRoam\silent test.MP3",($frame*100))
$frame[3]=192
[IO.File]::WriteAllBytes("$work\CustomMusic\Combat\silent test.mp3",($frame*100))
$env:USMPROJECT_TEST_MUSIC='1'
$options='--game "{0}" --renderer vulkan --retail-ui --hidden --frames 3 --no-mods' -f $packs
Invoke-PlayerCheck 'playlist' $options '(?s)PLAYLIST_TEST FreeRoam.*PLAYLIST_TEST Combat.*PLAYLIST_TEST FreeRoam'
