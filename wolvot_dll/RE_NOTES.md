# Wolvot DLL — Reverse Engineering Notes

The DLL is fully built and the neural net, observation builder, and action
table all work standalone. The **only missing piece** is the bridge to
Rocket League's in-process memory: AOB signatures for global pointers
and struct field offsets. Until those are filled in for *your* RL build,
the DLL will load, idle, and log diagnostics — it will NOT crash the
game (verified by the `offsets_known_` guard in `game_reader.cpp`).

This document describes how to find each missing value.

> **Why this is hard:** Rocket League is updated frequently. Every patch
> can shift struct layouts or rebase global pointers. The values below
> are valid only for one build at a time. Treat this as ongoing work.

---

## Required tools

- **Cheat Engine 7.x** — pointer scanning, float searches.
- **x64dbg** — runtime debugger, AOB scanner, RIP-relative resolution.
- **ReClass.NET** — interactive struct mapping.
- **BakkesMod SDK headers** (`bakkesmodsdk` on GitHub) — gives canonical
  field *names and order* (not absolute offsets, since BakkesMod uses
  internal getters, but the order is a strong hint).
- Optional: **IDA Free** for static disassembly.

---

## What needs to be found

All of the following live in `wolvot_dll/src/game_reader.cpp` and
`game_reader.h`.

### 1. Global pointers (AOB signatures)

In `game_reader.cpp` top of file:

| Name | What it is | Used for |
|---|---|---|
| `PAT_GOBJECTS` | UE3 global `GObjects` (`TArray<UObject*>`) | Iterating every UObject to find any actor by class name |
| `PAT_GNAMES` | UE3 global `GNames` (`TArray<FNameEntry*>`) | Resolving `FName` indices to class-name strings |
| `PAT_GENGINE` | `UEngine*` global | Finding the local `PlayerController` |
| `PAT_GAME_EVENT` | A read/write of the `AGameEvent_Soccar_TA*` global | Root of all game state |

#### How to find them

Use x64dbg's `Find pattern` feature, but more reliably scan for
*string references* unique to each global:

- `GObjects`: look for code that touches `GObjects`. A reliable approach
  is to search for the `"FUObjectArray::"` string in `.rdata`, find its
  xref, and walk back to the LEA that loads `GObjects`.
- `GNames`: search for string `"NAME_None"` or `"ByteProperty"`, xref,
  walk back to the LEA loading `GNames`.
- `GEngine`: search string `"engine-objects"` or `"FViewport"`, xref to
  a `mov rax, [rip+disp]` near the function prologue.
- `AGameEvent_Soccar_TA`: search for the literal string
  `"GameEvent_Soccar_TA"` in `.rdata`, xref it. Near the xref there will
  be a `mov [rip+disp], rax` storing the current game event into a
  static — that disp is the global.

Replace the `PAT_*` constants with patterns of around 12–16 bytes that
include enough fixed opcodes around the `mov [rip+disp], rax` or
`lea rax, [rip+disp]` instruction. Use `??` for register-encoded bytes
and the 4 disp bytes.

### 2. AActor / RootComponent offsets

In UE3, position/rotation/velocity live on `URB_BodyInstance` attached
via the actor's `RootComponent`. Set in `ActorOffsets`:

| Field | Type | Meaning |
|---|---|---|
| `root_component` | `USceneComponent*` | First field to chase from any actor |
| `location` | `FVector` (12B) | World position; inside the component |
| `rotation` | `FRotator` (int32×3, units of 65536 per turn) | World rotation |
| `velocity` | `FVector` | Linear velocity (on the RB body) |
| `angular_velocity` | `FVector` | Angular velocity |

#### How to find them

1. Spawn a freeplay match. Pause.
2. In Cheat Engine, search for the ball's Z coordinate as a float
   (read it from a BakkesMod overlay, or freeze the game and read from
   any tool). Wiggle the ball, narrow the search.
3. The matching address is inside the RB state of the ball's
   `RootComponent`. Use "Find what accesses this address" — the
   instruction will be `movss xmm?, [rcx+OFFSET]`. That offset is
   `velocity` or `location`, depending on context.
4. Walk back: from the component pointer, find the actor pointer with
   "Find pointers to this address". The offset from actor → component
   is `root_component`.
5. Repeat for each field; once `location` is known the others are
   typically adjacent (`location`, then `location+12` = rotation, etc.,
   though there can be padding).

### 3. ACar_TA offsets

In `CarOffsets`:

| Field | Meaning |
|---|---|
| `boost_component` | `UCarComponent_Boost_TA*` |
| `boost_amount` | `float CurrentBoost` (0..1 or 0..100, check) inside the boost component |
| `jumped` | `bool bJumped` |
| `double_jumped` | `bool bDoubleJumped` |
| `on_ground` | `bool bOnGround` (a wheel-contact bool) |
| `demolished` | `bool bDemolished` |
| `team_index` | `int32_t TeamIndex` (or chase `PRI->TeamIndex`) |

CE recipe: freeze with full boost (100), then half (50). Search for the
float that follows. The found address is inside the
`UCarComponent_Boost_TA`. Find pointer chain back to the car. The
offset car → boost component is `boost_component`.

For the booleans, look for `bJumped` etc. via mid-air jump action and
binary diff (search "Changed value" then "Unchanged"). They are 1-byte
bitfield flags in UE3.

### 4. AGameEvent_Soccar_TA offsets

In `GameEventOffsets`:

| Field | Meaning |
|---|---|
| `cars_array` | `TArray<ACar_TA*>` — `{void* Data; int32 Count; int32 Max;}` (16B) |
| `ball` | `ABall_TA*` |
| `boost_pads_array` | `TArray<AVehiclePickup_Boost_TA*>` |
| `game_active` | `bool bGameActive` |
| `match_ended` | `bool bMatchEnded` |
| `blue_score`, `orange_score` | `int32_t` |

CE recipe for `cars_array`: from the game event pointer (already
known once `PAT_GAME_EVENT` is resolved), scan +0..+0x1000 in steps
of 8 for a value that looks like a heap pointer immediately followed
by `Count==num_players_in_match`. That's your TArray.

For `ball`: scan +0..+0x1000 in steps of 8 for a pointer whose
`RootComponent` field (already known) leads to coordinates matching
the live ball position. Confirm by moving the ball.

For `blue_score`/`orange_score`: score a goal, CE "increased value"
search for 4-byte int filtered to addresses inside the game event
object. Trivial.

### 5. Boost pad offsets

In `BoostPadOffsets`: `is_active` (bool) and `timer` (float). Find a
pad object via the `boost_pads_array`; pick up the pad and observe
which byte flips and which float counts down ~10s for big pads.

### 6. InputWriter target

`input_writer.cpp` needs to find the per-frame `FCarInput`-equivalent
struct that the game reads to apply controls. Two viable approaches:

- **Hook approach (recommended):** intercept `APlayerController::PlayerTick`
  or `ProcessEvent` for the controller and inject an `FCarInput` after
  the game computes its own (zero) input. Use MinHook or PolyHook.
- **Direct write approach (fragile):** find the static `FCarInput`
  buffer the bot's controller writes into each tick. CE: drive forward
  with throttle=1.0, then 0.5, search for that float on the car. The
  containing struct is `FCarInput` — fill in `offsets_.throttle` etc.

---

## How to feed results back

When you've located each value, do not write code yet — paste them
into a single block like:

```
PAT_GOBJECTS = "48 8B 05 ?? ?? ?? ?? 48 8B 0C C8 48 8D 04 D1"
PAT_GNAMES   = "..."
PAT_GENGINE  = "..."
PAT_GAME_EVENT = "..."

actor_off_.root_component   = 0x???
actor_off_.location         = 0x???
actor_off_.rotation         = 0x???
actor_off_.velocity         = 0x???
actor_off_.angular_velocity = 0x???

car_off_.boost_component    = 0x???
car_off_.boost_amount       = 0x???
car_off_.jumped             = 0x???
car_off_.double_jumped      = 0x???
car_off_.on_ground          = 0x???
car_off_.demolished         = 0x???
car_off_.team_index         = 0x???

event_off_.cars_array       = 0x???
event_off_.ball             = 0x???
event_off_.boost_pads_array = 0x???
event_off_.game_active      = 0x???
event_off_.match_ended      = 0x???
event_off_.blue_score       = 0x???
event_off_.orange_score     = 0x???

pad_off_.is_active          = 0x???
pad_off_.timer              = 0x???
```

I'll wire them into `find_offsets()`, flip `offsets_known_ = true`,
and we'll iterate from there.

---

## Why I strongly recommend BakkesMod instead

This RE pass is days of work and **breaks on every Rocket League
update**, because Psyonix shifts struct layouts. The BakkesMod SDK
gives you a stable abstraction — `CarWrapper.GetLocation()`,
`BallWrapper.GetVelocity()`, etc. — that survives most patches.

If you reach a point where this is more pain than it's worth, say the
word and I'll port the inference core (`neural_net.*`, `obs_builder.*`,
`action_table.*`, weight loader) into a BakkesMod plugin skeleton.
That ports cleanly because none of those files touch RL memory —
they only consume a `GameState` struct that we'd populate from the SDK
instead.
