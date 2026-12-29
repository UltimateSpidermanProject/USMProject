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

    internal PerformanceDialog(){
        var words=Texts[Words.Current];
        Text=Words.Get(TextId.Diagnostics);
        StartPosition=FormStartPosition.CenterParent;
        MinimumSize=new Size(540,375);
        ClientSize=new Size(650,420);
        ShowInTaskbar=false;
        BackColor=Color.FromArgb(12,22,43);
        ForeColor=Color.White;
        var layout=new TableLayoutPanel{Dock=DockStyle.Fill,RowCount=5,ColumnCount=1,Padding=new Padding(14)};
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        Controls.Add(layout);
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
