using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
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
        new[]{"GPU on next launch","Auto (dedicated first)","Last GPU","Detecting GPUs…","No Vulkan GPUs detected. Reopen Diagnostics to retry.","Saved GPU unavailable. Auto will be used until it reconnects."},
        new[]{"GPU au prochain lancement","Auto (GPU dédié en priorité)","Dernier GPU","Détection des GPU…","Aucun GPU Vulkan détecté. Rouvrez Diagnostics pour réessayer.","GPU enregistré indisponible. Mode automatique en attendant son retour."},
        new[]{"GPU beim nächsten Start","Auto (dedizierte GPU zuerst)","Letzte GPU","GPUs werden erkannt…","Keine Vulkan-GPU erkannt. Öffne die Diagnose erneut.","Gespeicherte GPU nicht verfügbar. Bis zur Rückkehr gilt die automatische Auswahl."},
        new[]{"GPU en el próximo inicio","Auto (primero la dedicada)","Última GPU","Detectando GPU…","No se detectaron GPU Vulkan. Volvé a abrir Diagnóstico para reintentar.","La GPU guardada no está disponible. Se usará Auto hasta que vuelva a conectarse."},
        new[]{"GPU al prossimo avvio","Auto (prima la dedicata)","Ultima GPU","Rilevamento GPU…","Nessuna GPU Vulkan rilevata. Riapri Diagnostica per riprovare.","GPU salvata non disponibile. Selezione automatica fino alla riconnessione."},
        new[]{"GPU na próxima inicialização","Auto (priorizar dedicada)","Última GPU","Detectando GPUs…","Nenhuma GPU Vulkan detectada. Reabra o Diagnóstico para tentar novamente.","GPU salva indisponível. A seleção será automática até a reconexão."}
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
        var row=new TableLayoutPanel{AutoSize=true,Dock=DockStyle.Fill,ColumnCount=2,RowCount=1};
        row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        row.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        row.Controls.Add(new Label{Text=g[0],AutoSize=true,Margin=new Padding(0,5,12,0)});
        var gpu=new ComboBox{Name="GpuPicker",AccessibleName=g[0],DropDownStyle=ComboBoxStyle.DropDownList,
            Dock=DockStyle.Fill,Enabled=false};
        gpu.Items.Add(g[3]);
        gpu.SelectedIndex=0;
        row.Controls.Add(gpu);
        layout.Controls.Add(row);
        var last=LastGpu();
        layout.Controls.Add(new Label{AutoSize=true,Text=g[2]+"    "+(last.Length==0?"\u2014":last),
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
        var devices=new List<GpuAdapter>();
        Shown+=async (sender,eventArgs)=>{
            try {
                devices=await Task.Run(()=>GpuAdapter.Enumerate());
            }catch(System.ComponentModel.Win32Exception){}catch(InvalidOperationException){}
             catch(IOException){}catch(UnauthorizedAccessException){}catch(AggregateException){}
            if(IsDisposed || Disposing || !Visible)return;
            gpu.BeginUpdate();
            gpu.Items.Clear();
            gpu.Items.Add(g[1]);
            int width=gpu.Width;
            foreach(var adapter in devices){
                gpu.Items.Add(adapter);
                width=Math.Max(width,TextRenderer.MeasureText(adapter.ToString(),gpu.Font).Width+32);
            }
            gpu.DropDownWidth=Math.Min(width,Screen.FromControl(this).WorkingArea.Width);
            string saved=Game.GpuChoice();
            gpu.SelectedIndex=GpuAdapter.SelectedIndex(devices,saved);
            gpu.EndUpdate();
            gpu.Enabled=true;
            if(devices.Count==0)status.Text=g[4];
            else if(gpu.SelectedIndex==0 && saved!="auto")status.Text=g[5];
        };
        gpu.SelectionChangeCommitted+=(sender,eventArgs)=>{
            try {
                var selected=gpu.SelectedItem as GpuAdapter;
                Game.SaveGpuChoice(selected==null?"auto":selected.Id);
                status.Text="";
            }catch(Exception error){
                gpu.SelectedIndex=GpuAdapter.SelectedIndex(devices,Game.GpuChoice());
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
