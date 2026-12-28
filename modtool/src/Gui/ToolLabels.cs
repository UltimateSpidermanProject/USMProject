// Toolbar help follows the current UI language, including changes in Settings.
using System;

namespace UsmModTool.Gui
{
    internal static class ToolLabels
    {
        static string Local(string en, string es, string de, string fr, string it)
        {
            switch (L.Code)
            {
                case "es": return es;
                case "de": return de;
                case "fr": return fr;
                case "it": return it;
                default: return en;
            }
        }

        // Also used by the overflow menu and screen readers.
        public static string Title(string name)
        {
            switch (name)
            {
                case "materials": return Local("Shader wiki", "Wiki de shaders", "Shader-Wiki", "Wiki des shaders", "Wiki shader");
                case "missingWiki": return Local("The local modding wiki is missing.", "Falta la wiki local de mods.", "Das lokale Modding-Wiki fehlt.", "Le wiki local des mods est introuvable.", "Wiki locale delle mod non trovata.");
                case "create": return L.T("New mod");
                case "import": return L.T("Import a mod");
                case "folderimport": return Local("Import folder", "Importar carpeta", "Ordner importieren", "Importer un dossier", "Importa cartella");
                case "models": return L.T("Models");
                case "animations": return L.T("Animations");
                case "textures": return L.T("Textures");
                case "backup": return L.T("Back up everything");
                case "restore": return Local("Restore mod", "Restaurar mod", "Mod wiederherstellen", "Restaurer un mod", "Ripristina mod");
                case "backups": return L.T("Open the backups");
                case "library": return Local("Open mods folder", "Abrir carpeta de mods", "Mod-Ordner öffnen", "Ouvrir le dossier des mods", "Apri cartella mod");
                case "language": return L.T("Language");
                case "settings": return L.T("Settings");
                case "profiles": return L.T("Profiles");
                case "conflicts": return L.T("Conflicts");
                case "examples": return L.T("Examples");
                case "reload": return Local("Refresh library", "Actualizar biblioteca", "Bibliothek aktualisieren", "Actualiser la bibliothèque", "Aggiorna libreria");
                case "save": return L.T("Save");
                case "play": return L.T("Play");
                case "more": return Local("More tools", "Más herramientas", "Weitere Werkzeuge", "Autres outils", "Altri strumenti");
                default: return name ?? "";
            }
        }

        static string Description(string name)
        {
            switch (name)
            {
                case "materials": return Local(
                    "Open the local texture entry to check materials, UVs and alpha.",
                    "Abrí la ficha local de la textura para ver materiales, UV y canal alfa.",
                    "Öffne den lokalen Textureintrag für Materialien, UVs und Alphakanal.",
                    "Consultez la fiche locale de la texture pour voir les matériaux, les UV et le canal alpha.",
                    "Apri la scheda locale della texture per vedere materiali, UV e canale alfa.");
                case "create": return Local(
                    "Choose the files your new mod will replace.",
                    "Elegí qué archivos va a reemplazar tu mod.",
                    "Wähle die Dateien, die deine Mod ersetzen soll.",
                    "Choisissez les fichiers à remplacer dans le jeu.",
                    "Scegli i file che il mod deve sostituire.");
                case "import": return Local(
                    "Add a mod from a ZIP file or mod.json.",
                    "Agregá un mod desde un ZIP o un mod.json.",
                    "Füge eine Mod aus einer ZIP-Datei oder mod.json hinzu.",
                    "Ajoutez un mod depuis un ZIP ou un fichier mod.json.",
                    "Aggiungi un mod da uno ZIP o da un file mod.json.");
                case "folderimport": return L.T("Choose the folder that has the mod.json");
                case "models": return Local(
                    "Inspect 3D models and export them as GLB files.",
                    "Inspeccioná los modelos 3D y exportalos en GLB.",
                    "Prüfe 3D-Modelle und exportiere sie als GLB.",
                    "Examinez les modèles 3D et exportez-les en GLB.",
                    "Esamina i modelli 3D ed esportali in GLB.");
                case "animations": return Local(
                    "Play an animation and adjust its speed.",
                    "Reproducí una animación y ajustá la velocidad.",
                    "Spiele Animationen ab und ändere das Tempo.",
                    "Lisez une animation et réglez sa vitesse.",
                    "Riproduci un’animazione e regola la velocità.");
                case "textures": return Local(
                    "Preview textures and save them as PNG files.",
                    "Revisá las texturas y guardalas en PNG.",
                    "Sieh dir Texturen an und speichere sie als PNG.",
                    "Examinez les textures et enregistrez-les en PNG.",
                    "Esamina le texture e salvale in PNG.");
                case "backup": return Local(
                    "Save the mod list and one ZIP for each mod.",
                    "Guardá la lista y un ZIP por cada mod.",
                    "Sichere die Mod-Liste und eine ZIP-Datei pro Mod.",
                    "Sauvegardez la liste et un ZIP par mod.",
                    "Salva la lista e uno ZIP per ogni mod.");
                case "restore": return Local(
                    "Return a removed mod to the library.",
                    "Recuperá un mod que retiraste de la biblioteca.",
                    "Hole eine entfernte Mod zurück in die Bibliothek.",
                    "Remettez un mod retiré dans la bibliothèque.",
                    "Riporta nella libreria un mod rimosso.");
                case "backups": return Local(
                    "View saved copies in File Explorer.",
                    "Buscá tus copias en el Explorador de archivos.",
                    "Öffne die Sicherungen im Datei-Explorer.",
                    "Retrouvez les copies dans l’Explorateur de fichiers.",
                    "Trova le copie salvate in Esplora file.");
                case "library": return Local(
                    "Find installed mods in File Explorer.",
                    "Buscá los mods instalados en el Explorador de archivos.",
                    "Zeige installierte Mods im Datei-Explorer an.",
                    "Retrouvez les mods installés dans l’Explorateur de fichiers.",
                    "Trova i mod installati in Esplora file.");
                case "language": return Local(
                    "Change the language of the mod manager.",
                    "Cambiá el idioma del gestor de mods.",
                    "Ändere die Sprache der Mod-Verwaltung.",
                    "Changez la langue du gestionnaire de mods.",
                    "Cambia la lingua del gestore di mod.");
                case "settings": return Local(
                    "Change the theme, language or game folder.",
                    "Cambiá el tema, el idioma o la carpeta del juego.",
                    "Ändere das Design, die Sprache oder den Spielordner.",
                    "Changez le thème, la langue ou le dossier du jeu.",
                    "Cambia il tema, la lingua o la cartella del gioco.");
                case "profiles": return Local(
                    "Save or load a set of mods and their order.",
                    "Guardá o cargá una selección de mods y su orden.",
                    "Speichere oder lade Mods und ihre Reihenfolge.",
                    "Enregistrez ou chargez vos mods et leur ordre.",
                    "Salva o carica i mod scelti e il loro ordine.");
                case "conflicts": return Local(
                    "Check for errors and see which mod takes priority.",
                    "Revisá los errores y qué mod tiene prioridad.",
                    "Prüfe Fehler und sieh, welche Mod Vorrang hat.",
                    "Repérez les erreurs et les mods prioritaires.",
                    "Verifica gli errori e quale mod ha la priorità.");
                case "examples": return Local(
                    "Browse and install the included sample mods.",
                    "Explorá e instalá los mods de ejemplo incluidos.",
                    "Sieh dir die Beispielmods an und installiere sie.",
                    "Parcourez et installez les exemples fournis.",
                    "Esplora e installa i mod di esempio inclusi.");
                case "reload": return Local(
                    "Check the mods folder for changes.",
                    "Revisá los cambios en la carpeta de mods.",
                    "Prüfe den Mod-Ordner auf Änderungen.",
                    "Détectez les changements dans le dossier des mods.",
                    "Verifica le modifiche nella cartella dei mod.");
                case "save": return L.T("Save the order and what is on");
                case "play": return L.T("Save and open the game with the chosen edition");
                case "more": return Local(
                    "Show the rest of the toolbar commands.",
                    "Mostrá las demás opciones de la barra.",
                    "Zeige die übrigen Befehle der Leiste an.",
                    "Affichez les autres commandes de la barre.",
                    "Mostra gli altri comandi della barra.");
                default: return "";
            }
        }

        public static string Hint(string name)
        {
            string title = Title(name);
            switch (name)
            {
                case "create": title += " (Ctrl+N)"; break;
                case "import": title += " (Ctrl+O)"; break;
                case "profiles": title += " (Ctrl+P)"; break;
                case "reload": title += " (F5)"; break;
                case "save": title += " (Ctrl+S)"; break;
            }
            string detail = Description(name);
            return detail.Length == 0 ? title : title + Environment.NewLine + detail;
        }
    }
}
