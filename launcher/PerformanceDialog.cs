using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace USMProject {
internal sealed class PerformanceDialog:Form {
    const string IssueUrl="https://github.com/UltimateSpidermanProject/USMProject/issues/new?template=performance.yml";
    static readonly string[][] Texts={
        new[]{"Record performance on launch","Play until you see the issue, then reopen Diagnostics. Review the report here before sharing it publicly on GitHub.","No performance capture yet.","Open logs","Copy report and open GitHub","Close","Paste the copied report into the Performance capture field on GitHub."},
        new[]{"Enregistrer au prochain lancement","Reproduisez le probl\u00e8me, puis rouvrez Diagnostics. V\u00e9rifiez le rapport avant de le publier sur GitHub.","Aucune capture de performances.","Ouvrir les journaux","Copier et ouvrir GitHub","Fermer","Collez le rapport dans le champ Performance capture sur GitHub."},
        new[]{"Leistung beim n\u00e4chsten Start aufzeichnen","Spielen Sie bis zum Problem und \u00f6ffnen Sie Diagnose erneut. Pr\u00fcfen Sie den Bericht vor dem Ver\u00f6ffentlichen auf GitHub.","Noch keine Leistungsaufzeichnung.","Protokolle \u00f6ffnen","Kopieren und GitHub \u00f6ffnen","Schlie\u00dfen","F\u00fcgen Sie den Bericht auf GitHub in das Feld Performance capture ein."},
        new[]{"Capturar rendimiento en el pr\u00f3ximo inicio","Jug\u00e1 hasta reproducir el problema y volv\u00e9 a abrir Diagn\u00f3stico. Revis\u00e1 la captura antes de compartirla p\u00fablicamente en GitHub.","Todav\u00eda no hay una captura.","Abrir registros","Copiar y abrir GitHub","Cerrar","Peg\u00e1 la captura en el campo Performance capture de GitHub."},
        new[]{"Registra le prestazioni al prossimo avvio","Riproduci il problema, poi riapri Diagnostica. Controlla il rapporto prima di pubblicarlo su GitHub.","Nessuna registrazione delle prestazioni.","Apri i registri","Copia e apri GitHub","Chiudi","Incolla il rapporto nel campo Performance capture su GitHub."},
        new[]{"Registrar o desempenho na pr\u00f3xima inicializa\u00e7\u00e3o","Jogue at\u00e9 reproduzir o problema e reabra Diagn\u00f3stico. Confira o relat\u00f3rio antes de public\u00e1-lo no GitHub.","Ainda n\u00e3o h\u00e1 uma captura.","Abrir registros","Copiar e abrir o GitHub","Fechar","Cole o relat\u00f3rio no campo Performance capture do GitHub."}
    };

    static readonly string[][] GpuText={
        new[]{"GPU on next launch","Auto (dedicated first)","Integrated","System order","Last GPU"},
        new[]{"GPU au prochain lancement","Auto (GPU d\u00e9di\u00e9 en priorit\u00e9)","Int\u00e9gr\u00e9","Ordre du syst\u00e8me","Dernier GPU"},
        new[]{"GPU beim n\u00e4chsten Start","Auto (dedizierte GPU zuerst)","Integriert","Systemreihenfolge","Letzte GPU"},
        new[]{"GPU en el pr\u00f3ximo inicio","Auto (primero la dedicada)","Integrada","Orden del sistema","\u00daltima GPU"},
        new[]{"GPU al prossimo avvio","Auto (prima la dedicata)","Integrata","Ordine di sistema","Ultima GPU"},
        new[]{"GPU na pr\u00f3xima inicializa\u00e7\u00e3o","Auto (priorizar dedicada)","Integrada","Ordem do sistema","\u00daltima GPU"}
    };
    // The game owns Vulkan. Show its most recent startup record rather than
    // inferring which card rendered the session from Windows monitor data.
    internal static string LastGpu(){
        try {
            FileInfo last=null;
            foreach(var file in new DirectoryInfo(Game.Diagnostics).EnumerateFiles("USMProject-*.txt")){
                int pid;
                if(!Int32.TryParse(Path.GetFileNameWithoutExtension(file.Name).Substring("USMProject-".Length),out pid))continue;
                if(last==null || file.LastWriteTimeUtc>last.LastWriteTimeUtc)last=file;
            }
            if(last==null)return "";
            using(var input=new FileStream(last.FullName,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
            using(var reader=new StreamReader(input)){
                var data=new char[32768];
                string log=new string(data,0,reader.ReadBlock(data,0,data.Length));
                foreach(var line in log.Split('\n')){
                    int from=line.IndexOf("ms GPU=",StringComparison.Ordinal);
                    if(from<0)continue;
                    int to=line.IndexOf(" vendor=",from,StringComparison.Ordinal);
                    if(to>from+7 && to-from<=263)return line.Substring(from+7,to-from-7);
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return "";
    }

    internal PerformanceDialog(){
        var words=Texts[Words.Current];
        Text=Words.Get(TextId.Diagnostics);
        StartPosition=FormStartPosition.CenterParent;
        MinimumSize=new Size(580,435);
        ClientSize=new Size(670,488);
        ShowInTaskbar=false;
        BackColor=Color.FromArgb(12,22,43);
        ForeColor=Color.White;
        var layout=new TableLayoutPanel{Dock=DockStyle.Fill,RowCount=7,ColumnCount=1,Padding=new Padding(14)};
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        Controls.Add(layout);
        var g=GpuText[Words.Current];
        var row=new FlowLayoutPanel{AutoSize=true,Dock=DockStyle.Fill,WrapContents=false};
        row.Controls.Add(new Label{Text=g[0],AutoSize=true,Margin=new Padding(0,5,12,0)});
        var gpu=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=256};
        gpu.Items.AddRange(new object[]{g[1],"NVIDIA","AMD","Intel",g[2],g[3]});
        gpu.SelectedIndex=Game.GpuChoice();
        row.Controls.Add(gpu);
        layout.Controls.Add(row);
        var last=LastGpu();
        layout.Controls.Add(new Label{AutoSize=true,Text=g[4]+"    "+(last.Length==0?"\u2014":last),
            UseMnemonic=false,Margin=new Padding(3,0,3,10),ForeColor=Color.FromArgb(127,221,255)});
        var record=new CheckBox{Text=words[0],AutoSize=true,Checked=File.Exists(Game.PerformanceOptIn)};
        layout.Controls.Add(record);
        layout.Controls.Add(new Label{Text=words[1],AutoSize=true,MaximumSize=new Size(560,0),Margin=new Padding(3,8,3,10)});
        string report=ReadReport();
        var text=new TextBox{Dock=DockStyle.Fill,Multiline=true,ReadOnly=true,WordWrap=false,
            ScrollBars=ScrollBars.Both,Text=report.Length>0?report:words[2],
            BackColor=Color.FromArgb(20,32,57),ForeColor=Color.White};
        layout.Controls.Add(text);
        var status=new Label{AutoSize=true,Margin=new Padding(3,8,3,4)};
        layout.Controls.Add(status);
        var buttons=new FlowLayoutPanel{AutoSize=true,Dock=DockStyle.Fill,WrapContents=false};
        layout.Controls.Add(buttons);
        var logs=new Button{Text=words[3],AutoSize=true};
        var share=new Button{Text=words[4],AutoSize=true,Enabled=report.Length>0};
        var close=new Button{Text=words[5],AutoSize=true,DialogResult=DialogResult.Cancel};
        buttons.Controls.AddRange(new Control[]{logs,share,close});
        CancelButton=close;
        gpu.SelectionChangeCommitted+=(sender,eventArgs)=>{
            try {
                Game.SaveGpuChoice(gpu.SelectedIndex);
                status.Text="";
            }catch(Exception error){
                gpu.SelectedIndex=Game.GpuChoice();
                status.Text=error.GetBaseException().Message;
            }
        };
        record.CheckedChanged+=(sender,eventArgs)=>{
            try {
                if(record.Checked){
                    Directory.CreateDirectory(Game.Cache);
                    File.WriteAllText(Game.PerformanceOptIn,"1");
                } else File.Delete(Game.PerformanceOptIn);
                status.Text="";
            }catch(Exception error){status.Text=error.GetBaseException().Message;}
        };
        logs.Click+=(sender,eventArgs)=>{
            try {
                Directory.CreateDirectory(Game.Diagnostics);
                Process.Start(new ProcessStartInfo(Game.Diagnostics){UseShellExecute=true});
            }catch(Exception error){status.Text=error.GetBaseException().Message;}
        };
        share.Click+=(sender,eventArgs)=>{
            try {
                Clipboard.SetText(report);
                Process.Start(new ProcessStartInfo(IssueUrl){UseShellExecute=true});
                status.Text=words[6];
            }catch(Exception error){status.Text=error.GetBaseException().Message;}
        };
    }

    internal static string ReadReport(){
        try {
            using(var input=new FileStream(Game.PerformanceReport,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
            using(var reader=new StreamReader(input)){
                if(input.Length>64*1024)return "";
                var report=reader.ReadToEnd();
                return report.StartsWith("{\"schema\":1,",StringComparison.Ordinal)?report:"";
            }
        }catch(IOException){return "";}
         catch(UnauthorizedAccessException){return "";}
    }
}
}
