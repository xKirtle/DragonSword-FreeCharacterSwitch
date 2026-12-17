# DragonSword Awakening: Free Character Switch

An unofficial mod for **DragonSword Awakening** (Steam, Windows) that lets you switch characters mid-fight even while
the current one is incapacitated: stunned, knocked down, airborne, frozen, broken or grabbed. The game normally
refuses the switch until the hit reaction is over.

![Vanilla vs. Free Character Switch: the boar breaks and launches the character; with the mod the next character
switches in right away instead of after the knockdown](media/comparison.gif)

Not affiliated with the game's developer or publisher. Use at your own risk.

## What it changes

The game has two rules that stop a switch during a hit reaction, and the mod's native part lifts both:

- The active character may only switch out while its current action allows it (`bSwitchingRange`), and hit
  reactions don't. The mod turns on the game's own "ignore switching range" option, the one it already uses for
  its signal switches. This covers break and grab.
- The next character may not switch in while the active one is stunned, knocked down, held or airborne. The mod
  turns that check off, which also stops the HUD from greying out the switch icon in those states.

Everything else still applies: the switch cooldown, a dead character, paused actions (cutscenes, hit-stop),
teleporting, switch-blocking buffs and the game's other "switching is disabled" checks. It does no polling and
nothing per frame.

## Requirements

- DragonSword Awakening on Steam (Windows).
- [UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) **4.x** (tested with 4.0.0).

## Install

1. **Install UE4SS** if you don't have it: download the latest 4.x release from the UE4SS GitHub page and extract it
   into the game's `DS\Binaries\Win64` folder (next to `DSClient-Win64-Shipping.exe`). In Steam: right-click the
   game, **Manage > Browse local files**, then open `DS\Binaries\Win64`.
2. **Extract the release zip into the game's folder** (the one with `DS` in it). It puts the mod in
   `DS\Binaries\Win64\ue4ss\Mods\FreeCharacterSwitch`, with `dlls\main.dll` and `enabled.txt`; both are needed.
3. **Start the game.**

To check it loaded, open `DS\Binaries\Win64\ue4ss\UE4SS.log` and look for `[FreeCharacterSwitch] active`.

To uninstall, delete the `FreeCharacterSwitch` folder (or `enabled.txt` in it).

## Settings

Nothing to configure, and no keys by default. For testing there is a debug mode: create an empty `debug.txt` next
to `enabled.txt` (delete it to turn debug mode off), then restart the game. In debug mode:

| Key | Does |
| --- | --- |
| End | toggle the mod: high beep = on (default at every start), low beep = off (the game's own rules) |

and `UE4SS.log` gets:

- a line for each switch the mod allows that the game would have refused;
- a trace line for each switch attempt, with the outcome of each check, for example
  `TrySwitchPC 0 -> 1: refused. Outgoing <character> (state 3); CanSwitchPC(ignoreRange no) no; CanSwitchOut(ignoreRange in no) no: PauseAction yes, in switch range no`.
  If pressing the switch key while incapacitated adds no trace line at all, the game drops the key press before it
  reaches the switch code.

## After a game update

The native part finds the game's switch check by byte pattern. If an update moves it, `UE4SS.log` says
`pattern CanSwitchOut not found (game updated?): mod inactive` and the game runs unmodded.

## Development

The native part is a UE4SS C++ mod in `native/` (Visual Studio 2022 with the C++ workload, Rust, and RE-UE4SS at
the commit of the game's UE4SS, v4.0.0 30afe5ff):

    cmake -B native/build -S native -G "Visual Studio 17 2022" -A x64 -DRE_UE4SS_DIR=<RE-UE4SS checkout>
    cmake --build native/build --config Game__Shipping__Win64 --target FreeCharacterSwitchNative

Keep the checkout on a short path: MSVC's tools still fail past 260 characters. `tools\install.ps1` copies the DLL
into the game (`-Debug` creates `debug.txt`, `-NoDebug` removes it). Close the game first to replace the DLL.

How the game's switching works, with addresses: [FINDINGS.md](FINDINGS.md).

## License

MIT, see [LICENSE](LICENSE).
