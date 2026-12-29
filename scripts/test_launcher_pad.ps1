# Exercise each real launcher without showing the form, starting an update or needing a controller.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Windows.Forms
$source=Split-Path -Parent $PSScriptRoot
$id=[Guid]::NewGuid().ToString('N')
$scratch=[IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) "USMProject-pad-$id"))
$inst=[Reflection.BindingFlags]'Instance,NonPublic'
$static=[Reflection.BindingFlags]'Static,NonPublic'
function Assert-PadValue($Actual,$Expected) {
    if ([string]$Actual -ne [string]$Expected) {
        throw "$edition at line $($MyInvocation.ScriptLineNumber) expected $Expected, got $Actual"
    }
}
function Read-PadStep([long]$Now) { $step.Invoke($pad,@($keys,$Now)) }
function Invoke-PadKey([Windows.Forms.Keys]$Key) {
    if(!$navigate.Invoke($form,@($Key,$true))){throw "Rejected menu key $Key"}
}
[void][IO.Directory]::CreateDirectory($scratch)
try {
    foreach ($edition in 'standard','original') {
        $out=Join-Path $scratch $edition
        & "$source\launcher\build.ps1" -Portable -Original:($edition -eq 'original') -Destination $out | Out-Null
        $assembly=[Reflection.Assembly]::Load([IO.File]::ReadAllBytes("$out\USMProject.exe"))
        $type=$assembly.GetType('USMProject.LauncherPad',$true)
        $pad=[Activator]::CreateInstance($type,$true)
        $step=$type.GetMethod('Step',$inst)
        $keys=[Nullable[Windows.Forms.Keys][]]::new(20)
        $keys[0]='None'; $keys[3]='Enter'; $keys[4]='None'
        Assert-PadValue (Read-PadStep 0) None # held on connect
        $keys[3]='None'
        Assert-PadValue (Read-PadStep 10) None
        $keys[3]='Down'
        Assert-PadValue (Read-PadStep 20) Down # idle slot zero
        Assert-PadValue (Read-PadStep 50) None
        Assert-PadValue (Read-PadStep 430) Down
        $keys[3]='Enter'
        Assert-PadValue (Read-PadStep 510) Return
        $keys[4]='Enter'
        Assert-PadValue (Read-PadStep 540) None # same device again through WinMM
        Assert-PadValue (Read-PadStep 1900) None
        $keys[3]=$null; $keys[4]='None'
        Assert-PadValue (Read-PadStep 2000) None
        $keys[4]='Escape'
        Assert-PadValue (Read-PadStep 2100) Escape
        $type.GetMethod('Reset',$inst).Invoke($pad,@())
        Assert-PadValue (Read-PadStep 3000) None # held after focus returns
        $keys[4]='None'
        Assert-PadValue (Read-PadStep 3010) None
        $keys[4]='Enter'
        Assert-PadValue (Read-PadStep 3040) Return
        $keys[3]='None'
        Assert-PadValue (Read-PadStep 3050) None
        $keys[3]='Enter'
        Assert-PadValue (Read-PadStep 3070) None # WinMM arrived first
        $identify=$type.GetMethod('Identify',$static)
        Assert-PadValue ($identify.Invoke($null,@([uint16]1,[uint16]4,'VID_054C&PID_0CE6','Wireless Controller'))) PlayStation
        Assert-PadValue ($identify.Invoke($null,@([uint16]1,[uint16]4,'VID_057E&PID_2009','Pro Controller'))) Nintendo
        Assert-PadValue ($identify.Invoke($null,@([uint16]1,[uint16]4,'VID_FFFF&PID_FFFF','Wireless Controller'))) Generic
        $axis=$type.GetMethod('Axis',$static)
        Assert-PadValue ($axis.Invoke($null,@([uint32]612,[uint32]100,[uint32]1124))) 0
        Assert-PadValue ($axis.Invoke($null,@([uint32]1124,[uint32]100,[uint32]1124))) 32767
        Assert-PadValue ($axis.Invoke($null,@([uint32]0,[uint32]0,[uint32]0))) 0
        $layout=$type.GetNestedType('Layout',[Reflection.BindingFlags]::NonPublic)
        $decode=$type.GetMethod('Decode',$static)
        foreach ($pair in @(@('Xbox',4096),@('Generic',1),@('PlayStation',2),@('Nintendo',1))) {
            $kind=[Enum]::Parse($layout,$pair[0])
            Assert-PadValue ($decode.Invoke($null,@($kind,[uint32]$pair[1],[uint32]65535,0,0))) Return
            Assert-PadValue ($decode.Invoke($null,@($kind,[uint32]($pair[1]*2),[uint32]65535,0,0))) Escape
            Assert-PadValue ($decode.Invoke($null,@($kind,[uint32]0,[uint32]65535,500,-900))) None
            Assert-PadValue ($decode.Invoke($null,@($kind,[uint32]0,[uint32]65535,-22000,25000))) Up
        }
        Assert-PadValue ($decode.Invoke($null,@($kind,[uint32]0,[uint32]9000,0,0))) Right

        $window=$assembly.GetType('USMProject.MenuWindow',$true)
        $form=[Activator]::CreateInstance($window,$inst,$null,[object[]]@($null),$null)
        try {
            $navigate=$window.GetMethod('Navigate',$inst)
            $choice=$window.GetProperty('Choice',$inst)
            Invoke-PadKey Escape
            if($form.Visible -or $form.IsDisposed){throw 'Back closed the root menu.'}
            Assert-PadValue ($choice.GetValue($form,$null)) Browse
            Invoke-PadKey Down
            Invoke-PadKey Enter
            Assert-PadValue ($window.GetField('languages',$inst).GetValue($form)) True
            Invoke-PadKey Escape
            Assert-PadValue ($choice.GetValue($form,$null)) Language
            Invoke-PadKey Down
            Invoke-PadKey Down
            Assert-PadValue ($choice.GetValue($form,$null)) Updates
            Invoke-PadKey Enter
            Assert-PadValue ($choice.GetValue($form,$null)) CheckNow
            Invoke-PadKey Escape
            Assert-PadValue ($choice.GetValue($form,$null)) Updates
        } finally { $form.Dispose() }
        Write-Output "PASS  $edition  launcher controller navigation"
    }
} finally {
    $dir=Get-Item -LiteralPath $scratch -Force
    if ($dir.FullName -ne $scratch -or $dir.Name -ne "USMProject-pad-$id" -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected test directory.' }
    Remove-Item -LiteralPath $dir.FullName -Force -Recurse
}
