#pragma once
// ============================================================
// reflection.h — UE3 reflection over the running RL process.
//
// Given GNames + GObjects (from offsets.h), we can:
//   * resolve any FName index to its string
//   * read any UObject's Name and Class
//   * find live instances by class name (e.g. "Ball_TA")
//
// Field offsets below are confirmed from the diagnostic dump on
// this RL build (UTF-16 names; UObject layout +0x40 Outer,
// +0x48 Name, +0x50 Class, +0x58 Archetype).
// ============================================================

#include <cstdint>
#include <cstddef>

namespace wolvot {

// UObject layout for current RL build. Canonical UE3:
//   +0x40 Outer, +0x48 Name (FName), +0x50 Class, +0x58 ObjectArchetype.
constexpr int UOBJ_OFF_INDEX     = 0x38; // int32 ObjectInternalInteger
constexpr int UOBJ_OFF_OUTER     = 0x40; // UObject*
constexpr int UOBJ_OFF_NAME      = 0x48; // FName: int32 Index, int32 Number
constexpr int UOBJ_OFF_CLASS     = 0x50; // UClass*
constexpr int UOBJ_OFF_ARCHETYPE = 0x58; // UObject*

// FNameEntry layout for current RL build.
constexpr int FNE_OFF_INDEX = 0x08;  // int32
constexpr int FNE_OFF_NAME  = 0x18;  // wchar_t[] UTF-16 LE, null-terminated

// AActor field offsets for current RL build.
// Confirmed empirically by scanning the live Ball_TA and Car_TA
// objects — both show their world position as a 12-byte FVector at
// +0x90 (X, Y, Z).
constexpr int ACTOR_OFF_LOCATION = 0x90;  // FVector world position
constexpr int ACTOR_OFF_ROTATION = 0x9C;  // FRotator (int32 pitch,yaw,roll)
constexpr int ACTOR_OFF_VELOCITY = 0x1A8; // FVector linear velocity
constexpr int ACTOR_OFF_ANGVEL   = 0x1C0; // FVector angular velocity (rad/s)

// FRotator stores each axis as an int32 with 65536 units per full
// turn. Multiply by this to convert to radians.
constexpr float UROT_TO_RAD = 3.14159265358979323846f / 32768.f;

// Vec3 is declared in math_util.h. Don't include the whole header
// just for the type; forward-declare it instead.
struct Vec3;
// Read the live world position of any AActor-derived object.
Vec3 read_actor_location(uintptr_t actor);
// Read the live linear velocity of any AActor-derived object.
Vec3 read_actor_velocity(uintptr_t actor);
// Read the live angular velocity (rad/s) of any AActor-derived object.
Vec3 read_actor_angular_velocity(uintptr_t actor);
// Read the live rotation as Euler angles in radians. Any out-pointer
// may be null. Writes 0 on unreadable memory.
void read_actor_rotation(uintptr_t actor, float* pitch, float* yaw, float* roll);

// One-shot comprehensive diff probe for a Car_TA actor. Maintains an
// internal baseline snapshot and on each call logs every byte/float
// that has changed since the last call AND looks like one of the
// targets we're still hunting for (rotation, angular velocity, boost,
// bool flags). Skips the offsets we've already confirmed.
void probe_car_dynamics(uintptr_t car);

// Cache GObjects/GNames headers. Returns true on plausible values.
bool reflection_init();

// Resolve an FName index to an ANSI string. Writes "" on failure.
void resolve_fname(int32_t fname_index, char* out_buf, size_t out_size);

// Read a UObject's own name (its instance name, e.g. "TheBall").
void get_object_name(uintptr_t obj, char* out_buf, size_t out_size);

// Read a UObject's class name (e.g. "Ball_TA").
void get_class_name(uintptr_t obj, char* out_buf, size_t out_size);

// Walk GObjects logging up to `max_log` instances whose class name
// matches the substring. Returns the total number of matches.
int log_objects_by_class(const char* class_substr, int max_log = 4);

// One-shot probe: confirm reflection works and locate the well-known
// game classes (GameEvent_Soccar_TA, Ball_TA, Car_TA, ...).
void reflection_probe();

// Last object whose class name matches exactly, or 0 if none.
uintptr_t find_first_object_by_class(const char* class_name_exact);

// Find the single live in-level instance of a class. We define
// "live" as: class matches exactly, name is NOT a "Default__"-CDO,
// and the Outer chain eventually reaches a node named "PersistentLevel"
// (or matches a known level-ish name). Returns 0 if none found.
uintptr_t find_live_instance(const char* class_name_exact);

// Log a one-line status of the key gameplay classes (GameEvent, Ball,
// Car, PlayerController). Designed to be called repeatedly from the
// main bot loop so the user can see when objects spawn.
void log_live_status();

// Scan high-index objects, find those whose Outer chain reaches a
// loaded level, group by class name, and log the top `top_n` classes
// by count. Used to discover the actual class name of the player's
// vehicle (which is NOT literally Car_TA in modern RL builds).
void enumerate_live_classes(int top_n = 40);

// Scan `obj`'s first 0x600 bytes for triples (x,y,z) that plausibly
// look like an RL field position. Logs each candidate offset. Use
// this with a moving ball/car to identify the live Location offset.
void log_position_candidates(uintptr_t obj, const char* label);

} // namespace wolvot
