# Free Character Switch (DragonSword: Awakening)

Switch characters mid-fight even while the current one is incapacitated: stunned, knocked down, airborne, frozen,
broken or grabbed.

![Vanilla vs. Free Character Switch: the boar breaks and launches the character; with the mod the next character
switches in right away instead of after the knockdown](media/comparison.gif)

The game only lets the active character switch out while its current action allows it (`bSwitchingRange`), and hit
reactions don't. Free Character Switch turns on the game's own "ignore switching range" option for every switch, so
everything else still applies: the switch cooldown, a dead character, paused actions (cutscenes, hit-stop) and
switch-blocking buffs.

### Debug mode

Off by default. Turn it on with `.\tools\install.ps1 -Debug` (it creates `Mods/FreeCharacterSwitch/debug.txt`; delete
that file or use `-NoDebug` to turn it off). In debug mode:

- **End** toggles the mod in game: high beep = on (default at every start), low beep = off (the game's own rules),
  to compare a scenario with and without the mod;
- each switch the mod allows that the game would have refused is logged to `UE4SS.log`.

## Install

Needs UE4SS 4.0 (the same setup as the other DragonSword mods). Close the game, then:

```powershell
.\tools\install.ps1          # -Debug turns debug mode on, -NoDebug off (see below)
```

Native only: `Mods/FreeCharacterSwitch/dlls/main.dll` + `enabled.txt`. To uninstall, delete `Mods/FreeCharacterSwitch`.
`UE4SS.log` shows `[FreeCharacterSwitch] active` when it loaded; after a game update that moves the hooked function
it says the pattern was not found and leaves the game untouched.

## Status

- [x] Airborne: switching works
- [ ] Stun, knockdown, freeze, break
- [ ] Grabbed by a boss
- [ ] Switching the incapacitated character back in; cooldown still applies

## Build

See `native/CMakeLists.txt` (RE-UE4SS v4.0.0, 30afe5ff; needs Rust on the PATH). Keep the build folder on a short
path: MSVC's tools still fail past 260 characters. Research notes and addresses: [FINDINGS.md](FINDINGS.md).
