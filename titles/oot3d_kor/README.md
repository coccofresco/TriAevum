# Ocarina of Time 3D, Korean card (CTR-P-AQEK)

The Korean card is a later compilation than the European one, so its code is a
title of its own: its own translated module, and an adapter with its own
addresses (`TitleAdapter::Oot3dKor`, chosen by the `code.bin` digest
`d3c92811...`). The runtime and the Forge are shared.

| Folder | Holds |
| --- | --- |
| `a32/` | what the inventory cannot see in the code: functions reached only through data, reviewed boundaries, calls whose arguments follow the `bl` |
| `adapter/` | the guest addresses and the title session |
| `forge/` | the supported revision and the tool that adds it to a package |

## What works

Boot, file select, name entry, saving, play, cutscenes, dialogue, the item,
gear, map and save pages, and sound, all with the card's Korean text; the scene
is widened to the output. Checked by automated runs in Link's house, Kokiri
Forest, inside the Deku Tree and the Forest Temple. It is not a playthrough.

In play the interface is TopScreen's: hearts, magic, rupees, keys, the buttons
with their items, the D-pad and the minimap on the upper screen, drawn by the
shared TopScreen code from this card's addresses
(`adapter/oot3d_kor_title_contracts.h`).

| Input in play | Does |
| --- | --- |
| START | opens the page that was open last, the items at first, and closes it; L and R turn the pages |
| SELECT | opens the save page; on the items, the gear and the options, shows and hides what is written about the choice |
| ZR, ZL | the items I and II |
| D-pad up, down | the view, the ocarina |
| D-pad left, right | as an adult the iron and the hover boots, as a child the items I and II |
| right stick | with the gameplay camera on, turns the camera around Link |

What each direction of the D-pad does is chosen in F1 > Controls > Shortcuts,
apart for the adult and the child, among all of TopScreen's actions: boots,
tunics, swords and shields, items directly and the items of a slot. The choice is
in `data/config/topscreen_ui.json`. The gameplay camera, its speed and its
inversions, the camera's distance and its field of view are in F1 > Controls >
Camera and in the in-game menu; the camera is off at first. The minimap can be
hidden in the in-game menu.

The file select is TopScreen's: the slots, the choices of a slot and the logo at
the left, Link and what is written about the version at the right
(`TopScreenReframedFileSelect` with the addresses of `kOot3dKorFileSelect`). The
name's confirmation is over the same sky, drawn as the pages are. What asks for
the original or the Master Quest, before the file select, is still the card's
lower screen at the whole height.

The items, gear, map and save pages, the options and what the game over asks are
drawn at the whole height of the upper screen
(`adapter/oot3d_kor_topscreen_pages.cpp`): the game's own draw of the page is run
once more as the last of that screen, so the mouse is still its stylus. While the
ocarina is played, the song's name and its notes are over the picture:

| Input with the ocarina | Does |
| --- | --- |
| D-pad left, right | the song before, the song after |
| D-pad up | hides and shows the name and the notes |
| B | puts it away |

The lists of the hint movies are still the card's lower screen, at the whole
height. **F3** also shows it in play and in the file select, in place of the HUD
and the pages, stepping through small, medium, large and hidden; hidden, the
default, is the TopScreen interface.

TopScreen's options for play itself are here too, by the shared code
with the addresses and registers of `kOot3dKorGameplay` and `kOot3dKorRain`:

| Option | Does |
| --- | --- |
| Quick put away | an item in the hand can be put away at once, not after a second |
| Landing roll | Link rolls when he lands after a fall with the stick held forward, and that roll also breaks the floor web of the Deku Tree |
| Roll dash | with the action button held after a roll, Link runs on faster; it plays the animations of `resources/topscreen/singlescreen-3.0/zelda_link_ext.zar` |
| Aiming reticle | shows where the bow or the slingshot will hit |
| 3D rain, Rain density | the rain falls around the camera, lands on the ground and on water, and stops at roofs |

They are in the in-game menu (Game > Gameplay) and in F1 > Controls > Gameplay,
and kept in `data/config/topscreen_ui.json`. They stay on while F3 shows the
lower screen.

The system keyboard is not emulated. The name it returns is the first line of
`data/config/player_name.txt` (UTF-8, up to eight characters), read each time
the game asks; the file starts as 링크.

The effects of the in-game menu's Graphics tab and of F1 work as they do on the
European card: the lighting models, directional and point shadows with the room
shadow shells, ambient occlusion, reflections and grass. The shared code reads the
scene, its clock, its lights and the player at the addresses of
`adapter/oot3d_kor_scene_code.h`. They were compared with the European card in
nine places: outside, in a house and in dungeons, by day and at night. Global
illumination works too, where the build offers it: it is experimental and withheld
from releases (`THREE_DS_RECOMP_OFFER_EXPERIMENTAL_GI`,
`docs/TRIAEVUM_SCREEN_SPACE_GI.md`).

The controller rumbles for the same two events as on the European card, a loss of
health and a hard landing (`titles/oot3d/gameplay/oot3d_rumble_events.h`), off by
default. Builds with `TRIAEVUM_DEVELOPER_TOOLS` have its developer tools: the
warps call this card's own transition code at the addresses of
`adapter/oot3d_kor_dev_warp.h`, and the free camera, which photo mode uses in
every build, works with both interfaces.

The card draws with the European card's programs, so `forge/register_title.py`
binds the packaged guest shaders and pipeline recipes to it and Forge prepares
them before the first start. In 25 places the pack held every shader of the
game's own; what it lacked were the variants the graphics effects add, which it
lacks for the European card as well. The precomputed light tables name the
European RomFS and stay unbound: Forge makes this card's.

## Building the module

`KOR` holds the card's `code.bin`, `exheader.bin` and the runtime's
`process-manifest.json`; the tools run from the repository root.

```sh
A=titles/oot3d_kor/a32
python tools/ctr_title/linear_inventory.py KOR/code.bin KOR/process-manifest.json OUT/inventory.csv \
  --prefix oot3dk --profile kor_rev0 --init-table 0x500ECC 0x501B00
python tools/oot3d/native_a32_runtime/generate_whole_aot.py --code KOR/code.bin --exheader KOR/exheader.bin \
  --inventory OUT/inventory.csv --supplemental-entries $A/supplemental_entries.csv \
  --boundary-audit $A/callable_boundary_audit.csv --inline-argument-calls $A/inline_argument_calls.json \
  --inventory-output OUT/inventory_entry.csv --output OUT/aot_program.json
python tools/ctr_title/build_title_cpp.py OUT/aot_program.json KOR/code.bin OUT/cpp \
  --selection OUT/selection.json --title oot3d-kor-d3c92811
cmake -S tools/triaevum_release/linux_title -B OUT/title -G Ninja -DTRIAEVUM_TRANSLATED_TITLE_DIR=OUT/cpp
ninja -C OUT/title
```

## Adding it to a package

```sh
python titles/oot3d_kor/forge/register_title.py --package PACKAGE --plugin OUT/title/triaevum_title_aot.dll \
  --runtime BUILD/TriAevum.exe --translator-identity SHA256 --source-commit COMMIT
```

The released Forge then recognizes the card from the package's own data. The
other titles of the package are bound to the new runtime; they were not tested
with it.
