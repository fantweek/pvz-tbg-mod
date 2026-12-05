# The "Level" tab in detail

Everything applies only in battle and only in single player. Blocks in the order they appear on the tab.

## 1. Random events after waves
Fire whenever a new zombie wave comes out. Each enabled event rolls its own dice with the chance from "Chance of each event after a wave" (50% by default).
- **Graves** - place real game graves on free tiles in columns 4-9 of random rows ("Graves at a time", 3 by default). Tiles with plants are skipped. A Grave Buster removes them as usual.
- **Fog** - this is **not** a difficulty increase: the event "the wind blows the fog away" removes fog for a while. It works only on levels that have fog; elsewhere it does nothing. The mod never adds fog.
- **Day/night change** - flips day ⇄ night with a real background change. Only on regular 5-row lawns (not on the pool or the roof). When day comes, mushrooms fall asleep (unless "Mushrooms do not sleep by day" is on); at night they wake up.
- *Not included:* rain/storms, timer-based events (only after a new wave), a custom event list.

## 2. Random plants
- "After use, the seed is replaced with a random one": after you plant from a slot, the seed in that slot becomes **another random plant**.
- The pool is all 48 plants, including ones you have not unlocked. A plant already in another slot is not picked. Premium plants (★) appear only if "Plant premium without a base" is on.
- *Does not work* on conveyor levels (the belt supplies seeds there; see "Conveyor"). *Not included:* weights or a blacklist.

## 3. Random battle
- **Random zombies** - each wave is built from random zombies that suit the level type (day, night, pool, fog, roof: Ducky Tube, Snorkel and Dolphin Rider are added on water, Catapult on the roof without Diggers). Zombie count comes from "Zombie count in waves" on the Zombies tab. Flag zombies stay on flag waves. Turning the box off mid-level restores the original composition at once; waves that already came out are untouched.
- **Size of the plant set** (up to the level's slot count) and "Always include a sun-producing plant" (Sunflower; at night a Sun-shroom with 50% chance).
- **"Random plant set and start the battle"** - works from the main menu: the mod picks the level from the Tools tab, you press "Let's Rock!" and the set is filled in by itself.
- **"Only give the set now"** - in a running battle replaces the slots with a random set (seeds ready at once).

## 4. Game: coins, speed, system
- **Value of coins** - multiplier for money picked up in battle (×2 - a silver coin gives twice as much, ×0.5 - half). Amounts are rounded to tens. Money from "Give money" is not multiplied.
- **Game keeps running when minimized / in the mod menu** - the game does not pause when the window loses focus.
- **Game speed** - overall speed multiplier (faster or slower). Hotkeys with the game window focused: **F6** give sun, **F7** kill all zombies, **F8** speed ×2 on/off, **Tab** menu (rebindable), **F11** menu fullscreen.
- *Not included:* 16:10 widescreen without black bars (needs layout addresses for this game build).

## 5. Conveyor
Only levels where seeds arrive on a belt (Wall-nut bowling and similar). On regular levels this block changes nothing.
- **Seed delivery speed** (×0.2-×6). Turns on only if the mod, after watching the delivery counter for a few seconds, sees the expected behaviour.
- **Belt stopped** - no new seeds arrive while the box is checked; uncheck to continue from the same place.
- **Only chosen plants** - every new seed on the belt is replaced with a random one from the checked list. Quick-select buttons: All, None, Attackers, Defenders, Explosive, Sun plants. An empty list means the setting does nothing. On levels with special mechanics (bowling) you need the seeds the game intended.
- **Seed choice:** random or in turn (list order); "No repeats in a row".
- *Not included:* belt capacity, manual seed injection.

## What is verified
The logic of every block is unit-tested against simulated game memory. On a real game check first: graves and day/night change (they call game functions), the conveyor and game speed.
