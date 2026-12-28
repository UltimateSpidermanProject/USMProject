"""Build the twelve USMProject mod examples with Python 3 and the standard library."""
import argparse
import json
import math
import random
import struct
import wave
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


# The folder names, IDs and asset filenames also identify the test fixtures.
# Keep the English description first for readers that use the first entry.
def sample(name, en, es, fr, de, it, *, test, edit):
    return name, dict(en=en, es=es, fr=fr, de=de, it=it), test, edit


SAMPLES = {
    "textura": sample(
        "Street Grid",
        "Paints a turquoise grid on the asphalt.",
        "Marca el asfalto con una cuadrícula turquesa.",
        "Dessine un quadrillage turquoise sur la chaussée.",
        "Legt ein türkisfarbenes Raster über den Asphalt.",
        "Disegna una griglia turchese sull'asfalto.",
        test="Enter free roam and look down at the center of a paved street. Look for turquoise grid lines on the dark road surface.",
        edit="Draw a new pattern in sample.png. Match opposite edges so the tiles join cleanly. Start with the original 2:1 aspect ratio for a new tile."
    ),
    "skin": sample(
        "Midnight",
        "Adds a blue and gold fabric option to the Spider-Man costume list.",
        "Añade una variante de tela azul y dorada a los trajes de Spider-Man.",
        "Ajoute une variante bleue et dorée aux costumes de Spider-Man.",
        "Ergänzt Spider-Mans Kostüme um eine blau-goldene Stoffvariante.",
        "Aggiunge una variante in tessuto blu e oro ai costumi di Spider-Man.",
        test="Open Unlockables > Costumes and equip Midnight. Enter free roam with Spider-Man and check the blue and gold bands on his torso.",
        edit="Recolor the bands in sample.png. The skin uses the existing body mesh and its texture coordinates."
    ),
    "interfaz": sample(
        "Diamond and Skyline",
        "Adds a diamond to the health display and a night skyline to Remaster loading screens.",
        "Añade un rombo al indicador de vida y una ciudad nocturna a la carga del Remaster.",
        "Ajoute un losange à la jauge de vie et une ville de nuit au chargement du Remaster.",
        "Zeigt eine Raute in der Lebensanzeige und eine nächtliche Skyline beim Laden im Remaster.",
        "Aggiunge un rombo alla barra della vita e una città di notte ai caricamenti del Remaster.",
        test="Play as Spider-Man and check the portrait beside the health bar. In Remaster, select the new loading screen interface and start a mission to see the skyline. A mission-specific cover takes priority.",
        edit="Keep the transparent border in sample.png. Use a 16:9 image for loading.png and leave the bottom strip clear for captions."
    ),
    "conflicto_a": sample(
        "Day Sky A",
        "Adds red bands to the daytime sky. Enable Day Sky B to compare load order.",
        "Añade franjas rojas al cielo diurno. Activá Day Sky B para probar el orden de carga.",
        "Ajoute des bandes rouges au ciel de jour. Activez Day Sky B pour comparer les priorités.",
        "Fügt dem Taghimmel rote Streifen hinzu. Aktiviere Day Sky B, um die Ladereihenfolge zu testen.",
        "Aggiunge strisce rosse al cielo diurno. Attiva Day Sky B per provare l'ordine di caricamento.",
        test="Look up during the day to see red bands. Install and enable Day Sky B too. Open Conflicts, move Day Sky A below Day Sky B and apply. The lower entry wins. Reverse the order to see green bands.",
        edit="Change the red bands in sample.png. Keep the target NAT_SKY_DAY in both examples so the conflict remains visible."
    ),
    "conflicto_b": sample(
        "Day Sky B",
        "Adds green bands to the daytime sky. Enable Day Sky A to compare load order.",
        "Añade franjas verdes al cielo diurno. Activá Day Sky A para probar el orden de carga.",
        "Ajoute des bandes vertes au ciel de jour. Activez Day Sky A pour comparer les priorités.",
        "Fügt dem Taghimmel grüne Streifen hinzu. Aktiviere Day Sky A, um die Ladereihenfolge zu testen.",
        "Aggiunge strisce verdi al cielo diurno. Attiva Day Sky A per provare l'ordine di caricamento.",
        test="Look up during the day to see green bands. Install and enable Day Sky A too. Open Conflicts, move Day Sky B below Day Sky A and apply. The lower entry wins. Reverse the order to see red bands.",
        edit="Change the green bands in sample.png. Keep the target NAT_SKY_DAY in both examples to test which texture wins."
    ),
    "texto": sample(
        "Menu Wording",
        "Changes the Continue and New Game labels in English and Spanish.",
        "Cambia los textos de Continuar y Nueva partida en inglés y español.",
        "Modifie les libellés Continuer et Nouvelle partie en anglais et en espagnol.",
        "Ändert die Menütexte für Fortsetzen und Neues Spiel auf Englisch und Spanisch.",
        "Cambia le voci Continua e Nuova partita in inglese e in spagnolo.",
        test="Select English and return to the main menu. Look for Keep Playing and New Adventure. Switch to Spanish and check for Seguir jugando and Nueva aventura. Other languages keep their original labels.",
        edit="In en.json or es.json, change the quoted text for 296 (Continue or Resume) or 299 (New Game). Keep the numeric keys in quotes and save as UTF-8."
    ),
    "fuente": sample(
        "Scoreboard Letters",
        "Redraws vowels and the letters in MODS as pixel shapes in both cases.",
        "Dibuja las vocales y las letras de MODS con píxeles, en mayúsculas y minúsculas.",
        "Redessine en pixels les voyelles et les lettres de MODS, en majuscules et en minuscules.",
        "Zeichnet Vokale und die Buchstaben von MODS als Pixelgrafik in Groß- und Kleinschreibung.",
        "Ridisegna in pixel le vocali e le lettere di MODS, sia maiuscole sia minuscole.",
        test="Use the Original menu interface and look for square pixels in the word MODS. Compare the vowels with an unchanged letter such as T.",
        edit="Change glyphs in glyphs.png. Each line of glyphs.txt gives a character code followed by x, y, width and height in pixels. Uppercase and lowercase letters share cells."
    ),
    "modelo": sample(
        "Box Mailbox",
        "Replaces a street mailbox with a simple two-piece model using the original materials.",
        "Sustituye un buzón por un modelo de dos piezas con los materiales originales.",
        "Remplace une boîte aux lettres par un modèle en deux pièces avec les matériaux d'origine.",
        "Ersetzt einen Briefkasten durch ein zweiteiliges Modell mit den ursprünglichen Materialien.",
        "Sostituisce una cassetta delle lettere con un modello in due parti che usa i materiali originali.",
        test="Load a city area with a street mailbox. Find the rectangular box on a narrow post. Disable the mod, apply and reload the area to compare the silhouettes.",
        edit="In a glTF editor, change the shape of the box in model.glb. Keep the mesh origin, normals and UV coordinates, then export a binary glTF 2.0 file."
    ),
    "modelo_huesos": sample(
        "Jointed Mannequin",
        "Adds a block mannequin to the costume list to demonstrate how named joints follow animations.",
        "Añade un maniquí de bloques a Trajes para mostrar cómo se animan los huesos con nombre.",
        "Ajoute un mannequin articulé aux costumes pour montrer le mouvement des os nommés.",
        "Ergänzt die Kostüme um eine Gliederpuppe und zeigt, wie benannte Knochen den Animationen folgen.",
        "Aggiunge un manichino ai costumi per mostrare come le ossa con nome seguono le animazioni.",
        test="Open Unlockables > Costumes and equip Jointed Mannequin. In free roam, run and jump to see the blocks follow the arm and leg joints.",
        edit="Edit model.glb while preserving joint names and skin weights. Both pack entries use this file, so a change affects both appearances."
    ),
    "musica": sample(
        "Silent Menu",
        "Replaces the main menu theme with one second of silence. Menu sound effects remain audible.",
        "Sustituye el tema del menú por un segundo de silencio. Los efectos del menú se siguen oyendo.",
        "Remplace la musique du menu par une seconde de silence. Les effets sonores restent audibles.",
        "Ersetzt das Hauptmenüthema durch eine Sekunde Stille. Die Menügeräusche bleiben hörbar.",
        "Sostituisce il tema del menu con un secondo di silenzio. Gli effetti sonori restano udibili.",
        test="Return to the main menu with music and sound effects turned up. Navigate a few entries. The music should be silent while the navigation sounds still play.",
        edit="Replace sample.wav with audio you own. Match the sample's uncompressed mono PCM WAV format, 16 bits per sample at 22,050 Hz."
    ),
    "sonido": sample(
        "Confirm Click",
        "Plays a short click when you confirm a menu choice.",
        "Reproduce un clic breve al confirmar una opción del menú.",
        "Fait entendre un bref clic quand vous validez un choix du menu.",
        "Spielt beim Bestätigen eines Menüeintrags ein kurzes Klicken ab.",
        "Riproduce un breve clic quando confermi una voce del menu.",
        test="Return to the main menu. Move the highlight, then confirm a choice with Enter or A. Listen for a short click on confirmation.",
        edit="Replace sample.wav with a short sound you own. Match the sample's uncompressed mono PCM WAV format, 16 bits per sample at 22,050 Hz."
    ),
    "coleccion": sample(
        "Cinema Pass",
        "Adds a filmstrip banner to the Extras tab in the Remaster gallery.",
        "Añade una tira de película a la pestaña Extras de la galería del Remaster.",
        "Ajoute une pellicule à l'onglet Extras de la galerie du Remaster.",
        "Zeigt im Remaster einen Filmstreifen im Bereich Extras der Galerie.",
        "Aggiunge una pellicola alla scheda Extra della galleria del Remaster.",
        test="In Remaster, use the new gallery interface. Open Unlockables > Extras and look for the turquoise filmstrip banner. The collection is already enabled.",
        edit="Edit pass.png and keep its 632 by 184 pixel dimensions. The image changes the banner only. It leaves the collection and its playback files untouched."
    ),
}


# Keep installed IDs stable across folder translations.
FOLDERS = {
    "coleccion": "collection",
    "conflicto_a": "conflict_a",
    "conflicto_b": "conflict_b",
    "fuente": "font",
    "interfaz": "interface",
    "modelo": "model",
    "modelo_huesos": "rigged_model",
    "musica": "music",
    "skin": "skin",
    "sonido": "sound",
    "texto": "text",
    "textura": "texture",
}


PORTRAITS = {
    "skin": "To try automatic artwork, rename preview.png in your copy to preview-backup.png and apply the mod again. Open Costumes. The tile shows a model portrait, and the large view lets you inspect the outfit before equipping it. Restore the filename and reload to use the supplied image again.",
    "modelo_huesos": "This example omits preview.png. Open Costumes to see a portrait generated from the model. To use your own image, add preview.png alongside mod.json in your copy, then reload the mod."
}

SHADERS = {
    "interfaz": [
        "These images are drawn by the interface. Keep the icon edges transparent and preview them over dark and bright scenes. For the loading cover, check the full frame and title placement. A world shader cannot be selected for a UI image.",
        "I_HG_SPIDERMAN_ICON"
    ],
    "modelo": [
        "This GLB keeps the donor materials. Inspect the original base texture before repainting it. If you give a primitive its own embedded base color, edit that image in the GLB and press F6 to reload the model.",
        "mailboxa000"
    ],
    "modelo_huesos": [
        "The character keeps its donor lighting. Put alphaMode inside a GLB material if you need a mask or transparency. The texture manifest cannot select a shader. Press F6 and reload the scene to check model changes.",
        "US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN"
    ],
    "skin": [
        "US_BODY_HIGH in ULTIMATE_SPIDERMAN uses usperson and uspersonsolid. Paint the 512 × 256 body UVs. These materials use separate sphere maps for ink and highlights. Try rotating the character to check moving highlights. This example omits pack and can also affect other copies of the image.",
        "US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN"
    ],
    "textura": [
        "STR_STREETMID in CITY_ARENA is a 256 × 128 base map. Both usstreet and smsimple use it. Both repeat along U and V. Paint an opaque tile and compare road seams in Original and Remaster. A filename cannot change the shader.",
        "STR_STREETMID&type=Textures&pack=CITY_ARENA"
    ]
}


def folder(key, kind, changes):
    name, descriptions, test, edit = SAMPLES[key]
    path = ROOT / ("example_" + FOLDERS[key])
    path.mkdir(exist_ok=True)
    doc = dict(format=1, id="example."+key, name=name, version="1.0.0", author="Example",
               type=kind, description=descriptions, tags=["example"], editions=["original", "remaster"],
               requires=[], incompatible=[], load_after=[], changes=changes)
    write_text(path / "mod.json", json.dumps(doc, ensure_ascii=False, indent=2) + "\n")

    targets = [
        change["file"]+" -> "+(change["pack"]+" / " if "pack" in change else "")+change["target"]
        for change in changes
    ]
    install = f"Copy the whole {path.name} folder into the active mods folder. Keep mod.json directly inside {path.name}."
    enable = f"Open Mods, enable {name} and apply the changes."
    reload = "F6" if kind == "model" else "F5"
    refresh = f"Save your edits and press {reload} to reload. Disable the mod and apply to restore the original."
    extra = []
    guide = ""
    if key in PORTRAITS:
        extra.extend(["", PORTRAITS[key]])
        guide += "## Automatic portrait\n\n"+PORTRAITS[key]+"\n\n"
    if key in SHADERS:
        body, query = SHADERS[key]
        extra.extend(["", "Shader and channels", "", body, "See docs/TEXTURE_SHADERS.md in the USMProject folder."])
        guide += "## Shader and channels\n\n"+body+"\n\n"
        guide += f"[Inspect the target](../../../docs/modding/index.html#q={query}) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)\n\n"
    write_text(path / "README.txt", "\n".join([
        name, descriptions["en"], "", *targets, "", "1. "+install, "2. "+enable, "3. "+test,
        "", edit, refresh, "", "See README.md for the manifest and the modding guide.", *extra, ""
    ]))

    # A working minimal manifest. The distributed file adds translations and metadata.
    minimal = {key: doc[key] for key in ("format", "id", "name", "version", "author", "type", "changes")}
    files = "\n".join(f"- `{target}`" for target in targets)
    write_text(path / "README.md", f"""# {name}

{descriptions["en"]}

## Try it in the game

1. {install} If you use `--mods-dir`, use the folder passed to that option.
2. {enable}
3. {test}

## Files and targets

{files}

{edit}

{refresh}

{guide}## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{json.dumps(minimal, ensure_ascii=False, indent=2)}
```

[USMProject modding guide](../../../docs/modding/index.html)
""")
    return path


def write_text(path, content):
    # Keep the distributed text files byte-identical on Windows and Linux.
    data = content.encode("utf-8")
    if not path.is_file() or path.read_bytes() != data:
        path.write_bytes(data)


def png(n,pixel,height=None):
    height=height or n
    def chunk(tag,body):
        return struct.pack(">I",len(body))+tag+body+struct.pack(">I",zlib.crc32(tag+body))
    raw=b"".join(b"\0"+b"".join(bytes(pixel(x,y)) for x in range(n)) for y in range(height))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",n,height,8,6,0,0,0))
            +chunk(b"IDAT",zlib.compress(raw,9))+chunk(b"IEND",b""))

def texture(key,target,a,b,style,metadata_only,typ="texture",kind="texture"):
    def pixel(x,y):
        if style=="icon":
            r=math.hypot(x-127.5,y-127.5)
            if r>119: return (0,0,0,0)
            if r>110: return (250,246,215,255)
            return (a if abs(x-128)+abs(y-128)<75 else b)+(255,)
        if style=="city":
            return (a if (x+y//2)%64<8 or x%128<3 or y%128<3 else b)+(255,)
        return (a if (y-abs(x-128)//2)%76<28 else b)+(255,)
    changes=[dict(kind=kind,target=target,file="sample.png")]
    if key=="interfaz": changes.append(dict(kind="ui",target="loading",file="loading.png"))
    path=folder(key,typ,changes)
    if metadata_only:
        return
    if key=="interfaz": (path/"loading.png").write_bytes(png(1280,loading,720))
    img=png(256,pixel)
    for name in ["sample.png","preview.png"]: (path/name).write_bytes(img)

# Original 16:9 nightscape. The lower band remains clear for translated labels.
def loading(x,y):
    sun=(x-840)**2+(y-285)**2
    if sun<186**2:
        rgb=(255,205-y//4,87+y//8) if y<265 or y%17>2 else (135,44,86)
    elif sun<193**2:
        rgb=(255,198,111)
    elif sun<212**2 and (x+y)%7<3:
        rgb=(221,88,104)
    elif (x*443+y*907)%6631<5 and y<275:
        rgb=(204,242,255)
    else:
        d=max(0,480-abs(y-437))
        rgb=(20+d//4,16+d//15,61+d//7)
        if (x%8-4)**2+(y%8-4)**2<d//55: rgb=(44,30,74)
    for layer,(size,base,color) in enumerate([(34,433,(80,39,93)),(75,519,(37,30,68)),(143,580,(12,18,42))]):
        u=x+layer*46+y//13
        i,j=divmod(u,size)
        roof=base-((77*i+17*layer+23*i*i)%159)
        if layer==1 and i in (5,14):
            roof=127 if i==5 else 191
            if y<roof and abs(j-size//2)<3 and roof-y<90: rgb=(246,101,117)
            if j<13 or j>size-13:roof+=40
        if y<roof or j<3:continue
        rgb=color
        if j==3 or y==roof:rgb=(218,76,106)
        elif layer>0 and y>roof+8 and j%11<5 and y%15<6 and (u//11+7*(y//15)+i*2)%9 in (1,4,5):
            rgb=(242,154,102) if layer==1 else (79,94,158)
    if y>=595:rgb=(11,19,46)
    return (*rgb,255)

letters={"A":[14,17,17,31,17,17,17],"E":[31,16,16,30,16,16,31],"I":[31,4,4,4,4,4,31],
         "O":[14,17,17,17,17,17,14],"U":[17,17,17,17,17,17,14],"M":[17,27,21,21,17,17,17],
         "D":[30,17,17,17,17,17,30],"S":[15,16,16,14,1,1,30]}
def glyph(x,y):
    i=y//64*4+x//32
    on=i<len(letters) and x%32<30 and y%64<56 and list(letters.values())[i][y%64//8] & (16>>(x%32//6))
    return (255,255,255,255 if on else 0)

def glb(rig):
    binary=bytearray()
    views,accessors=[],[]
    def add(data,fmt,shape,component=5126):
        while len(binary)%4: binary.append(0)
        raw=b"".join(struct.pack("<"+fmt,*r) for r in data)
        views.append(dict(buffer=0,byteOffset=len(binary),byteLength=len(raw)))
        binary.extend(raw)
        a=dict(bufferView=len(views)-1,componentType=component,count=len(data),type=shape)
        if not accessors: a.update(min=list(map(min,zip(*data))),max=list(map(max,zip(*data))))
        accessors.append(a)
        return len(accessors)-1
    positions,normals,uv,joints,indices=[],[],[],[],[]
    names=[]
    def box(name,center,half):
        k=len(names)
        names.append(name)
        for axis in range(3):
            for sign in [-1,1]:
                start=len(positions)
                for a,b in [(-1,-1),(1,-1),(1,1),(-1,1)]:
                    n=[0,0,0]
                    n[axis]=sign
                    normals.append(n)
                    p=n[:]
                    p[(axis+1)%3]=a*sign
                    p[(axis+2)%3]=b
                    positions.append([center[j]+half[j]*p[j] for j in range(3)])
                    uv.append([(a+1)/2,(b+1)/2])
                    joints.append([k,0,0,0])
                indices.extend([(start+i,) for i in (0,1,2,0,2,3)])
    if rig:
        box("PELVIS",(0,.035,0),(.165,.105,.105))
        box("SPINE1",(0,.295,0),(.19,.19,.115))
        box("HEAD",(0,.608,.035),(.124,.144,.124))
        for sign,side in [(-1,"L_"),(1,"R_")]:
            box(side+"THIGH",(.105*sign,-.245,0),(.091,.27,.088))
            box(side+"CALF",(.163*sign,-.757,0),(.083,.285,.082))
            box(side+"UPPERARM",(.305*sign,.425,0),(.148,.072,.072))
            box(side+"FOREARM",(.57*sign,.398,0),(.156,.061,.061))
            box(side+"HAND",(.765*sign,.371,0),(.082,.075,.076))
            box(side+"FOOT",(.20*sign,-1.065,.057),(.087,.082,.138))
    else:
        box("Poste",(0,.3,0),(.07,.3,.07))
        box("Caja",(0,.82,0),(.32,.22,.23))
    attrs=dict(POSITION=add(positions,"3f","VEC3"),NORMAL=add(normals,"3f","VEC3"),TEXCOORD_0=add(uv,"2f","VEC2"))
    nodes=[dict(mesh=0)]
    roots=[0]
    doc=dict(asset=dict(version="2.0"),scene=0,scenes=[dict(nodes=roots)],nodes=nodes,
             meshes=[dict(primitives=[dict(attributes=attrs,indices=add(indices,"H","SCALAR",5123),mode=4)])],
             bufferViews=views,accessors=accessors)
    if rig:
        attrs.update(JOINTS_0=add(joints,"4B","VEC4",5121),WEIGHTS_0=add([[1,0,0,0]]*len(joints),"4f","VEC4"))
        nodes[0]["skin"]=0
        nodes.extend(dict(name=n) for n in names)
        nodes[1]["children"]=list(range(2,len(nodes)))
        roots.append(1)
        doc["skins"]=[dict(joints=list(range(1,len(nodes))),skeleton=1)]
    doc["buffers"]=[dict(byteLength=len(binary))]
    data=json.dumps(doc,separators=(",",":")).encode()
    data+=b' '*(-len(data)%4)
    binary.extend(b'\0'*(-len(binary)%4))
    return struct.pack("<4sIIII",b"glTF",2,28+len(data)+len(binary),len(data),0x4e4f534a)+data+struct.pack("<I4s",len(binary),b"BIN\0")+binary


def audio_example(d, pcm):
    with wave.open(str(d/"sample.wav"),"wb") as f:
        f.setparams((1,2,22050,0,"NONE","NONE"))
        f.writeframes(pcm)

def cinema(x,y):
    if min(y,183-y)<24:
        return (244,222,162,255) if 8<=x%38<30 and 6<=min(y,183-y)<18 else (9,21,32,255)
    if x%158<6: return (9,21,32,255)
    if (x%158-82)**2+(y-92)**2 < 38**2:
        return (246,235,207,255) if 72<=x%158<103-1.4*abs(y-92) else (9,21,32,255)
    return (43,182,190,255) if ((x+y)//18)%2 else (37,167,179,255)


def generate(metadata_only=False):
    texture("textura", "STR_STREETMID", (58,239,206), (32,44,68), "city", metadata_only)
    texture("skin", "US_BODY_HIGH", (254,171,46), (31,51,100), "cloth", metadata_only, "skin")
    texture("interfaz", "I_HG_SPIDERMAN_ICON", (255,224,91), (122,37,98), "icon", metadata_only, "ui", "ui")
    for letter,color in [("a",(225,68,92)), ("b",(146,222,68))]:
        texture("conflicto_"+letter, "NAT_SKY_DAY", color, (51,42,85), "cloth", metadata_only)

    text = folder("texto", "text", [dict(kind="text",target=lang,file=lang+".json") for lang in ("es", "en")])
    write_text(text / "es.json", '{"296":"SEGUIR JUGANDO","299":"NUEVA AVENTURA"}\n')
    write_text(text / "en.json", '{"296":"KEEP PLAYING","299":"NEW ADVENTURE"}\n')

    font = folder("fuente", "font", [dict(kind="font",target="i_upupandaway",file="glyphs.png")])
    if not metadata_only:
        image = png(128,glyph)
        (font / "glyphs.png").write_bytes(image)
        (font / "preview.png").write_bytes(image)
        write_text(font / "glyphs.txt", "".join(f"{ord(c)} {i%4*32} {i//4*64} 30 56\n"
                   for i,letter in enumerate(letters) for c in (letter,letter.lower())))

    for rig in (False,True):
        name = "modelo_huesos" if rig else "modelo"
        donors = ("ULTIMATE_SPIDERMAN","PK_V03_THROW_DOWN") if rig else ("CITY_ARENA",)
        changes = [dict(kind="model",target="ultimate_spiderman000" if rig else "mailboxa000",
                        pack=donor,file="model.glb") for donor in donors]
        path = folder(name, "model", changes)
        if not metadata_only:
            (path / "model.glb").write_bytes(glb(rig))

    music = folder("musica", "music", [dict(kind="music",target="FE_MUSIC_MAINMENU",file="sample.wav")])
    sound = folder("sonido", "sound", [dict(kind="sound",target="ALIASED_SOUND_FE_MM_ACCEPT",file="sample.wav")])
    cover = folder("coleccion", "ui", [dict(kind="ui",target="collector",file="pass.png")])
    if not metadata_only:
        # One second of silence and a short noise click.
        audio_example(music, bytes(44100))
        rand = random.Random(864)
        click = b"".join(struct.pack("<h",int(rand.uniform(-1,1)*18000*math.exp(-i/140))) for i in range(1700))
        audio_example(sound, click)
        image = png(632,cinema,184)
        (cover / "pass.png").write_bytes(image)
        (cover / "preview.png").write_bytes(image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--metadata-only", action="store_true",
                        help="Update manifests, text overrides and instructions without regenerating any artwork, models or audio.")
    generate(parser.parse_args().metadata_only)
