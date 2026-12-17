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
- Stun, knockdown/down, airborne (launched), hold, freeze/ice, break, grabbed by a boss
- Outgoing character's CC when switched back in; switch cooldown still applies
- Grabbed: the grabber holds the outgoing PC; watch for soft-locks or the new PC teleporting into the grab

## v0.1.0 feedback: break and grab work, airborne and downed don't

Reported by a tester (Barduk, Gauron, big slimes, harpies). Static review of the switch path:

- The hooked CanSwitchOut is on every path to a switch: TrySwitchPC (0x144667a80) -> CanSwitchPC (0x14464cf70)
  -> 0x14464ce90 -> 0x1445b0700 -> CanSwitchOut. The server side of the ServerSwitchPC RPC (0x14466b7a0) calls
  CanSwitchPC as well. The only other path is the mounted one (PC +0xcb8 = mount, 0x14464d060 / 0x1445b0790).
- So something other than the switch range refuses. Candidates, in the order the game checks them:
  1. TrySwitchPC's own check before CanSwitchPC (0x144667b34..0x144667bba: some mode flag, check 0x2712, then
     buffs 90005/90006: in that mode the switch is refused *unless* one of those buffs is present);
  2. the outgoing PC's state byte +0xf84 != 3 (0x1445afa60);
  3. PauseAction, action component byte +0xca (0x1445547c0), checked before the range in CanSwitchOut;
  4. the incoming PC's CanSwitchIn (0x1445b09b0);
  5. the key press never reaching TrySwitchPC (the Blueprint entry 0x144682030 -> 0x144667ca0, or 0x144667d50).
- The game's refusal reasons can't be read: CanSwitchPC hands its checks an FReason with the "set" flag (+0x10)
  already 1 and an empty string, and 0x144550360 only writes a reason when that flag is 0.
- Debug mode now traces each attempt (entry point, TrySwitchPC result, state byte, CanSwitchPC, CanSwitchOut with
  PauseAction and range, mounted check), so one test against a launcher or a knockdown tells which one it is.

Trace hook patterns (sig.py):
- 0x144667ca0 RequestSwitch (Blueprint entry): `48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 44 0F BE 81 B9 0F 00 00 41 0F B6 F1`
- 0x144667d50 second entry: `48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 48 8B D9 4D 8B F0 0F BE 89 B9 0F 00 00`
- 0x144667a80 TrySwitchPC: `48 89 5C 24 08 48 89 6C 24 10 56 57 41 54 41 56 41 57 48 83 EC 60 48 8B F9`
- 0x14464ce90 CanSwitchPC (inner): `48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 0F B6 EA`
- 0x14464d060 mounted check: `48 89 5C 24 18 57 48 83 EC 60 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 50 0F B6 FA`

### Result of the debug trace (airborne, Gawron dungeon)

Switch presses come in through the second entry (0x144667d50). While airborne: `CanSwitchOut` yes (mod),
`CanSwitchPC` no, so the incoming PC's `CanSwitchIn` refused. TrySwitchPC's return value is not a reliable
success flag (null on some successful paths); the trace now uses CanSwitchPC's result instead.

`CanSwitchIn` = 0x1445b09b0 -> 0x1445afb30, refusal strings in order: `IsDead`, `IsTeleporting` (global flag),
`Switching is disable` (outgoing PC = controller +0x980 via 0x1446581c0, checked by 0x1445c26b0), then
`CoolTime is remaining` (PC +0xdb0, 0x1445504e0 > 0).

0x1445c26b0(outgoingPC, incomingPC) returns "switching disabled" if any of:
- outgoing alive, +0x1ca8 == 0 and byte +0xf81 is 0 or 2;
- **0x14458a170(outgoing +0xdb8 status component, incoming)**: if the incoming PC's switch data (0x1445bb700 ->
  0x144550830) has +0x48 set (or none), true when the outgoing PC has any of `EMesmerizedType` {AIR 5, DOWN 3,
  STUN 2, HOLD 4} (0x1444e6bc0). **This is the airborne/downed/stunned block**; break (super armor break) and grab
  are not mesmerize types, which is why those worked;
- the outgoing action component is paused (0x144554900 -> PauseAction 0x1445547c0);
- outgoing +0x6c0 lookup type 3 whose state (0x14484f4a0) is not 6;
- the outgoing PC's owner differs from the incoming PC's.

0x1445c26b0 is also called by 0x1445bb9a0 (from 0x144f98ef0, the HUD's switch slot), so the HUD greys the icon
for the same reason. The mod hooks 0x14458a170 (only caller: 0x1445c26b0) and returns false while enabled.
Pattern: `40 53 48 83 EC 30 48 8B D9 48 8B CA E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 85 C0`.
