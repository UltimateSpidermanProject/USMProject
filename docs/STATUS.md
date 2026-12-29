# Project status

What works, what is missing and how we know. Last reviewed on December 29, 2026.

## Game fidelity

**73% of the tasks on the December 27, 2026 checklist are complete.** The checklist tracks differences between USMProject and the original PC game. Each numbered task counts once. Only completed tasks count toward the percentage.

| Task group | Complete | Partial | Open | Total |
| --- | ---: | ---: | ---: | ---: |
| Player reports and regressions (U01–U58) | 47 | 11 | 0 | 58 |
| Engine and gameplay differences (N01–N38) | 23 | 13 | 2 | 38 |
| **Total** | **70** | **24** | **2** | **96** |

70 ÷ 96 rounds to 73%. Tasks vary in size, so this figure measures checklist completion only. Campaign test results are reported separately below.

U52 is partly complete. The Remaster draws world panels over the comic page using their camera and depth coverage. The remaining lighting, scenery and performance work is tracked in the [Remaster plan](remaster/REMASTER_PLAN.md).

## How it is checked

- **Unit tests**: about 1,700. They run on Linux and Windows. Those that read game files are skipped when there is no game.
- **Runs of the game**: hidden automatic runs of the city, Venom, the first mission, a cut scene and the menus.
- **Campaign**: a run through the 29 chapters that checks that every script reaches its end. It is *assisted*: it moves
  the hero and restores health when needed, so it does not prove that a person can finish each chapter.
- **Real buttons**: another automatic player only uses the stick and the buttons. It finished 15 of the 19 playable
  chapters and saw the 10 that are only scenes. In the other four we do not know yet whether the player or the game is at fault.

There is **no recording of the original program running** to compare paths and timings with. The behaviour comes from
reading that program and its data.

## Known gaps

- Some damage values, ranges and hit timings outside the combo tables are not the original ones.
- Traffic and pedestrians can still do odd things, such as cars taking a bend over the pavement.
- Pushing, picking up and throwing objects is incomplete.
- Some extras of the city (side objectives, police in free roam) are partial.
- Controller vibration is incomplete.
- Moving fast through the city can cause short pauses while it loads.
- Some rare animation formats are not decoded.
- The Remaster edition does not always hold 60 frames per second on High and Ultra, and HDR output has
  never been checked on an HDR screen.

See the [Remaster overview](remaster/README.md) for graphics settings and hardware requirements.

## Reporting a problem

Use the issue form. The most useful details are the chapter or place, the hero, the edition, your graphics card and what the
original game does in the same spot. Do not attach files of the game.
