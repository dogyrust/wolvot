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
+0x9C   Rotation (FRotator, int32 pitch/yaw/roll) ← CONFIRMED
+0xA8   DrawScale3D (FVector, observed = 1,1,1)
+0x1A8  Velocity (FVector, 12 bytes)             ← CONFIRMED
+0x1C0  AngularVelocity (FVector, rad/s)         ← CONFIRMED
```

Confirmed by scanning live `Ball_TA` and `Car_TA` instances and by
the discovery-routine probe log:
- Ball Z ≈ 92.75 at rest, climbs when airborne. 
- Car Z ≈ 17 on ground, climbs in jumps.
- Velocity Z ≈ 0 while driving on ground; magnitudes 700–1400 while
  cruising (spd hit 1410.0 parked-to-cruise), Z spikes during jumps.
- Rotation: `yaw` swept the full int32 range as the car turned;
  `pitch ≈ -100`, `roll ≈ 0` while flat on the ground. FRotator
  units are 65536 per turn (use `UROT_TO_RAD` to convert).
- AngularVelocity: during a flat sharp left turn it read (0, 0, ~2.5)
  = pure yaw spin; distributed across all three axes during an
  air-roll. The old +0x1B4 guess was wrong (always read 0,0,0).

Read these via `read_actor_location/velocity/angular_velocity` and
`read_actor_rotation` in `reflection.cpp`.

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

Also prints the two **now-confirmed** dynamics every tick so they can
be sanity-checked against motion:
- `rot@+0x9C` as 3 int32s (FRotator pitch/yaw/roll)
- `ang@+0x1C0` as FVector (angular velocity, rad/s)

---

## 4. What Does NOT Work Yet

### Reading
- **Rotation (+0x9C) and angular velocity (+0x1C0)** — DONE, pinned
  from the discovery-routine log (see §3).
- **Boost amount, on-ground / has-flip / demolished bools** — still
  not pinned, and `probe_car_dynamics`'s inline byte-diff is the
  wrong tool for them. The discovery log showed every [0,100] "boost?"
  hit was either an angular-velocity float leaking through the filter
  or a monotonically-increasing counter (e.g. +0x140 only ever rose,
  never fell when boosting). That matches `RE_NOTES.md` §3: boost
  amount lives inside a separate `UCarComponent_Boost_TA` reached via
  a pointer on the car — it is NOT an inline `Car_TA` field, so the
  fixed-offset probe can never find it. The bool flags (jumped /
  on-ground / demolished) likewise did not produce a consistent
  inline byte across the jump steps. Next approach for both: follow
  the car's boost-component pointer (via reflection by property name)
  rather than scanning raw bytes.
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

### Velocity at +0x1A8 — CONFIRMED
The discovery log showed `spd` tracking in-game speed (0 parked,
~1410 cruising). Baked permanently.

### Rotation at +0x9C — CONFIRMED
FRotator, 3× int32, full turn = 65536. `yaw` swept the full range as
the car turned; `pitch`/`roll` stayed near 0 while flat. Baked into
`ACTOR_OFF_ROTATION`.

### Angular velocity at +0x1C0 — CONFIRMED
NOT the old +0x1B4 guess (that read 0,0,0). The real FVector is at
+0x1C0: a flat sharp left turn produced (0, 0, ~2.5) and an air-roll
spread the magnitude across all three axes. Baked into
`ACTOR_OFF_ANGVEL`.

### Still open: boost amount + bool flags
Not inline on `Car_TA` — see §4. Pursue via the boost-component
pointer / reflection, not the byte probe.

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
Reflection (read)    : ~90% (position, rotation, velocity, angular
                              velocity all confirmed; boost + bool
                              flags pending, need component pointer)
Multi-car ID         : NO (TODO: PC.Pawn link)
Input injection      : NO (function located, never written to)
Observation builder  : EXISTS but fed zeros
Neural net           : LOADS and runs on zeros
End-to-end bot       : NOT YET
```

---

## 11. Last Conversation Context

The discovery-routine log has been parsed. **Rotation (+0x9C) and
angular velocity (+0x1C0) are now pinned and confirmed** alongside
the previously-known location (+0x90) and velocity (+0x1A8). Boost
amount and the bool flags were shown to NOT be inline `Car_TA`
fields (see §4) — they require chasing the boost-component pointer.

Remaining work, roughly in order:
1. **Boost + bool flags** via the car's component pointer / reflection
   by property name (not the inline byte probe).
2. **Identify which Car_TA is the user's** — read
   `PlayerController_TA`, follow its `Pawn`/`AcknowledgedPawn` field
   (offset TBD), use that pointer instead of
   `find_live_instance("Car_TA")`.
3. **Wire `game_reader` / `obs_builder`** to feed the real GameState
   into the net instead of zeros.
4. **Input injection** (the cliff): the write function is located at
   the `PAT_PROCESS_INPUT` AOB but nothing is written yet.
