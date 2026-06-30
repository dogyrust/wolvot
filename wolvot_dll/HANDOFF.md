# Wolvot v4 DLL — Handoff Notes

This document is a complete handoff for an AI assistant or developer
continuing the conversion of the **Wolvot v4** Rocket League bot from
Python to an injectable C++ DLL.

---

## 1. Project Goal

Convert the Python `wolvot v4` RLGym/PPO bot into a Windows DLL that:

1. Is injected into `RocketLeague.exe` (UE3, 64-bit).
2. Reads live game state directly from RL's memory using **UE3
   reflection** (so offsets survive game updates).
3. Runs the neural-net policy (`wolvot_weights.bin`) on each tick.
4. Writes controller inputs back into RL.

The user wants a workflow where, after each RL update, they re-run a
single Python helper to refresh **two** RVAs (GNames, GObjects) and
everything else falls out via reflection.

---

## 2. Project Layout

```
wolvot_dll/
├── CMakeLists.txt              CMake build (VS 2019/2022, x64, /MD)
├── build.bat                   Convenience wrapper
├── RE_NOTES.md                 Original RE workflow notes
├── HANDOFF.md                  ← this file
├── tools/
│   └── find_offsets.py         Scans RocketLeague.exe for GNames/GObjects
│                               RVAs. Run once per RL update.
└── src/
    ├── dllmain.cpp             Entry point. DllMain spawns the bot thread.
    ├── logger.h/.cpp           Logger → file + OutputDebugString + console.
    ├── console.h/.cpp          AllocConsole window for live output.
    ├── diagnostics.h/.cpp      Startup dump of GObjects/GNames headers.
    ├── reflection.h/.cpp       UE3 reflection: find live objects by class
    │                           name; read Location/Velocity at known
    │                           offsets; comprehensive diff probe.
    ├── offsets.h               Per-build RVAs (GNames, GObjects).
    │                           USER updates this after each RL patch.
    ├── mem_util.h              safe_read<T>() + is_readable() using
    │                           VirtualQuery — prevents access violations.
    ├── pattern_scanner.h/.cpp  Module-scanning AOB helpers.
    ├── game_reader.h/.cpp      Legacy game-state reader (struct offsets;
    │                           idles because offsets_known_=false).
    ├── input_writer.h/.cpp     Finds input-processing function via AOB;
    │                           does NOT write inputs yet.
    ├── neural_net.h/.cpp       Loads wolvot_weights.bin (109→90 policy).
    ├── obs_builder.h/.cpp      Builds 109-float obs vector from GameState.
    ├── game_state.h            Struct mirroring RLGym observation inputs.
    └── math_util.h             Vec3 + minor math helpers.
```

The compiled DLL ends up in `build/bin/Release/wolvot.dll` (or
`build/Release/wolvot.dll`). Drop `wolvot_weights.bin` next to it
inside `F:\rocketleague\Binaries\Win64\` before injecting.

---

## 3. What Works Today

### DLL infrastructure
- Loads cleanly. No crashes. NOMINMAX defined so `std::max`/`min` work.
- `console.cpp` allocates a console window titled **"Wolvot DLL
  Console"** for live log output. Logs also go to
  `F:\rocketleague\Binaries\Win64\wolvot_log.txt` (or `%TEMP%` or
  `C:\`) and to `OutputDebugStringA`.
- Memory access is gated by `is_readable()` (VirtualQuery-based) and
  `safe_read<T>()`. Never reads raw pointers.

### Dynamic offset discovery
- `tools/find_offsets.py` opens the running RL process and finds:
  - **GNames RVA** ≈ `0x24170E8`  (varies per build)
  - **GObjects RVA** ≈ `0x2417130`
- The user pastes those two values into `src/offsets.h`. Everything
  else after that is computed from memory at runtime — no hard-coded
  pointers.

### UE3 reflection (working, in `reflection.cpp`)
- `reflection_init()` reads the GObjects and GNames `TArray<T>`
  headers (Data ptr + Count) from the RVAs above.
- `resolve_fname()` decodes any FName index → ANSI string via the
  `FNameEntry` UTF-16 stored at `+0x18`.
- `get_object_name()` and `get_class_name()` work on any UObject.
- `find_live_instance(const char* class_name)` scans GObjects from
  high index down, returning the most recent non-CDO object whose
  class name matches **and** whose Outer chain reaches a level node
  (so it's an in-world actor, not a default-property archetype).

### Confirmed UObject layout (`offsets.h`, current RL build)
```
+0x38   ObjectInternalInteger (int32 index back into GObjects)
+0x40   Outer  (UObject*)
+0x48   Name   (FName: int32 Index, int32 Number)
+0x50   Class  (UClass*)
+0x58   Archetype (UObject*)
```
**Note**: Outer and Class were originally swapped. The values above
are correct for the current build.

### Confirmed FNameEntry layout
```
+0x08   Index (int32)
+0x18   Name  (wchar_t[], UTF-16 LE, null-terminated)
```

### Confirmed AActor layout (in `reflection.h`)
```
+0x90   Location (FVector, 12 bytes)             ← CONFIRMED
+0xA8   DrawScale3D (FVector, observed = 1,1,1)
+0x1A8  Velocity (FVector, 12 bytes)             ← CANDIDATE, see §5
```

Both confirmed by scanning live `Ball_TA` and `Car_TA` instances:
- Ball Z ≈ 92.75 at rest, climbs when airborne. 
- Car Z ≈ 17 on ground, climbs in jumps.
- Velocity Z ≈ 0 while driving on ground; magnitudes 700–1400 while
  cruising; Z spikes during jumps.

### Live status loop (`log_live_status` in `reflection.cpp`)
Runs every 2 seconds, prints:
```
LIVE  ge=YES  ball=YES  car=YES  pc=YES
  CAR  pos=(...) vel=(...) spd=...
  BALL pos=(...) vel=(...) spd=...
  [probe_car_dynamics output, see §5]
```

### Diff probe (`probe_car_dynamics` in `reflection.cpp`)
Maintains a 2 KB snapshot of the live car. On each call diffs vs the
previous snapshot and logs only offsets whose new value looks like:
- **boost?**   — float in `[0, 100]`, changed by ≥ 0.1
- **angvel?**  — 3 consecutive floats, each `|v| ≤ 6.5`, ≥ 0.1 change
- **rot?**     — 3 consecutive int32s, each in `[-65536, 65535]`,
                 ≥ 100 change in at least one component
- **bool?**    — single byte that flipped between 0 and 1

Also prints two **guesses** every tick:
- `rot@+0x9C` as 3 int32s (standard UE3 FRotator position)
- `ang@+0x1B4` as FVector (immediately after Velocity)

These guesses are based on canonical UE3 layout and have not yet been
empirically confirmed.

---

## 4. What Does NOT Work Yet

### Reading
- **Rotation, angular velocity, boost amount, on-ground / has-flip /
  demolished bools** — offsets not pinned. `probe_car_dynamics` is
  the tool for this; the user is running the "discovery routine"
  (see §6) and pasting logs.
- **PlayerController → Pawn link** — currently `find_live_instance`
  returns whichever Car_TA was registered last, which may not be the
  user's car in a multi-car match. Need to follow PC.Pawn (offset
  unknown, traditionally around +0x430 in UE3 PlayerControllers).
- **PRI / team / boost pads / score / time** — all TODO.

### Acting
- `input_writer.cpp` locates a memory pattern that disassembles to
  the function which writes `ControllerState` floats (3× MOVSS).
  Address resolved successfully (e.g., `0x...170FED`). But the DLL
  **never writes** anything yet — that's the next big risk.
- Plan was: identify the `ControllerState*` argument, then write
  directly into that struct on each tick. Alternative if that fails:
  ViGEm virtual gamepad.

### Bot wiring
- `obs_builder.cpp` exists but is fed an all-zero `GameState`
  because `game_reader.cpp` early-outs (`offsets_known_=false`).
- The neural net runs but on zeros — output is garbage.
- Tick-skip = 8 (matches Python `wolvot v4`); decisions at ~15 Hz on
  the 120 Hz physics tick.

---

## 5. Open Verification Items

### Velocity at +0x1A8 (candidate)
Empirical evidence is strong but not yet stress-tested. To confirm,
the user should observe `spd` against in-game speed:

| Action | Expected `spd` |
|---|---|
| Sit still | 0 |
| Drive forward, no boost | ramps to ~1410 |
| Drive forward + boost | ramps to ~2300 |
| Reverse | ~700 |
| Jump straight up | vel.z spikes positive |

If all match → bake `+0x1A8` permanently.

### Rotation guess at +0x9C
Will be confirmed by the discovery routine. UE3 stores FRotator as
3× int32 with full turn = 65536. Standard UE3 layout places
Rotation immediately after Location (which we know is at +0x90), so
+0x9C is the canonical guess. Will appear in `rot?` diff hits when
the user turns or rolls.

### Angular velocity guess at +0x1B4
Right after Velocity. Standard pattern. Will show up under `angvel?`
when the user turns or air-rolls.

---

## 6. Discovery Routine (instructions given to user)

Inject, start a **1v1 match with one bot**, then perform each step
with ~2 s gap between (each step = one log tick):

```
1.  Sit completely still                — baseline
2.  Sit completely still again          — confirm baseline (zero hits)
3.  Boost while standing still          — finds boost amount (33→less)
4.  Drive forward straight              — confirms velocity
5.  Sharp left turn while driving       — yaw + angvel.z
6.  Jump straight up                    — on-ground bool + has-jump bool
7.  In air, pitch nose down             — pitch + angvel.y
8.  In air, barrel roll (air-roll)      — roll + angvel.x
9.  Drive through small boost pad       — boost amount going UP
10. Get demolished (optional)           — demolished bool
```

User pastes full console scrollback. The agent then reads:
- `rot?` hits → identifies FRotator offset
- `angvel?` hits → identifies angular-velocity offset
- `boost?` hits → identifies boost-amount offset
- `bool?` hits during jump → identifies on-ground / has-jump
- Two-bot match also reveals which Car_TA is "ours" by which one
  responds to the user's inputs

---

## 7. Workflow Per RL Update

When RL patches and offsets shift:

1. Launch RL, sit in main menu.
2. Open elevated PowerShell.
3. `python wolvot_dll\tools\find_offsets.py`
4. Copy the printed `RVA_GNAMES` and `RVA_GOBJECTS` into
   `src/offsets.h`. Set `OFFSETS_VALID = true`.
5. `build.bat` (or VS → Build All).
6. Place `wolvot.dll` + `wolvot_weights.bin` in
   `F:\rocketleague\Binaries\Win64\`.
7. Inject (manual injector, e.g. Xenos / Process Hacker).
8. Watch the **Wolvot DLL Console** window for live status.

If the AActor layout itself changed (rare), the `+0x90` / `+0x1A8`
offsets in `reflection.h` need re-verifying via `probe_car_dynamics`.

---

## 8. Key Files for the Next Assistant

Read these first, in order:

1. `src/reflection.h` — types and offsets.
2. `src/reflection.cpp` — `find_live_instance`, `log_live_status`,
   `probe_car_dynamics`.
3. `src/offsets.h` — current per-build RVAs.
4. `src/dllmain.cpp` — bot thread main loop.
5. `src/input_writer.cpp` — see how the input function was located.
6. `tools/find_offsets.py` — the AOB patterns that resolve the two
   globals.

---

## 9. Known Risks / Gotchas

- **Input injection is the cliff.** Reading is forgiving; writing
  with a wrong calling convention crashes RL. Recommend writing
  unit-test stubs that just log "would have written X" before
  hooking anything live.
- **Multi-car ambiguity.** Until `PC.Pawn` is wired, the DLL might
  read the opponent's car. Probe should be re-run in 1v1 to compare
  which Car_TA's boost reacts to user input.
- **Coordinate frame.** The bot was trained with RLGym's
  team-relative frame (orange mirrors Y). When wiring `ObsBuilder`,
  team color must be read from PRI and applied.
- **Tick skip.** RL physics is 120 Hz. Bot decisions every 8 ticks
  (15 Hz). `dllmain.cpp` already paces this; keep it.

---

## 10. Quick Status Snapshot

```
DLL stable           : YES
Console output       : YES
Reflection (read)    : ~80% (positions+velocity done; rot/angvel/
                              boost/bools pending)
Multi-car ID         : NO (TODO: PC.Pawn link)
Input injection      : NO (function located, never written to)
Observation builder  : EXISTS but fed zeros
Neural net           : LOADS and runs on zeros
End-to-end bot       : NOT YET
```

---

## 11. Last Conversation Context

The user is mid-way through running the discovery routine described
in §6. The next message they send is expected to be a full console
log containing the routine's `probe_car_dynamics` output. The
correct next action is to parse that log and identify the four
remaining offset categories.

After offsets are pinned, the next major task is **identifying which
Car_TA is the user's**. Easiest path: read `PlayerController_TA`,
follow its `Pawn`/`AcknowledgedPawn` field (offset TBD), use that
pointer instead of `find_live_instance("Car_TA")`.
