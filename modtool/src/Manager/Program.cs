// NATIVE. Keep the desktop library and regression fixtures completely separate.
using System;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using UsmModTool.Core;
using UsmModTool.Gui;

[assembly: System.Reflection.AssemblyTitle("USMProject Mods")]
[assembly: System.Reflection.AssemblyProduct("USMProject")]

namespace UsmModTool
{
    internal static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            var repo=Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"..\.."));
            var tests=Environment.GetEnvironmentVariable("OPENUSM_MODTOOL_WORK");
            if(string.IsNullOrEmpty(tests)) tests=Path.Combine(repo,@"build\modtool");
            string Option(string name,string otherwise)
            {
                int i=Array.IndexOf(args,name);
                return i>=0 && i+1<args.Length?args[i+1]:otherwise;
            }
            bool shots=args.Contains("--captures"),test=shots || args.Contains("--self-test");
            var log=new StringBuilder();
            try
            {
                CultureInfo.DefaultThreadCurrentCulture=CultureInfo.InvariantCulture;
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                if(test)
                {
                    Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
                    // The tests pump messages by hand: the context has to stay between one pump and the next.
                    WindowsFormsSynchronizationContext.AutoInstall=false;
                    System.Threading.SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
                    var root=Safe.Below(tests,"test-"+Safe.Stamp());
                    Safe.Ensure(root);
                    log.AppendLine(root);
                    L.Code=Option("--lang","en");
                    if(shots)
                    {
                        // USMProjectMods.exe --captures --size 1280x780 --scale 1.5 --lang en --theme light --out folder
                        var size=Option("--size","1280x780").Split('x').Select(int.Parse).ToArray();
                        var ws=new Workspace(repo,root);
                        ws.Settings["theme"]=Option("--theme","dark");
                        Captures.Furnish(ws,"example.musica","example.modelo_huesos");
                        Captures.All(ws,Path.GetFullPath(Option("--out",root)),size[0],size[1],float.Parse(Option("--scale","1"),CultureInfo.InvariantCulture),
                            !args.Contains("--no-viewer"),text=>log.AppendLine("CHECK · "+text));
                        var none=new Workspace(repo,Path.Combine(root,"empty"));
                        none.Settings["theme"]=Option("--theme","dark");
                        Captures.Empty(none,Path.GetFullPath(Option("--out",root)),size[0],size[1],float.Parse(Option("--scale","1"),CultureInfo.InvariantCulture));
                        foreach(var key in L.Missing) log.AppendLine("NO TEXT · "+key);
                    }
                    else Exercise(repo,root,log);
                    log.AppendLine("PASS");
                }
                else
                {
                    Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
                    Application.ThreadException+=(s,e)=>{if(Shell.Now!=null && !Shell.Now.IsDisposed)Shell.Now.Fail(e.Exception);};
                    var install=Option("--install-package",null);
                    var ws=new Workspace(repo,modsFolder:install==null?null:Option("--mods-root",null));
                    var preferred=ws.Settings["language"];
                    if(!L.Codes.Contains(preferred)) preferred=CultureInfo.CurrentUICulture.TwoLetterISOLanguageName;
                    L.Code=preferred;
                    ws.Reload();
                    if (install!=null)
                    {
                        Json.Check(Package.IsPackage(install),L.T("Choose a .usmmod package."));
                        ws.Install(Package.Import(install));
                    }
                    else Application.Run(new Shell(ws));
                }
                return 0;
            }
            catch(Exception e)
            {
                if(test)log.AppendLine(e.ToString());
                else MessageBox.Show(e.Message,"USMProject Mods",MessageBoxButtons.OK,MessageBoxIcon.Error);
                return 1;
            }
            finally
            {
                if(test)
                {
                    Safe.Direct(tests);
                    string path=Path.Combine(tests,"test.log");
                    Safe.Atomic(path,log.ToString(),File.Exists(path)?Safe.Read(path):null,tests);
                }
            }
        }
        static void Exercise(string repo,string root,StringBuilder log)
        {
            void Pass(bool pass,string msg)
            {
                Json.Check(pass,"FALLÓ · "+msg);
                log.AppendLine("OK · "+msg);
            }
            void Reject(Action run,string msg)
            {
                try {run();}
                catch(InvalidDataException) {log.AppendLine("OK · "+msg);return;}
                throw new InvalidOperationException("No se rechazó · "+msg);
            }
            TexModTests.Check(root, Pass, Reject);
            var install=Path.Combine(root,"test folder");
            var wiki=Path.Combine(install,"index.html");
            Pass(ViewerPage.WikiLink(wiki,0x0DC218AA,"game")=="https://ultimatespidermanproject.github.io/modding/#q=0x0DC218AA&type=Textures&pack=GAME","wiki online sin archivos locales");
            Safe.New(wiki,Array.Empty<byte>());
            Pass(ViewerPage.WikiLink(wiki,1,null).EndsWith("test%20folder/index.html#q=0x00000001&type=Textures"),"preferir wiki local");
            var command=new Workspace(install,install).PlayCommand();
            Pass(command.FileName==Path.Combine(install,"Play.cmd") && command.UseShellExecute && command.Arguments=="remaster","desarrollo sin indicador");
            Safe.New(Path.Combine(install,"USMProject.edition"),Json.Utf8.GetBytes("\uFEFFstandard\r\n"));
            var legacy=Path.Combine(install,"OpenUSM.exe");
            Safe.New(legacy,Array.Empty<byte>());
            Pass(new Workspace(install,install).PlayCommand().FileName==legacy,"compatibilidad con el launcher anterior");
            Safe.New(Path.Combine(install,"USMProject.exe"),Array.Empty<byte>());
            var portable=new Workspace(install,install);
            command=portable.PlayCommand();
            Pass(portable.HasRemaster && command.FileName==Path.Combine(install,"USMProject.exe") && !command.UseShellExecute &&
                command.WorkingDirectory==install && command.Arguments=="--play-remaster","Remaster portátil sin fuentes");
            portable.Library.Edition="original";
            Pass(portable.PlayCommand().Arguments=="--play-original","Original en paquete estándar");
            var oldFolder=Path.Combine(install,"portable");
            Safe.New(Path.Combine(oldFolder,"USMProject.exe"),Array.Empty<byte>());
            Safe.New(Path.Combine(oldFolder,"game_folder.txt"),Json.Utf8.GetBytes("PC"));
            var oldBuild=new Workspace(oldFolder,oldFolder);
            Pass(oldBuild.Mods==Path.Combine(oldFolder,@"USMProject\mods") &&
                oldBuild.StateFile==Path.Combine(oldFolder,@"local\USMProject\mods.json"),"New installation paths");
            Directory.CreateDirectory(Path.Combine(root,@"openusm\mods"));
            Pass(oldBuild.HasRemaster && oldBuild.PlayCommand().FileName==Path.Combine(oldFolder,"USMProject.exe"),
                "Legacy portable folders use the launcher when Play.cmd is absent");
            var classic=Path.Combine(install,"classic");
            Safe.New(Path.Combine(classic,"USMProject.edition"),Json.Utf8.GetBytes("original"));
            var original=new Workspace(classic,classic);
            Pass(!original.HasRemaster && original.Library.Edition=="original" && original.PlayCommand().Arguments=="--play-original","paquete solo Original");
            Safe.New(Path.Combine(root,@"local\OpenUSM\mods.json"),Json.Utf8.GetBytes("{\"editing\":true,\"worn\":[\"example.skin\"],\"enabled\":[],\"order\":[]}"));
            var ws=new Workspace(repo,root);
            Pass(ws.Mods==Path.Combine(root,@"openusm\mods") &&
                ws.StateFile==Path.Combine(root,@"local\OpenUSM\mods.json"),"Existing library and profile");
            var lib=ws.Library;
            Pass(lib.All.Count==0 && ws.Samples.Count>=9 && ws.Samples.Values.All(m=>m.Info.Example && !m.Info.Enabled),"biblioteca limpia y "+ws.Samples.Count+" ejemplos embebidos");
            var gameplayPreview="example_mod_menu";
            var previewManifest=Path.Combine(ws.Mods,gameplayPreview,"mod.json");
            Safe.New(previewManifest,Json.Utf8.GetBytes("{\"format\":1,\"id\":\"example_mod_menu\",\"name\":\"Preview\",\"author\":\"Test\",\"version\":\"1.0\",\"type\":\"texture\",\"changes\":[]}"));
            ws.Reload();
            Pass(lib.All.Count==0 && File.Exists(previewManifest) && !ws.Samples.ContainsKey(gameplayPreview),
                "The gameplay preview is hidden and its existing files are preserved");
            Reject(()=>ws.Install(Package.Import(previewManifest)),"Reserved gameplay example");
            const string a="example.conflicto_a",b="example.conflicto_b";
            Mod Find(string id)=>lib.All.Single(x=>x.Id==id);
            foreach(var sample in ws.Samples.Values.OrderBy(s=>s.Info.Id))ws.Install(sample);
            Pass(lib.All.All(m=>m.Valid && !m.Enabled),"instalación desactivada");
            Reject(()=>ws.Install(ws.Samples[a]),"ID duplicado");
            Find(a).Enabled=Find(b).Enabled=true;
            lib.Resolve();
            Pass(Find(a).Conflicts.Count==1 && lib.Clashes.Single().Winner==Find(b) && lib.Clashes.Single().Loser==Find(a),"prioridad por orden");
            lib.Move(Find(b),-1);
            Pass(Find(a).Conflicts.Count==1 && lib.Clashes.Single().Winner==Find(a),"orden invertido");
            ws.Store();ws.Reload();
            var profile=Json.Parse(Safe.Read(ws.StateFile));
            Pass((bool)profile["editing"] && Find("example.skin").Worn && Find(a).Enabled && Find(b).Enabled,"estado, edición y traje");
            var retired=ws.Retire(Find("example.texto"));
            Pass(!lib.All.Any(x=>x.Id=="example.texto") && Directory.Exists(retired),"retiro reversible");
            Reject(()=>ws.Return(root),"restaurar fuera de la carpeta de retiros");
            Pass(!ws.Return(retired).Enabled && Find("example.texto").Valid,"restauración desactivada");
            var item=Find(a);
            string modified=item.Raw.Replace(item.Name,"Prueba A");
            ws.Edit(item,modified,true);
            Pass(Find(a).Name=="Prueba A" && Directory.GetFiles(ws.Backups,"*-mod.json").Length==1,"edición y copia automática");
            Reject(()=>ws.Edit(item,item.Raw,true),"edición obsoleta");
            ws.Edit(Find(a),item.Raw,true);
            var archive=ws.Zip(Find(a),false);
            Pass(Package.Import(archive).Info.Id==a && Package.Import(Path.Combine(item.PathName,"mod.json")).Info.Id==a,"ida y vuelta por ZIP y mod.json");
            var sharedPackage=ws.Zip(item,false,share:true);
            var imported=Package.Import(sharedPackage);
            Pass(Package.IsPackage(sharedPackage) && imported.Info.Id==a && !imported.Files.ContainsKey("usm-package.json"),
                 "exporta e importa .usmmod con versión de paquete");
            var foreignPackage=Path.Combine(root,"legacy.usmmod");
            File.Copy(archive,foreignPackage);
            Reject(()=>Package.Import(foreignPackage),".usmmod sin encabezado");
            var newer=Path.Combine(root,"newer.usmmod");
            File.Copy(sharedPackage,newer);
            using (var output=File.Open(newer,FileMode.Open,FileAccess.ReadWrite))
            using (var zip=new ZipArchive(output,ZipArchiveMode.Update))
            {
                zip.GetEntry("usm-package.json").Delete();
                using (var stream=zip.CreateEntry("usm-package.json").Open())
                using (var writer=new StreamWriter(stream,Json.Utf8))
                    writer.Write("{\"format\":\"usmproject.mod\",\"version\":2}");
            }
            Reject(()=>Package.Import(newer),".usmmod con versión desconocida");
            Pass(Directory.GetFiles(ws.BackupAll(),"*.zip").Length==lib.All.Count,"respaldo de biblioteca");
            Reject(()=>Json.Parse("{\"x\":1,\"x\":1}"),"clave JSON duplicada");
            Reject(()=>Mod.Parse(item.Raw.Replace("sample.png","../p.png")),"ruta relativa insegura");
            Reject(()=>Safe.Relative("C:/fuera.txt"),"unidad absoluta");
            Reject(()=>Safe.Relative("CON.txt"),"nombre reservado");
            void BadZip(string path,int flags)
            {
                using(var stream=new MemoryStream())
                {
                    using(var zip=new ZipArchive(stream,ZipArchiveMode.Create,true))
                    {
                        var entry=zip.CreateEntry(path);
                        entry.ExternalAttributes=flags;
                        var bytes=Json.Utf8.GetBytes(item.Raw);
                        using(var output=entry.Open())output.Write(bytes,0,bytes.Length);
                    }
                    stream.Position=0;Package.Archive(stream);
                }
            }
            Reject(()=>BadZip("../mod.json",0),"salida de ZIP");
            Reject(()=>BadZip("mod.json",unchecked((int)0xa0000000)),"vínculo en ZIP");
            var left=Find(a);var right=Find(b);
            left.Changes[0].Pack="p";right.Changes[0].Pack="q";
            lib.Resolve();Pass(left.Conflicts.Count==0,"packs distintos");
            right.Changes[0].Pack="p";
            var named=left.Changes[0];
            Pass(Change.Resource("0x"+named.Hash.ToString("x8"))==Change.Resource("nat_sky_day") && named.Hash==Names.Hash("NAT_SKY_DAY"),"hash del juego");
            left.Requires=new[]{b};right.Requires=new[]{a};
            lib.Resolve();Pass(!left.Valid && !right.Valid,"dependencia circular");
            right.Requires=Array.Empty<string>();right.Enabled=false;
            lib.Resolve();Pass(!left.Valid,"requisito inactivo");
            right.Enabled=true;left.Editions=new[]{lib.Edition=="original"?"remaster":"original"};
            lib.Resolve();Pass(!left.Valid,"edición incompatible");
            left.Editions=Array.Empty<string>();left.Incompatible=new[]{b};
            lib.Resolve();Pass(!left.Valid && !right.Valid,"incompatibilidad explícita");
            ws.Reload();
            var preset=ModPreset.Capture(lib,"Cielo de prueba").Save(ws);
            var initialOrder=lib.All.Select(m=>m.Id).ToArray();
            var linked=Safe.Read(ws.StateFile);
            Reject(()=>preset.Save(ws),"nombre de perfil repetido");
            Pass(new ModPreset(preset.Original.Replace("usmproject_profile","openusm_profile")).Order.SequenceEqual(preset.Order),"Existing profile import");
            Reject(()=>new ModPreset(preset.Original.Replace("usmproject_profile","unknown")),"perfil de otra aplicación");
            foreach(var mod in lib.All) mod.Enabled=false;
            lib.All.Reverse();
            lib.Edition="original";
            var presets=ModPreset.List(ws,out var invalid);
            Pass(invalid==0 && presets.Count==1,"perfil guardado y leído");
            presets.Single().Apply(lib);
            Pass(initialOrder.SequenceEqual(lib.All.Select(m=>m.Id)) && Find(a).Enabled && Find(b).Enabled
                && lib.Edition==preset.Edition && Safe.Read(ws.StateFile)==linked,"perfiles, prioridad y edición sin tocar mods.json");
            var absent=new ModPreset(preset.Original.Replace(a,"test.absent"));
            Reject(()=>absent.Apply(lib),"perfil con mod activo ausente");
            var retiredForTest=Find(a);
            retiredForTest.Fixed.Add("Error de manifiesto simulado");
            lib.All.Reverse();
            Reject(()=>preset.Apply(lib),"perfil incompatible");
            Pass(lib.All.Select(m=>m.Id).SequenceEqual(initialOrder.Reverse()),"restauración del orden tras error");
            retiredForTest.Fixed.Remove("Error de manifiesto simulado");
            preset.Apply(lib);
            preset.Archive(ws);
            Pass(ModPreset.List(ws,out _).Count==0 && Directory.GetFiles(Path.Combine(ws.Backups,"Perfiles"),"*.json").Length==1,
                 "archivo reversible de perfiles");
            var source=Path.Combine(item.PathName,"sample.png");
            var draft=new Draft{Name="Cielo Ñandú",Author="Ana B."};
            draft.Add(source,"texture","NAT_SKY_DAY","SKY");
            Pass(draft.Suggested=="ana_b.cielo_nandu" && draft.Problem(draft.Items[0])==null,"ID sugerido y archivo válido");
            var created=ws.Install(draft.Build());
            Pass(!created.Enabled && created.Valid && created.Changes.Single().Pack=="sky","creación desde archivo y pack");
            var suit=new Draft{Name="Traje",Author="Ana",Wear=2,Edition=2};
            suit.Add(source,"texture","ven_body");
            var made=Mod.Parse(Json.Utf8.GetString(suit.Build().Files["mod.json"]));
            Pass(made.Variant && made.Type=="skin" && made.Editions.Single()=="remaster","traje nuevo para Venom");
            suit.Items[0].Kind="music";
            Pass(suit.Problem(suit.Items[0])!=null,"clase que no corresponde al archivo");
            Pass(new Draft{Name="Vacío",Author="Ana",Type="sound"}.Build().Info==null,"plantilla vacía");
            var kept=new Settings(Path.Combine(root,"ajustes.json"));
            kept["language"]="fr";
            Pass(new Settings(Path.Combine(root,"ajustes.json"))["language"]=="fr" && !L.Broken().Any(),"preferencias y tabla de idiomas");
            Window(ws,root,log,Pass);
            if(Game.Locate(ws.Game)==null) {log.AppendLine("Visor omitido. No se encontró el juego.");return;}
            var game=new Game(ws.Game);
            var pack=game.Open("ULTIMATE_SPIDERMAN");
            var name=Game.Models(pack).First(m=>m.Bones>0).Name;
            ViewerState.Pick(pack,name,out var file,out var mf,out var mesh);
            var scene=Scene.From(game,pack,file,mf,mesh);
            var glb=Exporter.Glb(game,pack,file,mf,mesh,false);
            Pass(scene!=null && glb.Length>16 && BitConverter.ToUInt32(glb,0)==0x46546c67,"visor y exportación GLB en memoria");
            var costume=game.Open("ARACHNO_MAN_COSTUME");
            var local=game.Texture(costume,0x23C02AD7,out var own);
            var shared=game.Texture(costume,0x0DC218AA,out var provider);
            var link=ViewerPage.WikiLink(wiki,0x0DC218AA,provider);
            Pass(local!=null && shared!=null && own.ToUpperInvariant()=="ARACHNO_MAN_COSTUME" &&
                provider.ToUpperInvariant()=="GAME" && link.EndsWith("#q=0x0DC218AA&type=Textures&pack=GAME") &&
                link.Contains("test%20folder"), "shader wiki links to local and shared texture sources");
            var animations=new Animations(game);
            var clips=animations.For(file.Hash);
            var pose=clips.OrderBy(c=>c.Frames).Take(20).Select(c=>animations.Open(c,pack,file.Hash,mf.Data,mesh.Index)).FirstOrDefault(p=>p!=null);
            Pass(pose!=null && pose.Frames>0 && pose.Bones>0,"lector nativo de animaciones · "+clips.Count+" clips");
        }
        // The window itself, hidden: pending changes survive an import, and every screen fits in each size, scale and language.
        static void Window(Workspace ws,string root,StringBuilder log,Action<bool,string> pass)
        {
            Captures.Furnish(ws);
            var lib=ws.Library;
            using(var shell=Captures.Window(ws,1100,700,1))
            {
                var first=lib.All.First(m=>!m.Enabled);
                string on=first.Id,before=Safe.Read(ws.StateFile);
                shell.Turn(first,true);
                shell.Place_(first,2);
                pass(shell.CheckStudio(),"toolbar, hover help and live language selection with a pending change");
                var order=lib.All.Select(m=>m.Id).ToList();
                shell.Create(new Draft{Name="Otro",Author="Ana"}.Build());
                pass(shell.Dirty && lib.All.Single(m=>m.Id==on).Enabled && lib.All.Select(m=>m.Id).Take(order.Count).SequenceEqual(order)
                    && Safe.Read(ws.StateFile)==before,"los cambios sin guardar sobreviven a una importación");
                shell.Remove(lib.All.Single(m=>m.Id=="ana.otro"));
                pass(shell.Dirty && lib.All.Single(m=>m.Id==on).Enabled && ws.RetiredMods().Count>0,"y a un retiro");
                shell.Persist();
                pass(!shell.Dirty && Json.List(Json.Parse(Safe.Read(ws.StateFile)),"enabled").Contains(on),"guardar desde la ventana");
                shell.Turn(lib.All.Single(m=>m.Id==on),false);shell.Discard();
                pass(!shell.Dirty && lib.All.Single(m=>m.Id==on).Enabled,"descartar cambios");
                var clash=lib.Clashes.First();
                shell.Place_(clash.Loser,lib.All.IndexOf(clash.Winner));
                pass(lib.Clashes.First().Winner==clash.Loser,"hacer ganar al otro mod");
                shell.Discard();
                var all=Enumerable.Range(0,9).All(i=>shell.Press(Keys.Control|(Keys.D1+i)) && (int)shell.Where==i);
                pass(all && shell.Press(Keys.Control|Keys.P) && shell.Where==Place.Profiles && shell.Press(Keys.Control|Keys.N) && shell.Where==Place.Create,"atajos de pantallas");
                shell.Go(Place.Library);
                var moved=lib.All[1];
                shell.SelectedPath=moved.PathName;
                shell.Changed();
                shell.Press(Keys.Alt|Keys.Up);
                bool rose=lib.All[0]==moved && shell.Dirty;
                shell.Press(Keys.Control|Keys.S);
                pass(rose && !shell.Dirty && Json.List(Json.Parse(Safe.Read(ws.StateFile)),"order")[0]==moved.Id,"Alt + flecha y Ctrl + S");
                shell.Press(Keys.Control|Keys.F);
                pass(shell.ActiveControl is TextBox,"Ctrl + F lleva a la búsqueda");
                shell.Press(Keys.F5);
                pass(!shell.Dirty && shell.Where==Place.Library,"F5");
                var zipped=ws.Zip(lib.All.Single(m=>m.Id=="example.texto"),false);
                lib.All.Single(m=>m.Id=="example.texto").Enabled=false;
                ws.Store();
                shell.Remove(lib.All.Single(m=>m.Id=="example.texto"));
                shell.Dropped(new[]{zipped});
                pass(lib.All.Any(m=>m.Id=="example.texto") && shell.Where==Place.Library,"soltar un ZIP");
                shell.Dropped(new[]{Path.Combine(lib.All.Single(m=>m.Id=="example.textura").PathName,"sample.png")});
                pass(shell.Where==Place.Create && shell.Draft.Items.Single().Kind=="texture","soltar una textura empieza un mod");
                TexModTests.Queue(shell,root,pass);
            }
            int screens=0;
            var problems=new System.Collections.Generic.List<string>();
            foreach(var (w,h,scale) in new[]{(1100,700,1f),(1920,1040,1f),(1650,1050,1.5f),(2200,1400,2f),(1920,1040,2f)})
            foreach(var code in L.Codes)
            {
                L.Code=code;ws.Reload();
                using(var shell=Captures.Window(ws,w,h,scale,false))
                foreach(Place place in Enum.GetValues(typeof(Place)))
                {
                    if(place==Place.Editor) shell.Edit(lib.All.First()); else shell.Go(place);
                    // With something to save, the bar on top has one more button.
                    if(place==Place.Library) shell.Turn(lib.All.First(m=>m.Fixed.Count==0),!lib.All.First(m=>m.Fixed.Count==0).Enabled);
                    problems.AddRange(Captures.Check(shell).Select(p=>code+" "+w+"x"+h+"@"+scale+" "+place+" "+p));
                    screens++;
                    if (place==Place.Create)
                    {
                        shell.Draft=TexMod.Prepare(TexMod.Load(Path.Combine(root,"texmod","sample.tpf")),null);
                        shell.Draft.Items.Single().Candidates=new[]{"US_BODY_HIGH", "ALT [GAME]"};
                        shell.Go(Place.Create);
                        problems.AddRange(Captures.Check(shell).Select(p=>code+" "+w+"x"+h+"@"+scale+" TexMod "+p));
                        screens++;
                    }
                }
            }
            L.Code="en";ws.Reload();
            foreach(var p in problems.Take(60)) log.AppendLine("NO ENTRA · "+p);
            pass(problems.Count==0,screens+" pantallas sin texto cortado ni controles encimados");
            foreach(var key in L.Missing) log.AppendLine("SIN TRADUCIR · "+key);
            pass(L.Missing.Count==0,"todos los textos tienen sus cinco idiomas");
        }
    }
}
