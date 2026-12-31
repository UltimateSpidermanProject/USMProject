# Controls

The defaults are those of the original PC game. Options > Controls changes any of them, up to three per action.
Its row for the USMProject layout moves punch to F, kick to G, walls to C, the web swing to E and the web shot to Q.

| Action | Keyboard and mouse | Controller (Xbox labels) |
|---|---|---|
| Move | W A S D, or the arrows | Left stick |
| Camera | Mouse, or number pad 8 4 6 2 | Right stick |
| Jump | Space | A |
| Stick to walls | F or Left Shift | LT |
| Punch, or Venom's claws | Q or Left Ctrl | X |
| Kick, or Venom's tentacles | E or Left Alt | Y |
| Web swing, or Venom's leap | Right mouse button or C | RT |
| Web shot, or Venom's grab | Left mouse button or V | B |
| Web zip | Both mouse buttons or C + V | RT + B |
| Combat camera | B | Press the left stick |
| City map | M | Back |
| Pause | Esc | Start |
| Dismiss a tutorial prompt | Enter | A |

## Costumes in Remaster

Open **Unlockables → Costumes** from the main menu or pause. Use Q/E or LB/RB to switch tabs. Move between suits with the arrow keys, the D-pad or the left stick. The cyan frame marks the preview. A gold check marks each hero's equipped suit.

The grid has four columns and expands to five above 12 suits. The green **MOD** label identifies an added suit. The summary below the grid also lists active replacements, disabled mods and errors when applicable. Replacements apply automatically without adding an extra slot.

Press **R** on the keyboard or **X** on an Xbox controller to cycle through the back, the front and automatic rotation. You can also click the view control at the bottom. Highlighting a mod previews its model without equipping it. If its model cannot load, the still image remains available when supplied.

Use **Enter**, **A** or **Equip** to wear a suit. Click the equipped portrait below the grid to return to it. Locked suits show your progress toward each requirement.

## Photo Mode

Select **Photo Mode** in the pause menu in either Windows Vulkan edition. Orbit, pan and zoom around Spider-Man or Venom, then keep the current pose or choose a pose and adjust its animation frame. Capture saves a PNG without interface elements to the **Photos** folder in the local game profile, usually `%LOCALAPPDATA%\USMProject\Photos`.

| Action | Keyboard and mouse | Controller (Xbox labels) |
|---|---|---|
| Orbit / pan | Arrows / WASD | Right stick / left stick |
| Zoom | Mouse wheel or + / - | D-pad up / down |
| Turn the character | Z / C | LT / RT |
| Change pose | Page Up / Page Down | LB / RB |
| Adjust pose frame | Q / E | D-pad left / right |
| Capture | Enter | A |
| Hide or show controls | H | X |
| Reset camera and pose | Home | Y |
| Return to pause | Esc | B |

## Subtitles

Original and Remaster show the game's timed script captions in the chosen language when **Subtitles** is on. Look under **Options → Graphics** in Original or **Options → Interfaces** in Remaster.

The PC files contain script captions and audio. Dialogue without text in the original packs can use a local UTF-8 subtitle pack in the game's profile folder. Under `Subtitles`, create a folder named `ENGLISH`, `SPANISH`, `FRENCH`, `GERMAN`, `ITALIAN` or `PT-BR`. The corresponding subfolder is selected when you choose the game language.

| File inside the language folder | Content |
|---|---|
| `Movies/<movie name>.srt` | SubRip cues at time offsets from the start of a story video. Use the video filename without `.dat`. |
| `Cuts/<cut name>.srt` | SubRip cues timed from the start of a real-time cut. Use the part of the cut name after the pack name and colon. |
| `voices.tsv` | One recorded voice per line. Put its wave name or eight-digit hash with a `0x` prefix first, followed by a tab and the subtitle. The text stays up while that voice plays. |

The game selects dialogue tracks for the chosen language. Restart it after editing a pack.

## Tracking activities on the Remaster map

Open the city map with **M** or **Back**. Click the **start icon on the map** for a race, a combat tour or a Johnny Storm race. With a keyboard or controller, pan until the icon is in the center and press **Enter** or click the **right stick**. Selecting the same icon again removes the destination. The legend controls which icons are visible.

Close the map and follow the marker on the minimap. A high or low marker may be on another floor. Enter the start area at the indicated height and accept the activity when prompted. Tracking a destination does not start the activity. Starting an activity, reaching the marker or leaving the city clears the destination.

## Using a controller on Windows

You can invert the horizontal and vertical camera axes independently. Each change is saved immediately and shared between Original and Remaster, even if you quit without saving your game.

Connect the pad before or during play. Use the left stick or D-pad to navigate and the bottom face button to select. The right face button goes back. Release buttons after connecting a controller or switching back to the game. In the launcher, the native Windows file, folder and color pickers may still require a mouse or keyboard.

The game checks all four XInput slots, including Xbox One and Series controllers. If an idle virtual pad occupies the first slot, press a button on the pad you want to use. The game also reads DirectInput gamepads that Windows recognizes. Vibration uses XInput.

| Xbox prompt | PlayStation | Switch Pro (physical positions) |
|---|---|---|
| A / B | Cross / Circle | B / A |
| X / Y | Square / Triangle | Y / X |
| LT / RT | L2 / R2 | ZL / ZR |
| LB / RB | L1 / R1 | L / R |
| Back / Start | Share or Create / Options | Minus / Plus |

For a different layout, use **Options → Controls** to reassign gameplay actions. The confirm button in menus and tutorials stays in the same physical position. The game uses Xbox labels. Generic devices can report buttons and axes in different orders.

If the game does not detect a controller, open `joy.cpl` in Windows and test it there first. If it appears twice through a mapper, try using only one input translation layer. USB and Bluetooth support depends on the device and its Windows driver.

## How they work

- **Jump**: Spider-Man can jump a second time in the air. With Venom, holding the key makes the jump higher.
- **Web swing**: hold to stay on the web, release to let go with your speed. With Venom, hold on the ground and
  release to leap: the longer you hold, the farther he goes.
- **Climbing**: hold the key near a wall and use the movement keys. Jump pushes you off.
- **Combos**: press an attack again during the current one to chain the next.
- **Web shot**: wraps an enemy. Shoot again to pull, and once more to throw.
- **Minimap position** is under **Options** in Original and **Options → Interfaces** in Remaster. Choose **Left** or **Right** to move the map, compass and markers together. Each edition remembers its own corner. The **Minimap** setting in Remaster changes the design independently.
- **Swing speed limit** is under **Options → Game** in Remaster and **Options** in Original. Use left or right to choose **Original** (default, no extra limit) or 60–180 km/h in steps of 10. This limits horizontal travel while swinging, including boosts. It leaves jumps, web zips and your saved upgrades alone.
- **Web zip** works when Spider-Man faces a surface his web can reach. Press web swing and web shot together. Either button can go first if the presses overlap within a tenth of a second. If the normal aim misses, Spider-Man keeps moving instead of snapping to a lower roof or a distant wall.
- **Web to pole** works on an ordinary enemy near a reachable streetlight or power pole. Press jump during the web tie to hang the enemy from it.
- **Rhino** can be mounted when the prompt appears. Move close and press the wall-climbing button or the web zip combination. While attached, punch to hit or jump to get off. The boss health bar appears in the second phase after the crane sequence.
- **Feeding**: next to a pedestrian or a weakened enemy, Venom's grab recovers health.

## Other keys

| Key | What it does |
|---|---|
| F10 | Graphics options during the game |
| M in the main menu or the pause | Mods (Y on a controller, in the pause) |
| F5, F6 | Apply the changes of the installed mods, unless you assigned those keys |
| Mouse wheel on the map | Zoom |

## Between story missions

With a saved campaign profile, most playable chapters return you to the city. Travel 200 m or collect one city token to unlock **Continue Story** in **Pause**. The pause menu shows the remaining distance. Saving and loading preserves the objective, and **Continue Story** is available when you are free to move outside a city event.

Rhino Rampage leads directly into Rhino Beatdown. If an older save put you on patrol between these two chapters, loading it starts the fight. Opening and closing scenes stay with their chapters. The mission selector still opens chapters directly for replay.
