# SAM Quality of Life Addon

SKSE add-on for Screen Archer Menu (SAM) 0.7.2 on Skyrim AE 1.6.1170.

- Play Idle shows only pose mods (tick list, automatic filter, optional rules)
- Pose search: Play Idle > Search, for example `sit pair` or `sit -chair`
- Favorites can be removed again (SAM can only add them)
- Turning an NPC's head tracking off also works with True Directional Movement
- Equip Weapon takes a weapon from the NPC's inventory, un-sticks the drawn state, then draws it
- Stops the first-person camera floating up with Improved Camera SE 1.1.2.4228

## Requirements
- SKSE64, Address Library, Screen Archer Menu 0.7.2 AE (this exact build of samrim.dll)
- Optional: True Directional Movement, Improved Camera SE. Those parts do nothing if the mod is missing.

Every part checks its target before changing anything and switches itself off for other builds.
Contains no files from SAM, True Directional Movement or Improved Camera SE.
Not for Skyrim SE 1.5.97 or VR.

Log: `Documents/My Games/Skyrim Special Edition/SKSE/SAMQualityOfLifeAddon.log`

## Build
    pip install ziglang
    python -m ziglang cc -target x86_64-windows-gnu -O2 -shared -s -Wall -o SAMQualityOfLifeAddon.dll SAMQualityOfLifeAddon.c -lshell32
