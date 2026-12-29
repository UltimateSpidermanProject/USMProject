using System;
using System.Globalization;
using System.IO;

namespace USMProject {
internal enum TextId {
    Original, Remaster, Browse, Language, Verify, Details, Exit, Accept, Back, Choose, SelectPC,
    Checking, NoCopy, InvalidFolder, OneFile, BadFiles, Verified, NotBuilt, Build, Error,
    Missing, Size, Changed, LaunchError, OnlyOriginal, SelectLang, Hint, SaveFailed,
    Updates, CheckNow, AutoDownload, Restart, On, Off, Idle, Searching, Downloading, Ready, Current,
    Offline, Failed, Busy, Ahead, RestartHint, OfflineHint, BusyHint, FailedHint,
    PlayHint, AutoHint, ManualHint, Installed, Published, Available, Latest, ReadyToInstall,
    LastCheck, ManualMode,
    Appearance, Background, ChooseImage, SelectionColor, AccentColor, ResetAppearance,
    Automatic, Rooftop, CustomImage, BackgroundHint, ImageHint, ColorHint, ResetHint, BadImage,
    BuildRepaired, BuildPreserved, BuildRetry, PortableHint, Diagnostics
}
internal static class Words {
    internal static readonly string[] Names={"English","Français","Deutsch","Español","Italiano","Português (Brasil)"};
    internal static readonly string[] Codes={"english","french","german","spanish","italian","pt-br"};
    static readonly string[][] Copy={
        new[]{
            "Play Original","Play Remaster","Choose folder","Language","Verify files","View report","Exit","Select","Back",
            "Choose your Ultimate Spider-Man PC folder containing Data.","Choose your PC game folder",
            "Checking your copy","Choose a folder or drop it here to enable play.","Game folder not found",
            "Check one file","Check these files ({0})","Copy verified   /   {0} files","USMProject needs to be built",
            "Run BUILD.bat and reopen the launcher.","Unable to continue","Missing","Incorrect size","Content mismatch",
            "Could not start the game.","This edition only includes Original.","Language","Choose the language for the launcher and the game.","Could not save your choice.",
            "Updates","Check now","Auto-download","Restart and update","On","Off","Not checked","Checking…","Downloading…","Update ready","Up to date",
            "Offline","Update failed","In use","Local version is newer",
            "Choose “Restart and update” to install.","Check your connection and try again.",
            "Close the game, mod manager and extra launchers. Select Check now.","Try again or check your folder permissions.",
            "You can play in the meantime.","The launcher downloads updates when it opens.","Choose Check now to find and download updates.",
            "Installed","Latest release","Available","You have the latest version","Ready to install",
            "Last checked","Automatic downloads are off.",
            "Customize","Background","Choose image…","Selection color","Accent color","Restore defaults",
            "Automatic","Rooftop","My image","Automatic shows the comic once your copy is verified.",
            "Choose or drop a PNG, JPG or BMP here.","Use ← → for presets or Enter to pick a color.",
            "Restore the default background and both colors.","Use a valid PNG, JPG or BMP up to 32 MB and 36 megapixels.",
            "Build scripts repaired","Custom build script preserved","Build repair will retry on next launch",
            "Check the official ZIP and your antivirus alerts."
        },
        new[]{
            "Jouer à Original","Jouer au Remaster","Choisir un dossier","Langue","Vérifier les fichiers","Voir le rapport","Quitter","Valider","Retour",
            "Choisissez le dossier du jeu PC Ultimate Spider-Man qui contient Data.","Choisissez le dossier du jeu PC",
            "Vérification du jeu","Choisissez un dossier ou déposez-le ici pour jouer.","Dossier du jeu introuvable",
            "Un fichier à vérifier","Fichiers à vérifier ({0})","Jeu vérifié   /   {0} fichiers","Compilation requise",
            "Lancez BUILD.bat, puis rouvrez le lanceur.","Impossible de continuer","Fichier manquant","Taille incorrecte","Contenu différent",
            "Impossible de lancer le jeu.","Seule la version Original est incluse.","Langue","Choisissez la langue du lanceur et du jeu.","Impossible de mémoriser votre choix.",
            "Mises à jour","Rechercher","Téléchargement auto.","Relancer et mettre à jour","Oui","Non","Non vérifié","Recherche…","Téléchargement…","Mise à jour prête","À jour",
            "Hors ligne","Échec de la mise à jour","Occupé","Version locale plus récente",
            "Choisissez « Relancer et mettre à jour ».","Vérifiez votre connexion et réessayez.",
            "Fermez le jeu, les outils et autres lanceurs. Cliquez sur Rechercher.","Réessayez ou vérifiez les droits d’accès au dossier.",
            "Vous pouvez jouer en attendant.","Le lanceur télécharge les mises à jour au démarrage.","Choisissez Rechercher pour télécharger les mises à jour.",
            "Version installée","Dernière version","Disponible","Vous avez la dernière version","Prête à installer",
            "Dernière vérification","Le téléchargement automatique est désactivé.",
            "Personnaliser","Fond","Choisir une image…","Sélection","Couleur d’accent","Valeurs par défaut",
            "Automatique","Toit","Mon image","Le mode automatique affiche la BD après vérification.",
            "Choisissez ou déposez ici un fichier PNG, JPG ou BMP.","← → pour les couleurs prédéfinies, Entrée pour choisir.",
            "Rétablit le fond et les deux couleurs par défaut.","Utilisez un PNG, JPG ou BMP valide de 32 Mo et 36 Mpx maximum.",
            "Scripts de compilation réparés","Script de compilation personnalisé conservé","Nouvelle tentative de réparation au démarrage",
            "Vérifiez le ZIP officiel et les alertes de votre antivirus."
        },
        new[]{
            "Original spielen","Remaster spielen","Ordner wählen","Sprache","Dateien überprüfen","Bericht anzeigen","Beenden","Wählen","Zurück",
            "Wähle den PC-Spielordner von Ultimate Spider-Man mit dem Unterordner Data.","Wähle deinen Spielordner",
            "Spiel wird überprüft","Zum Spielen einen Ordner wählen oder hierher ziehen.","Spielordner nicht gefunden",
            "Eine Datei überprüfen","Dateien überprüfen ({0})","Spiel überprüft   /   {0} Dateien","USMProject muss kompiliert werden",
            "Führe BUILD.bat aus und öffne den Launcher erneut.","Vorgang fehlgeschlagen","Datei fehlt","Falsche Größe","Inhalt weicht ab",
            "Spiel konnte nicht gestartet werden.","Diese Ausgabe enthält nur das Original.","Sprache","Wähle die Sprache für Launcher und Spiel.","Auswahl konnte nicht gespeichert werden.",
            "Updates","Jetzt suchen","Automatisch laden","Neustart und Update","An","Aus","Ungeprüft","Suche…","Download läuft…","Update bereit","Aktuell",
            "Offline","Update fehlgeschlagen","In Benutzung","Lokale Version ist neuer",
            "Wähle „Neustart und Update“ zum Installieren.","Prüfe die Verbindung und versuche es erneut.",
            "Spiel, Mod-Manager und weitere Launcher schließen. Erneut prüfen.","Versuche es erneut oder prüfe die Ordnerrechte.",
            "Du kannst währenddessen spielen.","Beim Start lädt der Launcher Updates herunter.","Wähle „Jetzt suchen“, um Updates herunterzuladen.",
            "Installiert","Neueste Version","Verfügbar","Du hast die neueste Version","Bereit zur Installation",
            "Zuletzt geprüft","Automatische Downloads sind deaktiviert.",
            "Anpassen","Hintergrund","Bild auswählen…","Auswahlfarbe","Akzentfarbe","Zurücksetzen",
            "Automatisch","Dach","Eigenes Bild","Automatisch zeigt nach der Prüfung das Comicbild.",
            "PNG, JPG oder BMP auswählen oder hier ablegen.","← → für Vorgaben, Eingabe für die Farbauswahl.",
            "Hintergrund und beide Farben zurücksetzen.","Gültiges PNG, JPG oder BMP mit maximal 32 MB und 36 MP wählen.",
            "Build-Skripte repariert","Eigenes Build-Skript beibehalten","Neuer Reparaturversuch beim nächsten Start",
            "Prüfe die offizielle ZIP-Datei und die Warnungen deines Virenscanners."
        },
        new[]{
            "Jugar Original","Jugar Remaster","Elegir carpeta","Idioma","Verificar archivos","Ver informe","Salir","Aceptar","Volver",
            "Seleccioná la carpeta de Ultimate Spider-Man para PC que contiene Data.","Elegí tu copia de PC",
            "Verificando tu copia","Elegí una carpeta o soltala acá para habilitar el juego.","No se encontró el juego",
            "Revisá un archivo","Revisá {0} archivos","Copia verificada   /   {0} archivos","Falta compilar USMProject",
            "Abrí BUILD.bat y volvé a iniciar el launcher.","No se pudo continuar","Falta","Tamaño incorrecto","No coincide el contenido",
            "No se pudo abrir el juego.","Esta edición incluye solo Original.","Idioma","Elegí el idioma del launcher y del juego.","No se pudo guardar la elección.",
            "Actualizaciones","Buscar ahora","Descarga automática","Reiniciar y actualizar","Sí","No","Sin comprobar","Buscando…","Descargando…","Nueva versión lista","Última versión",
            "Sin conexión","Falló la actualización","En uso","Tu versión es más reciente",
            "Elegí «Reiniciar y actualizar» para instalar.","Revisá la conexión y volvé a intentarlo.",
            "Cerrá el juego, el gestor y los otros launchers. Volvé a buscar.","Volvé a intentarlo o revisá los permisos de la carpeta.",
            "Podés jugar mientras tanto.","El launcher descarga actualizaciones al abrirse.","Elegí Buscar ahora para comprobar si hay una versión nueva.",
            "Instalada","Última publicada","Disponible","Tenés la última versión","Lista para instalar",
            "Última comprobación","La descarga automática está desactivada.",
            "Personalizar","Fondo","Elegir imagen…","Selección","Detalles","Restaurar valores",
            "Automático","Azotea","Mi imagen","El modo automático muestra el cómic al verificar tu copia.",
            "Elegí o soltá acá una imagen PNG, JPG o BMP.","Usá ← → para cambiar de color o Enter para elegir uno.",
            "Restaurá el fondo y los dos colores originales.","Usá un PNG, JPG o BMP válido de hasta 32 MB y 36 megapíxeles.",
            "Scripts de compilación reparados","Se conservó el script de compilación personalizado","Se reintentará la reparación al volver a abrir",
            "Revisa el ZIP oficial y las alertas de tu antivirus."
        },
        new[]{
            "Gioca a Original","Gioca a Remaster","Scegli cartella","Lingua","Verifica file","Mostra rapporto","Esci","Conferma","Indietro",
            "Scegli la cartella di Ultimate Spider-Man per PC che contiene Data.","Scegli la tua copia per PC",
            "Verifica in corso","Scegli una cartella o trascinala qui per giocare.","Cartella del gioco non trovata",
            "Controlla un file","File da controllare ({0})","Copia verificata   /   {0} file","È necessario compilare USMProject",
            "Esegui BUILD.bat e riapri il launcher.","Impossibile continuare","File mancante","Dimensione errata","Contenuto diverso",
            "Impossibile avviare il gioco.","Questa edizione include solo Original.","Lingua","Scegli la lingua del launcher e del gioco.","Impossibile salvare la scelta.",
            "Aggiornamenti","Cerca ora","Download automatico","Riavvia e aggiorna","Sì","No","Non verificato","Ricerca…","Download in corso…","Aggiornamento pronto","Aggiornato",
            "Offline","Aggiornamento non riuscito","In uso","Versione locale più recente",
            "Scegli «Riavvia e aggiorna» per installare.","Controlla la connessione e riprova.",
            "Chiudi il gioco, il gestore e gli altri launcher. Cerca di nuovo.","Riprova o verifica i permessi della cartella.",
            "Nel frattempo puoi giocare.","Il launcher scarica gli aggiornamenti all’avvio.","Scegli Cerca ora per scaricare gli aggiornamenti.",
            "Installata","Ultima versione","Disponibile","Hai l’ultima versione","Pronta per l’installazione",
            "Ultimo controllo","Il download automatico è disattivato.",
            "Personalizza","Sfondo","Scegli immagine…","Selezione","Colore accento","Ripristina predefiniti",
            "Automatico","Tetto","Immagine","In automatico il fumetto appare dopo la verifica.",
            "Scegli o trascina qui un file PNG, JPG o BMP.","Usa ← → per i colori predefiniti o Invio per sceglierne uno.",
            "Ripristina lo sfondo e i due colori originali.","Usa un PNG, JPG o BMP valido di massimo 32 MB e 36 megapixel.",
            "Script di compilazione riparati","Script di compilazione personalizzato conservato","Nuovo tentativo di riparazione al prossimo avvio",
            "Controlla lo ZIP ufficiale e gli avvisi dell’antivirus."
        },
        new[]{
            "Jogar Original","Jogar Remaster","Escolher pasta","Idioma","Verificar arquivos","Ver relatório","Sair","Selecionar","Voltar",
            "Selecione a pasta do Ultimate Spider-Man para PC que contém a pasta Data.","Escolha a pasta do jogo para PC",
            "Verificando sua cópia","Selecione uma pasta ou arraste-a até aqui para jogar.","Pasta do jogo não encontrada",
            "Verifique um arquivo","Verifique estes arquivos ({0})","Cópia verificada   /   {0} arquivos","É preciso compilar o USMProject",
            "Execute BUILD.bat e abra o inicializador de novo.","Não foi possível continuar","Ausente","Tamanho incorreto","Conteúdo diferente",
            "Não foi possível iniciar o jogo.","Esta edição só inclui o Original.","Idioma","Escolha o idioma do inicializador e do jogo.","Não foi possível salvar sua escolha.",
            "Atualizações","Verificar agora","Download automático","Reiniciar e atualizar","Sim","Não","Não verificado","Verificando…","Baixando…","Atualização pronta","Atualizado",
            "Sem conexão","Falha ao atualizar","Em uso","A versão local é mais recente",
            "Escolha “Reiniciar e atualizar” para instalar.","Verifique sua conexão e tente de novo.",
            "Feche o jogo, o gerenciador de mods e as outras janelas. Selecione Verificar agora.","Tente de novo ou confira as permissões da pasta.",
            "Você pode jogar enquanto isso.","Ao abrir, o inicializador baixa as atualizações.","Use Verificar agora para buscar e baixar atualizações.",
            "Instalada","Última versão","Disponível","Você já tem a versão mais recente","Pronta para instalar",
            "Última verificação","Downloads automáticos desativados.",
            "Personalizar","Fundo","Escolher imagem…","Cor da seleção","Cor de destaque","Restaurar padrão",
            "Automático","Terraço","Minha imagem","No modo automático, os quadrinhos aparecem após a verificação.",
            "Escolha uma imagem PNG, JPG ou BMP ou arraste-a até aqui.","Use ← → para ver as opções ou Enter para escolher uma cor.",
            "Restaure o fundo e as duas cores padrão.","Use um PNG, JPG ou BMP válido de até 32 MB e 36 megapixels.",
            "Scripts de compilação reparados","Script personalizado mantido","Nova tentativa de reparo ao reabrir",
            "Confira o ZIP oficial e os alertas do antivírus."
        }
    };
    internal static int Current=3;
    static string FileName { get { return Path.Combine(Game.Cache,"language.txt"); } }
    static readonly string[] DiagnosticLabels={"Diagnostics","Diagnostics","Diagnose","Diagn\u00f3stico","Diagnostica","Diagnóstico"};
    internal static string Get(TextId id){return id==TextId.Diagnostics?DiagnosticLabels[Current]:Copy[Current][(int)id];}
    internal static string Count(TextId id,int n){return String.Format(CultureInfo.CurrentCulture,Get(id),n);}
    internal static string Code {get{return Codes[Current];}}
    internal static void Load(){
        try{
            if(File.Exists(FileName)){
                int key=Array.IndexOf(Codes,File.ReadAllText(FileName).Trim());
                if(key>=0){Current=key;return;}
            }
            string options=Path.Combine(ProjectPaths.Profile(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData)),"graphics.txt");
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
