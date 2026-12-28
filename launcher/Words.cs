using System;
using System.Globalization;
using System.IO;

namespace OpenUSM {
internal enum TextId {
    Original, Remaster, Browse, Language, Verify, Details, Exit, Accept, Back, Choose, SelectPC,
    Checking, NoCopy, InvalidFolder, OneFile, BadFiles, Verified, NotBuilt, Build, Error,
    Missing, Size, Changed, LaunchError, OnlyOriginal, SelectLang, Hint, SaveFailed
}
internal static class Words {
    internal static readonly string[] Names={"English","Français","Deutsch","Español","Italiano"};
    internal static readonly string[] Codes={"english","french","german","spanish","italian"};
    static readonly string[][] Copy={
        new[]{
            "Play Original","Play Remaster","Choose folder","Language","Verify files","View report","Exit","Select","Back",
            "Choose your Ultimate Spider-Man PC folder containing Data.","Choose your PC game folder",
            "Checking your copy","Choose a folder or drop it here to enable play.","Game folder not found",
            "Check one file","Check these files ({0})","Copy verified   /   {0} files","OpenUSM needs to be built",
            "Run BUILD.bat and reopen the launcher.","Unable to continue","Missing","Incorrect size","Content mismatch",
            "Could not start the game.","This edition only includes Original.","Language","Choose the language for the launcher and the game.","Could not save your choice."
        },
        new[]{
            "Jouer à Original","Jouer au Remaster","Choisir un dossier","Langue","Vérifier les fichiers","Voir le rapport","Quitter","Valider","Retour",
            "Choisissez le dossier du jeu PC Ultimate Spider-Man qui contient Data.","Choisissez le dossier du jeu PC",
            "Vérification du jeu","Choisissez un dossier ou déposez-le ici pour jouer.","Dossier du jeu introuvable",
            "Un fichier à vérifier","Fichiers à vérifier ({0})","Jeu vérifié   /   {0} fichiers","Compilation requise",
            "Lancez BUILD.bat, puis rouvrez le lanceur.","Impossible de continuer","Fichier manquant","Taille incorrecte","Contenu différent",
            "Impossible de lancer le jeu.","Seule la version Original est incluse.","Langue","Choisissez la langue du lanceur et du jeu.","Impossible de mémoriser votre choix."
        },
        new[]{
            "Original spielen","Remaster spielen","Ordner wählen","Sprache","Dateien überprüfen","Bericht anzeigen","Beenden","Wählen","Zurück",
            "Wähle den PC-Spielordner von Ultimate Spider-Man mit dem Unterordner Data.","Wähle deinen Spielordner",
            "Spiel wird überprüft","Zum Spielen einen Ordner wählen oder hierher ziehen.","Spielordner nicht gefunden",
            "Eine Datei überprüfen","Dateien überprüfen ({0})","Spiel überprüft   /   {0} Dateien","OpenUSM muss kompiliert werden",
            "Führe BUILD.bat aus und öffne den Launcher erneut.","Vorgang fehlgeschlagen","Datei fehlt","Falsche Größe","Inhalt weicht ab",
            "Spiel konnte nicht gestartet werden.","Diese Ausgabe enthält nur das Original.","Sprache","Wähle die Sprache für Launcher und Spiel.","Auswahl konnte nicht gespeichert werden."
        },
        new[]{
            "Jugar Original","Jugar Remaster","Elegir carpeta","Idioma","Verificar archivos","Ver informe","Salir","Aceptar","Volver",
            "Seleccioná la carpeta de Ultimate Spider-Man para PC que contiene Data.","Elegí tu copia de PC",
            "Verificando tu copia","Elegí una carpeta o soltala acá para habilitar el juego.","No se encontró el juego",
            "Revisá un archivo","Revisá {0} archivos","Copia verificada   /   {0} archivos","Falta compilar OpenUSM",
            "Abrí BUILD.bat y volvé a iniciar el launcher.","No se pudo continuar","Falta","Tamaño incorrecto","No coincide el contenido",
            "No se pudo abrir el juego.","Esta edición incluye solo Original.","Idioma","Elegí el idioma del launcher y del juego.","No se pudo guardar la elección."
        },
        new[]{
            "Gioca a Original","Gioca a Remaster","Scegli cartella","Lingua","Verifica file","Mostra rapporto","Esci","Conferma","Indietro",
            "Scegli la cartella di Ultimate Spider-Man per PC che contiene Data.","Scegli la tua copia per PC",
            "Verifica in corso","Scegli una cartella o trascinala qui per giocare.","Cartella del gioco non trovata",
            "Controlla un file","File da controllare ({0})","Copia verificata   /   {0} file","È necessario compilare OpenUSM",
            "Esegui BUILD.bat e riapri il launcher.","Impossibile continuare","File mancante","Dimensione errata","Contenuto diverso",
            "Impossibile avviare il gioco.","Questa edizione include solo Original.","Lingua","Scegli la lingua del launcher e del gioco.","Impossibile salvare la scelta."
        }
    };
    internal static int Current=3;
    static string FileName { get { return Path.Combine(Game.Cache,"language.txt"); } }
    internal static string Get(TextId id){return Copy[Current][(int)id];}
    internal static string Count(TextId id,int n){return String.Format(CultureInfo.CurrentCulture,Get(id),n);}
    internal static string Code {get{return Codes[Current];}}
    internal static void Load(){
        try{
            if(File.Exists(FileName)){
                int key=Array.IndexOf(Codes,File.ReadAllText(FileName).Trim());
                if(key>=0){Current=key;return;}
            }
            string options=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"OpenUSM","graphics.txt");
            if(File.Exists(options)){
                foreach(string line in File.ReadLines(options)){
                    int n;
                    if(line.StartsWith("language ",StringComparison.Ordinal) && Int32.TryParse(line.Substring(9),out n) && n>=0 && n<Codes.Length){Current=n;break;}
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
    internal static void Save(int n){
        Game.Save(FileName,Codes[n]);
        Current=n;
    }
}
}
