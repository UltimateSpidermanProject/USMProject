# Windows PowerShell 5.1. Exercise Diagnostics and its child process without a GPU or game data.
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$name='USMProject GPU '+[Guid]::NewGuid().ToString('N')
$work=[IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetTempPath()) $name))
$bin=Join-Path $work 'build\windows'
[void][IO.Directory]::CreateDirectory($bin)
try {
    # Run out of a disposable application directory so the real launcher uses
    # this test's .launcher and Diagnostics folders. The same binary acts as
    # a fake viewer when invoked through its copy under build/windows.
    Add-Type -OutputAssembly "$work\PickerTest.exe" -OutputType ConsoleApplication -ReferencedAssemblies System.Windows.Forms,System.Drawing -TypeDefinition @'
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
using System.Threading;
using System.Windows.Forms;
public class PickerTest {
    const string First="vk-aaaaaaaa11111111bbbbbbbb22222222";
    const string Second="vk-aaaaaaaa11111111bbbbbbbb33333333";
    const string BuiltIn="pci-00001002-00001638-0";
    const string Model="NVIDIA GeForce RTX 4060 Laptop GPU";
    const string Radeon="AMD Radeon\u2122 Graphics";
    const string A="USMPROJECT_GPU\t"+First+"\tdiscrete\t10de\t"+Model+"\n";
    const string B="USMPROJECT_GPU\t"+Second+"\tdiscrete\t10de\t"+Model+"\n";
    const string C="USMPROJECT_GPU\t"+BuiltIn+"\tintegrated\t1002\t"+Radeon+"\n";
    const string Cpu="USMPROJECT_GPU\tpci-00000000-00000001-0\tcpu\t0000\tSoftware renderer\n";
    const string Invalid="USMPROJECT_GPU\tvk-invalid\tdiscrete\t10de\tInvalid adapter\n";
    const string Preference=@".launcher\gpu-preference.txt";
    static Type dialog;
    static void Check(string devices,int count,Action<ComboBox> verify) {
        File.WriteAllText(@"build\windows\devices.txt",devices);
        using(var form=(Form)Activator.CreateInstance(dialog,true)){
            form.Opacity=0;
            form.ShowInTaskbar=false;
            form.Show();
            var picker=(ComboBox)form.Controls.Find("GpuPicker",true)[0];
            var timer=Stopwatch.StartNew();
            do {
                Application.DoEvents();
                if(timer.ElapsedMilliseconds>15000)throw new Exception("GPU detection timed out");
                Thread.Sleep(10);
            }while(!picker.Enabled || picker.Items.Count==0);
            if(picker.Items.Count!=count+1 || !picker.GetItemText(picker.Items[0]).StartsWith("Auto"))
                throw new Exception("Expected Auto and only the detected devices");
            verify(picker);
        }
    }
    static void Select(ComboBox picker,int index,string expected){
        picker.SelectedIndex=index;
        typeof(ComboBox).GetMethod("OnSelectionChangeCommitted",BindingFlags.NonPublic|BindingFlags.Instance)
            .Invoke(picker,new object[]{EventArgs.Empty});
        if(File.ReadAllText(Preference).Trim()!=expected)throw new Exception("Selection did not save "+expected);
    }
    [STAThread] public static int Main(string[] args){
        try{return Run(args);}
        catch(Exception error){Console.Error.WriteLine(error);return 1;}
    }
    static int Run(string[] args){
        Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
        if(File.Exists("devices.txt")){
            if(args.Length!=1 || args[0]!="--list-gpus")return 2;
            Console.OutputEncoding=new UTF8Encoding(false);
            Console.Write(File.ReadAllText("devices.txt"));
            return 0;
        }
        var assembly=Assembly.LoadFrom("USMProject.exe");
        dialog=assembly.GetType("USMProject.PerformanceDialog",true);
        Directory.CreateDirectory(".launcher");
        File.WriteAllText(Preference,Second);
        string selectedName=null;
        Check(C+A+B+A+Cpu+Invalid,3,p=>{
            if(p.SelectedIndex<1 || !p.Text.Contains(Model))throw new Exception("Saved card not selected");
            selectedName=p.Text;
            string first=null;
            int n=0;
            for(int i=1;i<p.Items.Count;i++){
                string label=p.GetItemText(p.Items[i]);
                if(label.Contains(Model)){
                    if(label==first)throw new Exception("Identical card names need distinct labels");
                    first=label;
                    n++;
                }else if(!label.Contains(Radeon))throw new Exception("Missing UTF-8 device name");
            }
            if(n!=2)throw new Exception("Missing duplicate GPU");
            Select(p,p.SelectedIndex,Second);
        });
        Check(B+C+A,3,p=>{
            if(p.SelectedIndex<1 || p.Text!=selectedName)throw new Exception("Selection lost after enumeration order changed");
            Select(p,p.SelectedIndex,Second);
            for(int i=1;i<p.Items.Count;i++){
                if(p.GetItemText(p.Items[i]).Contains(Radeon)){Select(p,i,BuiltIn);return;}
            }
            throw new Exception("Integrated GPU missing");
        });
        Check(A+C,2,p=>{if(!p.Text.Contains(Radeon))throw new Exception("PCI preference lost");});
        Check(A,1,p=>{if(p.SelectedIndex!=0)throw new Exception("Missing adapter should fall back to Auto");});
        if(File.ReadAllText(Preference).Trim()!=BuiltIn)throw new Exception("Opening the dialog replaced a disconnected GPU preference");
        File.WriteAllText(Preference,"nvidia");
        Check(C+A,2,p=>{
            if(!p.Text.Contains(Model))throw new Exception("Legacy preference lost");
            Select(p,0,"auto");
        });
        Check("",0,p=>{if(p.SelectedIndex!=0)throw new Exception("Empty GPU list needs Auto");});
        return 0;
    }
}
'@
    Copy-Item -LiteralPath "$work\PickerTest.exe" -Destination "$bin\asset_viewer_win32.exe"
    foreach($edition in 'standard','original'){
        & "$root\launcher\build.ps1" -Portable -Original:($edition -eq 'original') -Destination $work | Out-Null
        $child=Start-Process -FilePath "$work\PickerTest.exe" -WorkingDirectory $work -WindowStyle Hidden -PassThru -RedirectStandardError "$work\error.txt"
        $null=$child.Handle
        if(!$child.WaitForExit(100000)){$child.Kill();throw "GPU picker timed out for $edition"}
        $child.WaitForExit()
        if($child.ExitCode){throw "GPU picker failed for $edition. $([IO.File]::ReadAllText("$work\error.txt"))"}
        Write-Output "PASS $edition GPU picker, identical names, reorder, persistence and fallback"
    }
}finally{
    $dir=Get-Item -LiteralPath $work -Force
    if($dir.FullName -ne $work -or $dir.Name -ne $name -or ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        throw 'Unexpected test directory'
    }
    Remove-Item -LiteralPath $dir.FullName -Force -Recurse
}
