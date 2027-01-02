param(
    [Parameter(Mandatory)][string]$Viewer,
    [Parameter(Mandatory)][string]$GamePacks,
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet('Pause', 'Throw', 'Johnny', 'Rhino', 'Electro', 'Defeat', 'Map', 'Feeding')]
    [string[]]$Cases = @('Pause', 'Throw', 'Johnny', 'Rhino', 'Electro', 'Defeat', 'Map', 'Feeding')
)

$ErrorActionPreference = 'Stop'
$viewerPath = (Resolve-Path -LiteralPath $Viewer).Path
$packPath = (Resolve-Path -LiteralPath $GamePacks).Path
$root = (New-Item -ItemType Directory -Path $Output -Force).FullName
$savedEnv = @{}
foreach ($name in 'LOCALAPPDATA','APPDATA','TEMP','TMP','USMPROJECT_TEST_PHOTO','USMPROJECT_TEST_HUD','USMPROJECT_TEST_HD_UI','OPENUSM_TEST_V08_SHOCK','USMPROJECT_TEST_DEFEAT_FRAME') {
    $savedEnv[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}

$checks = @{
    Pause = @{
        Launch = '--game'
        Arguments = @('--menu-test')
        Evidence = @('^PHOTO_CAMERA_TEST lateral_pan_blocked=1 open_pan=1', '^PHOTO_MODE_TEST .* poses=ok png=ok resume=ok',
                     '^GAMEPLAY_HUD_TEST hidden=1 restored=1 dialog=1 pause=1 persisted=1', '^HD_UI_TEST default=0 toggled=1 persisted=1 alpha=1')
        Remaster = '^HD_UI_TEST default=1 toggled=1 persisted=1 alpha=1'
    }
    Throw = @{
        Launch = '--city'
        Arguments = @('--city-venom','--combat-probe')
        Evidence = @('^THROW_SHOT_TEST damage=1 interrupted=0', '^THROW_TARGET_TEST held_marker=1', '^THROW_ATTACHMENT_TEST authored=1 signal=1 car=1 continuous=1', '^THROW_RELEASE_CUE signal=1 socket=1', '^THROW_ARC_TEST dots=([2-9]|[1-9][0-9]+) impact=1', '^THROW_ART_TEST ribbon=1 ring=1', '^THROW_PROBE flew=1 rests=1', '^THROW_PROBE exploded=1')
    }
    Johnny = @{
        Launch = '--city'
        Arguments = @('--event-probe','johnny:000')
        Evidence = @('^JOHNNY_CAMERA_PARENTS mask=3', '^JOHNNY_CUT_PRESENTATION animated=1 fire=1 hero=1 aura=1', '^JOHNNY_HUD_TEST countdown=7 facing=1 timer=1 music_stopped=1', '^JOHNNY_END .*pass=1')
        Remaster = '^JOHNNY_LIGHT sources=[1-9]'
    }
    Rhino = @{
        Launch = '--game'
        Arguments = @('--campaign-test','--campaign-chapters','s03_rhino_rampage_enc,s04_rhino_beatdown')
        Evidence = @('^SCRIPT_SOLID tvbox faces=12 radius=0\.4', '^SCRIPT_SOLIDS standing=1 faces=12\b',
                     '^RHINO_WRECK_COLLISION standing=1 faces=[1-9]', '^CAMPAIGN_RHINO_TRANSITION direct=1 cover=1 saved=1 legacy=1', '^THROW_RELEASE by=2', '^CAR_EXPLODES',
                     '^CAMPAIGN_TEST chapter=s04_rhino_beatdown complete=1 retry=1 saved=1')
    }
    Defeat = @{
        Launch = '--game'
        Arguments = @('--campaign-test','--campaign-chapters','s03_rhino_rampage_enc')
        Evidence = @('^DEFEAT_PANEL_TEST final_frame=1 retry_over_scene=1', '^CAMPAIGN_TEST chapter=s03_rhino_rampage_enc complete=1 retry=1 saved=1')
    }
    Map = @{
        Launch = '--city'
        Arguments = @('--map-probe')
        Evidence = @('^FREE_ROAM_MARKER_TEST guidance=1 duplicates=0', '^WIDE_ENEMY_MARKERS left=1 right=1', '^SWING_NOTICE_TEST scene=1 duplicate=0', '^MAP_PROBE keys=1')
    }
    Feeding = @{
        Launch = '--game'
        Arguments = @('--campaign-test','--campaign-chapters','v01_feeding_time,v02_wolverine')
        Evidence = @('^SCRIPT_VEHICLE vcl_wolvcycle\b', '^THROW_RELEASE_CUE signal=1 socket=1',
                     '^THROW_RELEASE by=1 car=[0-9]+ object=[1-9][0-9]* .+ to=-15\.[0-9],1\.[0-9],-1175\.[0-9]',
                     '^CAMPAIGN_TEST chapter=v01_feeding_time complete=1 retry=1 saved=1',
                     '^CAMPAIGN_TEST chapter=v02_wolverine complete=1 retry=1 saved=1')
    }
    Electro = @{
        Launch = '--game'
        Arguments = @('--campaign-test','--campaign-chapters','v08_electro_finale')
        Evidence = @('^ELECTRO_HUD_TEST icon=10 art=hg_boss_electro_suit', '^ELECTRO_HUD_TEST icon=9 art=hg_boss_electro_nosuit',
                     '^V08_SHOCK_TEST animated=1 invulnerable=1 health=200', '^CAMPAIGN_TEST chapter=v08_electro_finale complete=1')
    }
}

$results = [System.Collections.Generic.List[object]]::new()
try {
    foreach ($case in $Cases) {
        foreach ($edition in 'Original', 'Remaster') {
            $config = $checks[$case]
            $outputDir = (New-Item -ItemType Directory -Path (Join-Path $root "$case-$edition") -Force).FullName
            $profileId = [Guid]::NewGuid().ToString('N')
            $env:LOCALAPPDATA = (New-Item -ItemType Directory -Path "$outputDir/$profileId/local" -Force).FullName
            $env:APPDATA = (New-Item -ItemType Directory -Path "$outputDir/$profileId/roaming" -Force).FullName
            $env:TEMP = $env:TMP = (New-Item -ItemType Directory -Path "$outputDir/$profileId/tmp" -Force).FullName
            $env:USMPROJECT_TEST_PHOTO = if ($case -eq 'Pause') {'1'} else {$null}
            $env:USMPROJECT_TEST_HUD = $env:USMPROJECT_TEST_PHOTO
            $env:USMPROJECT_TEST_HD_UI = $env:USMPROJECT_TEST_PHOTO
            $env:OPENUSM_TEST_V08_SHOCK = if ($case -eq 'Electro') {'1'} else {$null}
            $env:USMPROJECT_TEST_DEFEAT_FRAME = if ($case -eq 'Defeat') {'1'} else {$null}
            $expected = $config.Evidence
            if ($edition -eq 'Remaster') {
                if ($case -eq 'Pause') { $expected = @($expected | Where-Object { $_ -notmatch 'HD_UI_TEST' }) }
                $picture = '2'
                $ui = '--remaster-ui'
                if ($config.Remaster) { $expected = $expected + $config.Remaster }
            } else {
                $picture = '0'
                $ui = '--retail-ui'
            }
            $arguments = @($config.Launch,('"'+$packPath+'"'),'--renderer','vulkan','--picture',$picture,$ui,'--hidden','--frames','2',
                           '--capture',('"'+$env:TEMP+'/frame.bmp'+'"')) + $config.Arguments
            if ($case -eq 'Pause') {
                $mods = (New-Item -ItemType Directory -Path "$env:TEMP/mods").FullName
                $arguments += @('--mods-dir',('"'+$mods+'"'))
            }
            $log = "$outputDir/run.out"
            $errors = "$outputDir/run.err"
            $process = Start-Process -FilePath $viewerPath -ArgumentList $arguments -WorkingDirectory $outputDir -WindowStyle Hidden -PassThru `
                -Wait -RedirectStandardOutput $log -RedirectStandardError $errors
            $missing = @($expected | Where-Object { !(Select-String -LiteralPath $log -Pattern $_ -Quiet) })
            $record = [pscustomobject]@{Case=$case; Edition=$edition; Passed=($missing.Count -eq 0 -and $process.ExitCode -eq 0);
                                       ExitCode=$process.ExitCode; Missing=$missing; Log=$log; Errors=$errors; Captures=$env:TEMP}
            $results.Add($record)
            $record | Select-Object Case,Edition,Passed,ExitCode
            ConvertTo-Json -InputObject $results.ToArray() -Depth 4 | Set-Content -LiteralPath "$root/results.json" -Encoding UTF8
        }
    }
} finally {
    foreach ($entry in $savedEnv.GetEnumerator()) { [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process') }
}
if ($results | Where-Object { !$_.Passed }) { exit 1 }
