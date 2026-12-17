# Free Character Switch — research notes (17 Dec 2026)

Game: DSClient-Win64-Shipping.exe, image base 0x140000000 (same build as Free Climb / Auto Clear notes).
Internal name for swapping characters: **Switching** (`DENM_PCKeyAction::Switching_1..3` = 9..11).

## Call chain (client, swap key pressed)

```
0x144682080 (input handler)
 └ 0x144667ca0  picks normal vs. mounted path (controller +0xfb9 = current slot, +0xfc8/+0xfd0/+0xfd8 = party PCs)
    └ 0x144667a80  TrySwitchPC(controller, slot)            -> calls ServerSwitchPC RPC stub 0x1443b28f0
       └ 0x14464cf70 CanSwitchPC(controller, slot, flag)
          └ 0x14464ce90
             ├ 0x14464cad0  slot valid ("Invalid Current PCIndex", "Already Selected PCIndex")
             ├ 0x1445b0700  CurrentPC.CanSwitchOut(ignoreRange, reason)
             │   ├ 0x1445afa60  PC state byte +0xf84 must be 3
             │   └ 0x144544830  ActionComponent(+0xd90).CanSwitchOut(ignoreRange, reason)   <-- THE GATE
             └ 0x1445b09b0  TargetPC.CanSwitchIn(reason)
       then extra checks in TrySwitchPC: buff ids 90005 / 90006 (0x15f95/0x15f96) block switching
```

## The gate: `UDsCharacterActionComponent` CanSwitchOut (0x144544830)

```
if PauseAction(this)  (0x1445547c0, byte +0xca)          -> false  "{0}: PauseAction"
if owner check == 1   (0x142c19530)                     -> true
if IsInSwitchRange(this)  (0x14451f510)                 -> true
if ignoreRange (2nd arg, bool)                          -> true
else                                                    -> false  "{0}: Is not switch range"
```

`IsInSwitchRange` = byte `+0xb7` (set by `UDsAnimNotifyState_SwitchingRange`) **or** the current action set's
`UDsActionPropertyRange.bSwitchingRange` (+0x36). Hit-reaction action sets (stun, down, air, grab, freeze...) don't
have it, so the swap is refused. The `ignoreRange` argument is the game's own `IgnoreSwitchingRange`
(`FDsKeyAction.IgnoreSwitchingRange`, used by signal/tag switching).

Unique byte patterns (sig.py):
- 0x144544830 CanSwitchOut: `48 89 5C 24 08 48 89 6C 24 10 56 57 41 56 48 83 EC 70 49 8B E8 0F B6 F2`
- 0x14451f510 IsInSwitchRange: `48 83 EC 28 80 B9 B7 00 00 00 00 75 ?? 66 83 B9 74 03 00 00 00 7C ?? 48 83 B9 08 04 00 00 00`

## Proposed mod

Native UE4SS C++ hook on 0x144544830 (single caller: the switch path), forcing `ignoreRange = true`.
Keeps PauseAction, death/state, cooldown, buff blocks and target checks. Do **not** hook IsInSwitchRange
globally: it also feeds `UDsPCComboComponent` signal-switch logic (0x14454a800 / 0x14454a990).

Pure-data alternative: set `bSwitchingRange = true` on the hit-reaction `DsActionPropertyRange` objects from Lua
(needs their names first; a probe could dump them).

## To test in game
- Stun, knockdown/down, airborne (launched), freeze/ice, break, grabbed by a boss
- Outgoing character's CC when switched back in; switch cooldown still applies
- Grabbed: the grabber holds the outgoing PC; watch for soft-locks or the new PC teleporting into the grab
