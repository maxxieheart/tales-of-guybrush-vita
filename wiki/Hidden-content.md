# 16. Hidden and unused content in chapters 1 to 5

[Home](Home) · previous: [What is ported](What-is-ported) · next: [Glossary](Glossary)

What lies in the PC data of the five chapters that a player never sees: a developer menu, cut conversations,
an early test version's lines, unused music and pictures, leftovers of other platforms and other
Telltale games. Also how it was found.

Chapter 1 was searched on 2026-12-17 in two passes, and again on 2026-12-26 together with chapters 2 to 5
(`RECON.md`, entries "hidden content"). As in the rest of the wiki, nothing of
the game is reproduced here: the findings are described in our own words, with file names so you
can find them in your own copy. Everything extracted (sounds, pictures, lists) stays in
`tmp/hidden/`, never in git.

Each chapter has its own part: **chapter 1 is 16.2, chapter 2 is 16.3, chapter 3 is 16.4, chapter 4 is 16.5 and chapter 5
is 16.6.** The languages, which all chapters share, are 16.7.

---

## 16.1 How to search

A file is "hidden" if nothing in the game ever names it. Telltale files name each other in two ways,
and a search has to check both:

1. **By name, as text.** Scripts, scenes, chores and property sets often hold the other file's name
   (`sk20_guybrush.d3dmesh`) or just its stem (`sk20_guybrush`).
2. **By name hash.** Inside meta-stream files a reference is usually the file name's **CRC-64**
   (lower case, polynomial `0x42F0E1EBA9EA3693`, the same function as the engine's `crc64` in
   `src/engine/meta/meta.cpp`), stored as 8 bytes. Look for every 8-byte value at every byte offset.

The steps used:

- Unpack the data, menu and texture archives (chapter 1: 10,522 files; the voice archive only as a list) with
  `tools/formats/ttarch.py extract`; use the decrypted scripts in `tmp/pclua/`.
- `tmp/hidden/refs.py`: for every file, does any *other* file name it by text or hash? First pass by
  loose words: 3,550 unnamed; matching whole `name.ext` words: 3,036. The remainder is almost all
  per-line face animations (`.anm`) and shader variants (`.t3fxb`), which the engine finds by
  building names at run time. They are not hidden content.
- `tmp/hidden/langrefs.py`: the same for text lines. Every line in `english.langdb` has a 32-bit id;
  look for it in dialogs, chores, scenes and property sets (4-byte values at every offset) and as a
  number in the scripts. 114 of 2,422 are used nowhere.
- A line is voiced if the voice archive has `<id>.aud`. A `.aud` is an Ogg Vorbis file behind a
  56-byte header. Cut at `OggS` and any player plays it.
- Textures: a `.d3dtx` holds a DDS image. Cut at `DDS ` and Pillow opens it.
- **Then check each candidate by hand.** Names built from pieces fool the search:
  `vox_d'orowhistle` looked unused only because the apostrophe split the word, and some numbered
  chores are reached through their dialog. Search the whole data for a distinctive part of the name
  before calling anything unused.

The search of 2026-12-26 took the line ids from the parsed files instead of from every offset. As a control the same
programs were run on chapter 1 again: they gave the same 114 unused lines and nearly the same number of unnamed files.

**Traps.** In chapter 2 each of these looked like a find and was not:
- Music is named `.mid` in the scripts and the scenes. If that is missed, 18 pieces that do play look unused.
- `cs_catchRedHerring` is started from another item's exit script (`mExitScript`), so look there too.
- Idle talk (`idle_...`, `ambient_...`) is never started by name, but its lines are also in one long background chore.
- Hints are started as `hint_` plus the puzzle's name, and LeChuck's experiments as `used_` + thing + `_` + thing.

And in chapters 4 and 5:
- A conversation can **rename a thing** (an action of an item's rule sets "Useable - Name"): the well becomes `firefliesWell` once
  there is sugar in it, so `use_firefliesWell` is used although no script and no scene has that name.
- The leg lamp's 21 pictures are named from colour and shape, Guybrush's places in the finale from a number
  (`adv_finale_guybrushStation` + n, `cs_enterStation` + n).
- A recording without a line of its own can **belong to another line**: the language file's `mhVoiceData` names it (16.7).

## 16.2 Chapter 1, Launch of the Screaming Narwhal

> **Spoiler warning:** names scenes, puzzles, hints and cut lines of chapter 1.

### What the game itself can open

- **A developer menu, reachable in the PC release with Ctrl + Shift + D + F1** (all held).
  `debugmenu.lua`, `debug.imap` and `ui_debug.scene` load with every chapter. The menu opens only
  in a tool build or while the developer keys are held: the PC exe checks Shift, Ctrl and D together,
  while the iPad's check is always false. It has a button for each part of the chapter (Prologue, Beach,
  Dock, De Singe's Lab, Jungle, Voodoo Lady, Treasure Hunt, Finale), plus Menu and Credits. The item
  icons page (F2) is filled only in a tool build. The port does not have `DeveloperKeyPressed`
  yet, so the menu does not open there.
- **The trial version's ending.** `prologue.lua` plays a marketing ending instead of the normal one
  when the game is not registered. The port always counts as registered.

These are the only hidden things a player of the PC game can reach. Everything else here lies in the archives unused.

### The makers' notes

Every conversation file still holds the notes its makers wrote beside the lines (`mNotes` in a `DialogExchange`), each with
its writer and date. They say what is to be seen, which animation, sound or effect is wanted, and under what condition a
line is heard. Chapter 1 has 2,642, from 5 March to 3 July 2009, the most of the three chapters. Some of what they tell:
- The logos were to float by as driftwood on the sea, with Guybrush drifting past them unconscious under the opening
  credits.
- De Singe's lab: in a grander version, Guybrush would have sat on the table from the start of the talk. The way he
  learns to move the table was cut and had to be shown differently.
- D'Oro's map was planned with monkeys, birds, bees and tigers that get louder the nearer Guybrush comes to an exit.
- The wheel of cheese: the makers noticed late that players would try it on other idols. They made up for it with a line
  in which Guybrush admits that nobody thought of it.
- The artists ask each other questions, such as whether a pirate may have no eyebrows, or what the monkey is doing in a
  scene.
- **They say how things were meant, so they can settle questions about the port.** The weather vane is one: every place
  has an object for the wind's direction, and the vane's pointer is to face it. That is what patch 0081 does.

### Cut conversations and lines

- **Two cut conversations with choices**, `demo_guybrush_elaine.dlg` and
  `demo_guybrush_lechuck.dlg`. Guybrush talks with Elaine and with LeChuck during the opening fight
  (about root beer, the glowing cutlass, the monkeys, whose wife Elaine is). Only a few of their
  lines have text, and two are voiced. Nothing refers to either file.
- **An early test version set on Melee Island** (about 75 lines in the language file, none voiced):
  Guybrush in the SCUMM Bar, recruiting a pirate who defends his bar by insult arm-wrestling, two
  dart players, a prosthetics shop, and the Voodoo Lady joking about her contract with LucasArts.
  The same lines appear again under De Singe's name, apparently to test a speaker. They look like a
  prototype written before the chapter's story was set.
- **Cut lines of the chapter itself:** De Singe looking at Guybrush's skin under a microscope-like
  machine and telling how he was exiled; more Elaine and LeChuck lines from the cut conversations;
  monkey noises.
- **Three cut lines with recorded voices:** ids 114194816, 114195200 and 114195584 (Guybrush, at
  sea, about a sea monster, setting sail with Winslow, and LeChuck's trickery).
- **Console and demo text:** a PlayStation-style tutorial (cross button, L1/R1), a pause message
  for a SELECT button, a "Purchase" button, the demo's thank-you text, and a warning about save
  slot 1.
- **Five cut hints with recorded voices.** The scripts have no puzzle of these names:
  - `hint_checkPockets`: Guybrush and Elaine in the opening fight;
  - `hint_idols`;
  - `hint_getFlowers`: a sneeze;
  - `hint_goToTown`;
  - `hint_moveOn`: the Voodoo Lady sends him off.
- **One more cut line with a recorded voice,** `use_keelhaulerPersonals_person`: Guybrush keeps the newspaper's personal
  ads for himself. The thing it is about does not exist in the game.
- **Five recordings without text:** 108239232, 108239488, 111593472, 112374400 and 112374656. The movements of the speakers'
  faces are there. Speech recognition gave a rough idea of three: Guybrush apologises for the trouble with his hand, he
  asks whether something belongs to somebody, and he finds it hard to be short with someone as friendly as Winslow, though
  he really wants that boat.

### Music, sounds, pictures, animations

- **Music nothing plays:** `hands-on-deck.aud` (46 s), `ship-at-sea.aud` (32 s), and
  `main-theme-full.aud` (95 s; the credits use other cuts of the theme). Unused sounds: lightning
  1, 2 and 4, ship monkeys, a bolt rattle, an arrow-select click, a map scribble, a success stinger.
- **Pictures:**
  - a treasure chest in three materials (wood, metal, bolts, with bump maps) and a gold parrot's
    bump map, which no mesh of chapter 1 uses;
  - the PC's own arrow mouse pointers (`cursor_default`, grey, and `cursor_highlight`, green);
  - a Voodoo Lady chair and shack door;
  - spare baked-lighting pages of the beach, dock and jungle.
- **Animations of characters who are not in the chapter:**
  - `sk03_idle_mommabosco`: Momma Bosco is from Telltale's *Sam & Max*, so this is left over from
    the shared female skeleton;
  - a "Stinky" idle and walk.
  
  Unused animations of the cast: De Singe examining an x-ray, Guybrush getting slapped, quick turns,
  monkey arm gestures, and about 250 face gestures.
- **Other:**
  - `adv_flotsamjunglemap.wbox`, a walk area for a jungle-map location that is not in the game;
  - the `windlass_40` fonts;
  - scorpion and palm-tree skeletons;
  - spin chores for the Merfolk idol wheels and extra calendar light shows.

### Leftovers of other versions

- `ui_text_ps3.dlg` and `ui_text_ipad.dlg` are unused by the PC's scripts; the Wii one is used by `ui.lua`. Since
  patch 0114 the port shows some of their hints on the Vita, because they speak of a touch screen and a stick
  ([Porting to the PS Vita](Porting-to-the-PS-Vita), 7.3);
- an extensionless `sk20_guybrushsitonbutt`;
- `ui_joymouse.scene` is *not* a leftover: it is the click-and-drag walking circle.

## 16.3 Chapter 2, The Siege of Spinner Cay

> **Spoiler warning:** names scenes, items and hints of chapter 2.

The search covered the 9,794 files of the data, menu and texture archives. Nothing names about 2,000 of them, but
1,691 of those are faces for single lines, which the engine finds by the line's number. This is what is left:

### The makers' notes

Chapter 2 has 1,573, from 6 May to 13 August 2009. What they tell of how the chapter was made:
- The opening sword fight was planned with the keyboard: the player was to walk Guybrush from one part of the ship to
  the next. On 3 July 2009 it was changed to happen through the conversation, because the controls had changed.
- Never made: a seagull that lands on the wooden manatee on Roe Island if the player waits too long. An empty item,
  `hint_seagull`, is still there.
- One scene, with LeChuck and his monkey, is meant as a nod to a well-known cartoon about two laboratory mice.

### Cut moments and lines

**Voiced and complete.** Nothing in the game starts them. Those marked * were started by hand in the port
and play as they should:
- `cs_exitCliff` *: Guybrush will not leave LeChuck alone with the turtle artifact (two lines, `env_spoonisle.dlg`);
- `cs_exitFishingWell` *: he shakes the bait off his hook before leaving the well;
- `hint_islands` *: McGillicutty threatens to maroon his crew. It hints at the other islands and was meant for when the
  cannon is fired;
- `hint_useEyeOfTheManatee_paper`: a hint about the blank paper from the manatee;
- `examine_hookBaitGlowy`, `examine_hookBaitFishEggs`: looking at the hook with bait on it (there is no such inventory
  item);
- `use_merfolkKeyLeChuck`: using LeChuck's key. Both of its lines are heard elsewhere.

One hint was written and never recorded: line 125309952, about the pirates who never take their eyes off the treasure
chest.

**Unlike chapter 1,** there is no early test version, no whole cut conversation and no line without a conversation:
each of the 2,075 English lines belongs to one.

### Music, sounds, pictures, animations

**Pictures.**
- `title_cardch2revised.d3dtx`: **a painted title card of the chapter in Russian**, 2048 x 2048. Nothing shows it, and
  chapters 1 and 3 have nothing like it.
- A background model for the big sea map that no scene uses (`ui_mapgulfmelange_background`), a water spray, and
  textures left over from chapter 1.

**Music and sounds.** `lechuck-medium.aud` (50 s; the game uses only the slow and the fast one) and
`swordfight-speak.aud` (27 s; the name suggests a version for talking during the sword fight). `ui_arrowselect` is left
over, as in chapter 1.

**Unused scenes and movements.** Small idle scenes for the pirates in the blockade, the ships bobbing, a raft,
Trenchfoot firing his cannon, and four moves of Guybrush's sword fight.

### Leftovers of chapter 1

Six recordings without text (the parrot speaking in Guybrush's voice, five monkey
noises), the skeletons of its characters and things, De Singe's and the Voodoo Lady's faces, and two texts for the
opening titles.

### The developer menu

It is here too (16.2): Prologue, Roe Island, Spinner Island, Spoon Island, Boulder Beach Island, Brillig
Island, Isle Of Ewe, Blockade, Ship Battle, Finale, then Menu and Credits. It opens and draws in the port on the PC when
`IsToolBuild` answers true; its buttons were not pressed.

## 16.4 Chapter 3, Lair of the Leviathan

> **Spoiler warning:** names scenes, puzzles and the finale of chapter 3.

The search covered the 11,333 files of the data, menu and texture archives (1,122 of them shaders), 2,041 voices and
2,535 English lines. Every line belongs to a conversation, and there is no cut conversation.

### Morgan's shouts in the finale, never heard in the original

This is a slip in the original. While Guybrush is in the cage, and after he
has got out, a thread in `finale.lua` is meant to make Morgan call something now and then. It starts the item
`ambient_morgan`, but the two items in `env_oceanfinale.dlg` are called `ambient_morgan1`. There is none by the shorter
name, so nothing is said. The port looks up the whole name, as the original's `GetSoloItem` does; in release 1.0
its log shows the script asking again and again without a conversation starting.
- Ten different lines are lost, all recorded and with their gestures: four for the cage and seven for afterwards (one is
  in both). Started by the right name, they play as they should.
- This has not been checked in the real game yet.
- **The port lets her shout since release 1.1** (patch 0086, a change to the original): the two items get the name the
  script asks for when the file is read. `TOMI_MORGAN_SILENT=1` switches it off, as in the original.
- In the scripts of all five chapters it is the only slip of this kind that matters. Two others are harmless, because
  nothing exists under those names: `cs_enterNorthScene5` in chapter 1 and `cs_inventoryDisabled` in chapters 2 to 5.

### The makers' notes

Chapter 3 has 2,479, from 16 June to 21 September 2009. One writer signs 414 of them with a manatee version of
their own name. The notes describe the skull swap as being like one in a well-known adventure film. They also wonder
about forcing the inventory open, as a joke, when the golden parrot is wanted.

### Cut and unrecorded lines

**A cut hint:** `hint_voodooSpell`, voiced: Guybrush, in the Voodoo Lady's body, about mixing the cards. `episode.lua`
has no puzzle of that name.

**Moose's words announcing the pirate faces** (`manateebelly_guybrush_bugeye.dlg`): 17 of them are in the file a second and third
time under other ids. No chore holds those copies, so they are never spoken.

**Four recordings that looked as if they had no text** (122312704, 123148672, 123148928, 123149056) belong to other lines; the
French and the Russian text say which (16.7). The first is the short question when Morgan is woken, which was silent
in release 1.0.

**The manatees' English lines:** 73, of which 24 have a recording of their own. In the French and the Russian text most of the others,
and 19 lines that Guybrush says in their language, borrow one of those recordings. The English and the German text do not say so, so there
67 lines are silent. Whether they are in the real English game too has not been checked. The scenes were made for those
recordings: in all 88 places the line lasts exactly as long as the recording. The port plays them since release 1.1 (patch
0090; `TOMI_MANATEES_SILENT=1`: as before).

### Music, sounds, pictures

**Sounds:** `stinger-success-4.aud` (7 s) and `belly-act2-bongossinglemeasure.aud` (4 s, one bar of the bongos).

**Pictures and models:** only leftovers from chapters 1 and 2.

### The developer menu

It is here too (16.2): Prologue, Manatee Mouth, Manatee Belly, Ocean Floor, Open Sea, Voodoo Lady, Finale I, Finale II,
then Menu and Credits.

## 16.5 Chapter 4, The Trial and Execution of Guybrush Threepwood

> **Spoiler warning:** names scenes, puzzles and moments of chapter 4.

The search covered the 12,683 files of the data, menu and texture archives (1,122 of them shaders), 2,151 voices and
2,680 English lines. Little was cut, and there is no unused conversation.

### The makers' notes

Chapter 4 has 2,556, from 23 July to 22 December 2009; one writer signs with a nickname. What they tell:
- The voodoo chest: the top card of the deck was to show Guybrush opening that very chest with his hook. The writer
  wanted the joke in, but did not think it critical.
- When Guybrush wins the pepper, a banner, confetti and balloons were to come down, or whatever the budget
  allowed.
- What Morgan whispers is meant to be misunderstood. The note leaves it to the next chapter's writer to make something
  of it.
- The writer comes across one of their own courtroom jokes, does not remember writing it and thinks it should be cut.
- An artist asks whether Guybrush should be able to open any lock with his hook, then answers the question: he gets his
  hand back soon.
- The crowd's noises in the courtroom were written as a line for each pirate and mixed together. The game plays the mixtures
  (`gallery_murmur.aud`, `gallery_gasp.aud` and four more); the single recordings are still in the archive.

### Cut moments and lines

**Voiced, and nothing starts them:**
- `cs_reactToNewMapConnection` (`env_flotsamjunglenight.dlg`): Guybrush notices that a jungle path now leads somewhere else;
- `use_sugarSack_waterBarrel`, two versions (`env_flotsamtownbeach.dlg`): he tries the sugar on a water barrel at the beach, before
  and after he has read De Singe's notes. No thing there has that name.

**Seven unused texts,** all for a console version: the names of buttons, a pause message for a SELECT button, and a
warning about save slot 1.

**Two recordings that looked as if they had no text** (127795072 and 129266560) are borrowed by four lines in the
courtroom. Those lines were silent in release 1.0 and are heard since 1.1 (patch 0085, see 16.7).

### Music, sounds, pictures, animations

- `adv_jungle8_moths.chore`: a swarm of moths for one of the jungle's clearings.
- `sk03_action_elainePullsSwordOutOfDartboard.chore`: Elaine pulls her sword out of the dartboard, with Morgan beside her and a
  camera of its own.
- `obj_electrocute.aud`, a sound.
- Gestures: a proud Guybrush, five of an amazed De Singe, four of LeChuck, two of Elaine, and an albino rat that pops out from
  behind some cheese.
- Left over from chapter 1: the walk area of the jungle map, and the glassblower's machines.

**Files beside the archives:** the game's folder holds `amb_MerfolkMachineRoom.wav`, which no archive has, and other
versions of two chores and two conversations. The port reads the archives and does not look at these files. Whether the
real game does is not known.

### The developer menu

It is here too (16.2), with ten places, all in the jungle: Entrance, Altar, Calendar, Well, Beast Lair, Voodoo Chest and
the four idols; then Menu and Credits.

## 16.6 Chapter 5, Rise of the Pirate God

> **Spoiler warning:** names scenes, the finale and the end of chapter 5.

The search covered the 12,653 files of the data, menu and texture archives (1,123 of them shaders), 1,981 voices and
2,370 English lines. Again there is no unused conversation.

### After the end

Not cut, but easy to miss: after the last scene with the Voodoo Lady, the PC version shows **a teaser for the makers' next Sam & Max
game**: a waving pirate flag with a rabbit's skull and a web address (`cs_smPromo`, `ui_smPromo.scene`). It was added in February 2010,
according to its note, and only on the PC (`IsPlatformPC` in `epilogue.lua`). The port shows it.

### The makers' notes

Chapter 5 has 1,739, from 14 September 2009 to 6 February 2010. In 49 of them the animators ask and the writer answers. What they
tell:
- **The finale was planned bigger.** Winslow was to come back with a small army, fire sea horse heads from his cannons and call up a
  giant manatee. The writer already wondered whether to drop the manatee; an animator then noted that it was going.
- The writer would rather save on small things at the start, so that there is more to spend on the finale.
- The poster in the jail: a pirate woman in the pose of a well-known prison film's poster.
- The barrel of Banang at the club: the odd thing Guybrush does after many clicks is a nod to Sam & Max.
- The music at the opening was to sound like the crypt in *The Curse of Monkey Island*.
- How Guybrush is to hang from a rope by his foot in the finale: the writer does not know either, and calls it about the
  hardest thing to animate.

### Cut moments and lines

**Voiced, and nothing starts them:**
- `use_wheel` (`env_oceanshiplechuckfinale.dlg`): Guybrush looks at the ship's wheel in the last fight. The wheel's name in the game is
  `shipWheel`, so this line does not fit it. It may be a slip like Morgan's, but the wheel's place in the fight was not looked at;
- `use_spell_ted` (`env_crossroadsthievesden.dlg`): he asks the thief about the ingredients of the spell. The spells in his pockets have
  other names;
- line 135716736: Guybrush reminds LeChuck that he usually tried to kill him and steal his wife. No conversation holds it.

**One recording that looked as if it had no text** (134810880) is borrowed by a line in the French and the Russian text (16.7).

### Music, sounds, pictures, animations

- Eight sounds, among them a second version of time standing still, Guybrush spat out by the Crossroads, and more of the
  dog running and digging.
- `bg_club41_bugeye.chore`, `crossroadsRipExpand.chore` (the rip growing), `crossroadsWarpedPlacement.chore`, and the
  digging pirate straightening up.
- The three ghosts at the Crossroads without their glow (four models).
- Movements of two characters from *Sam & Max* (Bosco and Grandpa Stinky), and one of Galeb in the manner of a well-known film pirate.

**Files beside the archives:** as in chapter 4. Here they are three chores and a conversation, among them the last scene
and the teaser. Chapter 3 has one too (its opening).

### The developer menu

It is here too (16.2): Gateway, Swordfight, Crossroads Center, Thieves Den, Treasure Hunt, LeChuck's Ship, Ocean Raft, Ocean Floor, Club 41 as a ghost, possessed
and as a zombie, Flotsam Jail 1 and 2, Jungle Clearing, then Menu and Credits. The finale is not in the list.

## 16.7 Languages

- The PC data of every chapter has English, French, German and Russian text. The voices are
  English only and are shared, because a line's voice is named by its id and the ids are the same
  in every language.
- **A line can borrow another line's recording or mouth movement:** `mhVoiceData` and `mhAnimation` in the language file name
  it. English has four borrowed recordings (chapter 4), French and Russian 95 (3, 86, 4 and 2 in chapters 1, 3, 4 and 5),
  German 3. Release 1.0 looked only for a recording with the line's own number, so these lines were silent there. Since
  release 1.1 the port uses the borrowed ones (patch 0085; `TOMI_OWN_VOICE_ONLY=1`: as before).
- The iPad has English, German and Russian; the iPhone English and German; the Wii chapter 1
  English only.
- The port offers all four on the title screen's plank. Since 2026-12-21 the plank shows a row of
  flags (the chosen one bright, the others faded), drawn by the port's own code because the PC data
  has no flag pictures; a tap or click on a flag chooses that language (`TOMI_LANG_NAMES=1`: the
  language's name, as before).
- Russian needs Cyrillic letters, which the game's fonts do not have. The port draws them from the
  free PT Serif font (SIL Open Font License; `tools/fonts/make_cyrillic.py`,
  `src/engine/render/cyrillic_glyphs.inc`). See `RECON.md` "Russian".

## 16.8 Ideas not done

- Port `DeveloperKeyPressed` (for example, a held button combination on the Vita) so the developer
  menu opens. It gives a jump to every part of the chapter.
- Make chapter 1's cut conversations playable. They have choices but mostly no text or voice, so they would
  show little.
- See what the real game does with the files beside the archives (16.5, 16.6), and with Morgan and the ship's wheel (16.4, 16.6).
