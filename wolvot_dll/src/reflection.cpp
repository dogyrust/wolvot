#include "reflection.h"
#include "offsets.h"
#include "mem_util.h"
#include "logger.h"
#include "math_util.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <cctype>
#include <cmath>

namespace wolvot {

Vec3 read_actor_location(uintptr_t actor) {
    Vec3 v = {0.f, 0.f, 0.f};
    if (!actor) return v;
    if (!is_readable(actor + ACTOR_OFF_LOCATION, 12)) return v;
    v.x = safe_read<float>(actor + ACTOR_OFF_LOCATION + 0, 0.f);
    v.y = safe_read<float>(actor + ACTOR_OFF_LOCATION + 4, 0.f);
    v.z = safe_read<float>(actor + ACTOR_OFF_LOCATION + 8, 0.f);
    return v;
}

Vec3 read_actor_velocity(uintptr_t actor) {
    Vec3 v = {0.f, 0.f, 0.f};
    if (!actor) return v;
    if (!is_readable(actor + ACTOR_OFF_VELOCITY, 12)) return v;
    v.x = safe_read<float>(actor + ACTOR_OFF_VELOCITY + 0, 0.f);
    v.y = safe_read<float>(actor + ACTOR_OFF_VELOCITY + 4, 0.f);
    v.z = safe_read<float>(actor + ACTOR_OFF_VELOCITY + 8, 0.f);
    return v;
}

Vec3 read_actor_angular_velocity(uintptr_t actor) {
    Vec3 v = {0.f, 0.f, 0.f};
    if (!actor) return v;
    if (!is_readable(actor + ACTOR_OFF_ANGVEL, 12)) return v;
    v.x = safe_read<float>(actor + ACTOR_OFF_ANGVEL + 0, 0.f);
    v.y = safe_read<float>(actor + ACTOR_OFF_ANGVEL + 4, 0.f);
    v.z = safe_read<float>(actor + ACTOR_OFF_ANGVEL + 8, 0.f);
    return v;
}

void read_actor_rotation(uintptr_t actor, float* pitch, float* yaw, float* roll) {
    if (pitch) *pitch = 0.f;
    if (yaw)   *yaw   = 0.f;
    if (roll)  *roll  = 0.f;
    if (!actor) return;
    if (!is_readable(actor + ACTOR_OFF_ROTATION, 12)) return;
    const int32_t p = safe_read<int32_t>(actor + ACTOR_OFF_ROTATION + 0, 0);
    const int32_t y = safe_read<int32_t>(actor + ACTOR_OFF_ROTATION + 4, 0);
    const int32_t r = safe_read<int32_t>(actor + ACTOR_OFF_ROTATION + 8, 0);
    if (pitch) *pitch = (float)p * UROT_TO_RAD;
    if (yaw)   *yaw   = (float)y * UROT_TO_RAD;
    if (roll)  *roll  = (float)r * UROT_TO_RAD;
}

// ---- Comprehensive Car_TA diff probe ----
//
// We snapshot the first PROBE_SIZE bytes of the car each call. On
// subsequent calls we diff against the previous snapshot and log
// only those changes that look like one of the remaining targets:
//   - Rotation: three consecutive int32s in [-65536, 65535] at the
//     same offset, plausibly clustered near +0x9C (right after
//     Location)
//   - Angular velocity: FVector with |x|,|y|,|z| <= 6.5
//   - Boost amount: single float in [0, 100]
//   - Bool flags: single byte that flips between 0 and 1
//
// Offsets we already know (Location at +0x90, Velocity at +0x1A8) are
// skipped to keep the output focused.
static constexpr int PROBE_SIZE = 0x800; // 2 KB

static bool        s_probe_have_baseline = false;
static uintptr_t   s_probe_baseline_for  = 0; // car ptr the baseline belongs to
static unsigned char s_probe_baseline[PROBE_SIZE];

static bool offset_is_known(int off) {
    if (off >= ACTOR_OFF_LOCATION && off < ACTOR_OFF_LOCATION + 12) return true;
    if (off >= ACTOR_OFF_ROTATION && off < ACTOR_OFF_ROTATION + 12) return true;
    if (off >= ACTOR_OFF_VELOCITY && off < ACTOR_OFF_VELOCITY + 12) return true;
    if (off >= ACTOR_OFF_ANGVEL   && off < ACTOR_OFF_ANGVEL   + 12) return true;
    return false;
}

void probe_car_dynamics(uintptr_t car) {
    if (!car) return;
    if (!is_readable(car, PROBE_SIZE)) return;

    // If the car pointer changed (e.g., new match, new actor), reset
    // the baseline. Otherwise the diff would be against stale data.
    if (s_probe_baseline_for != car) {
        s_probe_have_baseline = false;
        s_probe_baseline_for  = car;
    }

    // Take a fresh snapshot.
    unsigned char curr[PROBE_SIZE];
    std::memcpy(curr, (const void*)car, PROBE_SIZE);

    // First call after attaching: just store the baseline.
    if (!s_probe_have_baseline) {
        std::memcpy(s_probe_baseline, curr, PROBE_SIZE);
        s_probe_have_baseline = true;
        LOG("  probe: baseline captured (%d bytes) — perform maneuvers now", PROBE_SIZE);
        return;
    }

    // First pass: print the confirmed rotation + angular velocity so
    // the user can sanity-check them against in-game motion even when
    // no other bytes changed.
    {
        // Rotation: FRotator int32 triple at ACTOR_OFF_ROTATION.
        const int p = safe_read<int32_t>(car + ACTOR_OFF_ROTATION + 0, 0);
        const int y = safe_read<int32_t>(car + ACTOR_OFF_ROTATION + 4, 0);
        const int r = safe_read<int32_t>(car + ACTOR_OFF_ROTATION + 8, 0);
        LOG("  rot@+0x%02X  pitch=%6d yaw=%6d roll=%6d", ACTOR_OFF_ROTATION, p, y, r);
    }
    {
        // Angular velocity: FVector at ACTOR_OFF_ANGVEL (rad/s).
        const Vec3 a = read_actor_angular_velocity(car);
        LOG("  ang@+0x%02X (%6.2f,%6.2f,%6.2f)", ACTOR_OFF_ANGVEL, a.x, a.y, a.z);
    }

    // ---- Diff scan ----
    int boost_hits = 0, angvel_hits = 0, rot_hits = 0, bool_hits = 0;
    const int kMaxPerCat = 8;

    // Boost-amount candidates: 4-byte float, [0, 100], changed by at
    // least 0.1 since baseline.
    for (int off = 0x40; off + 4 <= PROBE_SIZE; off += 4) {
        if (offset_is_known(off)) continue;
        if (std::memcmp(curr + off, s_probe_baseline + off, 4) == 0) continue;

        float fold, fnew;
        std::memcpy(&fold, s_probe_baseline + off, 4);
        std::memcpy(&fnew, curr            + off, 4);
        if (!(fold == fold) || !(fnew == fnew)) continue; // NaN
        if (fold < 0.f || fold > 100.f) continue;
        if (fnew < 0.f || fnew > 100.f) continue;
        if (std::fabs(fnew - fold) < 0.1f) continue;
        // Exclude single 1.0 -> 1.0 wobble (DrawScale floats etc.)
        if (boost_hits < kMaxPerCat) {
            LOG("  boost?  +0x%03X  %6.2f -> %6.2f", off, fold, fnew);
        }
        ++boost_hits;
    }

    // Angular-velocity candidates: 3 consecutive floats, all
    // |val| <= 6.5, NOT (0,0,0), changed by >= 0.1 in at least one
    // component.
    for (int off = 0x40; off + 12 <= PROBE_SIZE; off += 4) {
        if (offset_is_known(off)) continue;
        if (std::memcmp(curr + off, s_probe_baseline + off, 12) == 0) continue;

        float ox, oy, oz, nx, ny, nz;
        std::memcpy(&ox, s_probe_baseline + off + 0, 4);
        std::memcpy(&oy, s_probe_baseline + off + 4, 4);
        std::memcpy(&oz, s_probe_baseline + off + 8, 4);
        std::memcpy(&nx, curr            + off + 0, 4);
        std::memcpy(&ny, curr            + off + 4, 4);
        std::memcpy(&nz, curr            + off + 8, 4);
        if (!(nx == nx) || !(ny == ny) || !(nz == nz)) continue;
        if (std::fabs(nx) > 6.5f || std::fabs(ny) > 6.5f || std::fabs(nz) > 6.5f) continue;
        if (std::fabs(nx) + std::fabs(ny) + std::fabs(nz) < 0.05f) continue;
        const float dmax = std::fmax(std::fmax(std::fabs(nx-ox), std::fabs(ny-oy)), std::fabs(nz-oz));
        if (dmax < 0.1f) continue;
        if (angvel_hits < kMaxPerCat) {
            LOG("  angvel? +0x%03X  (%5.2f,%5.2f,%5.2f) -> (%5.2f,%5.2f,%5.2f)",
                off, ox, oy, oz, nx, ny, nz);
        }
        ++angvel_hits;
    }

    // Rotation candidates: 3 consecutive int32s, each in
    // [-65536, 65535], at least one component changed by >= 100.
    for (int off = 0x40; off + 12 <= PROBE_SIZE; off += 4) {
        if (offset_is_known(off)) continue;
        if (std::memcmp(curr + off, s_probe_baseline + off, 12) == 0) continue;
        int32_t ox, oy, oz, nx, ny, nz;
        std::memcpy(&ox, s_probe_baseline + off + 0, 4);
        std::memcpy(&oy, s_probe_baseline + off + 4, 4);
        std::memcpy(&oz, s_probe_baseline + off + 8, 4);
        std::memcpy(&nx, curr            + off + 0, 4);
        std::memcpy(&ny, curr            + off + 4, 4);
        std::memcpy(&nz, curr            + off + 8, 4);
        // FRotator range
        auto in_rot_range = [](int32_t v){ return v >= -65536 && v <= 65535; };
        if (!in_rot_range(ox) || !in_rot_range(oy) || !in_rot_range(oz)) continue;
        if (!in_rot_range(nx) || !in_rot_range(ny) || !in_rot_range(nz)) continue;
        const int dmax = (int)std::fmax(std::fmax(std::fabs((float)(nx-ox)), std::fabs((float)(ny-oy))), std::fabs((float)(nz-oz)));
        if (dmax < 100) continue;
        // Exclude triples where any component looks like a float
        // (i.e. obviously not an integer rotation).
        if (rot_hits < kMaxPerCat) {
            LOG("  rot?    +0x%03X  (%6d,%6d,%6d) -> (%6d,%6d,%6d)",
                off, ox, oy, oz, nx, ny, nz);
        }
        ++rot_hits;
    }

    // Bool-flag candidates: single byte that changed AND both old and
    // new values are 0 or 1.
    for (int off = 0x40; off < PROBE_SIZE; ++off) {
        const unsigned char ob = s_probe_baseline[off];
        const unsigned char nb = curr[off];
        if (ob == nb) continue;
        if (ob > 1 || nb > 1) continue;
        if (bool_hits < kMaxPerCat) {
            LOG("  bool?   +0x%03X  %u -> %u", off, ob, nb);
        }
        ++bool_hits;
    }

    if (boost_hits || angvel_hits || rot_hits || bool_hits) {
        LOG("  probe totals: boost=%d angvel=%d rot=%d bool=%d",
            boost_hits, angvel_hits, rot_hits, bool_hits);
    }

    // Adopt the new snapshot as the next baseline so each call
    // diffs against the most recent state. That way the user can
    // do a sequence of distinct actions (drive, jump, boost,
    // turn) and each call's output reflects that segment only.
    std::memcpy(s_probe_baseline, curr, PROBE_SIZE);
}

// ---- Cached globals ----
static uintptr_t g_module_base  = 0;
static uintptr_t g_gobj_data    = 0;
static int32_t   g_gobj_count   = 0;
static uintptr_t g_gnames_data  = 0;
static int32_t   g_gnames_count = 0;

bool reflection_init() {
    g_module_base = (uintptr_t)GetModuleHandleA(nullptr);

    const uintptr_t gnames_addr   = g_module_base + RVA_GNAMES;
    const uintptr_t gobjects_addr = g_module_base + RVA_GOBJECTS;

    g_gobj_data    = safe_read<uintptr_t>(gobjects_addr + 0, 0);
    g_gobj_count   = safe_read<int32_t>  (gobjects_addr + 8, 0);
    g_gnames_data  = safe_read<uintptr_t>(gnames_addr   + 0, 0);
    g_gnames_count = safe_read<int32_t>  (gnames_addr   + 8, 0);

    LOG("reflection_init: GObjects %d entries, GNames %d entries",
        g_gobj_count, g_gnames_count);

    if (!g_gobj_data || !g_gnames_data) return false;
    if (g_gobj_count   <= 0 || g_gobj_count   > 5'000'000) return false;
    if (g_gnames_count <= 0 || g_gnames_count > 5'000'000) return false;
    return true;
}

void resolve_fname(int32_t idx, char* out, size_t out_size) {
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (idx < 0 || idx >= g_gnames_count) return;
    if (g_gnames_data == 0) return;

    const uintptr_t entry_slot = g_gnames_data + (size_t)idx * sizeof(uintptr_t);
    const uintptr_t entry = safe_read<uintptr_t>(entry_slot, 0);
    if (!entry) return;

    // Name field is UTF-16 LE, starts at FNE_OFF_NAME.
    const uintptr_t name_addr = entry + FNE_OFF_NAME;
    size_t i = 0;
    const size_t cap = out_size - 1;
    while (i < cap) {
        uint16_t wc = safe_read<uint16_t>(name_addr + i * 2, 0);
        if (wc == 0) break;
        // Strip non-ASCII; UE3 class/field names are pure ASCII.
        out[i] = (wc >= 0x20 && wc < 0x7F) ? (char)wc : '?';
        ++i;
    }
    out[i] = '\0';
}

void get_object_name(uintptr_t obj, char* out, size_t out_size) {
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!obj) return;
    if (!is_readable(obj + UOBJ_OFF_NAME, sizeof(int32_t))) return;
    int32_t fidx = safe_read<int32_t>(obj + UOBJ_OFF_NAME, -1);
    resolve_fname(fidx, out, out_size);
}

void get_class_name(uintptr_t obj, char* out, size_t out_size) {
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!obj) return;
    if (!is_readable(obj + UOBJ_OFF_CLASS, sizeof(uintptr_t))) return;
    uintptr_t cls = safe_read<uintptr_t>(obj + UOBJ_OFF_CLASS, 0);
    if (!cls) return;
    get_object_name(cls, out, out_size);
}

int log_objects_by_class(const char* class_name_exact, int max_log) {
    if (!class_name_exact || g_gobj_data == 0 || max_log <= 0) return 0;

    // Track the LAST `max_log` matches in a small ring buffer. The
    // last-created objects are the actual gameplay instances; early
    // entries are UProperty function parameters of the same type.
    struct Match { int idx; uintptr_t obj; };
    Match ring[16];
    if (max_log > 16) max_log = 16;
    int ring_count = 0;
    int ring_head  = 0;

    int total = 0;
    char cls_name[128];

    for (int i = 0; i < g_gobj_count; ++i) {
        const uintptr_t slot = g_gobj_data + (size_t)i * sizeof(uintptr_t);
        const uintptr_t obj  = safe_read<uintptr_t>(slot, 0);
        if (!obj) continue;

        get_class_name(obj, cls_name, sizeof(cls_name));
        if (cls_name[0] == '\0') continue;
        if (std::strcmp(cls_name, class_name_exact) != 0) continue;

        ++total;
        ring[ring_head] = { i, obj };
        ring_head = (ring_head + 1) % max_log;
        if (ring_count < max_log) ++ring_count;
    }

    // Print ring oldest-first.
    int start = (ring_head - ring_count + max_log) % max_log;
    char obj_name[128];
    char outer_name[128];
    for (int k = 0; k < ring_count; ++k) {
        const Match& m = ring[(start + k) % max_log];
        get_object_name(m.obj, obj_name, sizeof(obj_name));
        // Resolve Outer name for context (helps tell CDOs apart from
        // live gameplay instances).
        outer_name[0] = '\0';
        uintptr_t outer = safe_read<uintptr_t>(m.obj + UOBJ_OFF_OUTER, 0);
        if (outer) get_object_name(outer, outer_name, sizeof(outer_name));
        LOG("  [%d] %s '%s'  outer='%s'  obj=0x%p",
            m.idx, class_name_exact, obj_name, outer_name, (void*)m.obj);
    }
    LOG("  '%s': %d total instance(s) in GObjects (showing last %d)",
        class_name_exact, total, ring_count);
    return total;
}

uintptr_t find_first_object_by_class(const char* class_name_exact) {
    // Returns the LAST (highest-index) exact match — typically the
    // live gameplay instance rather than a property/function template.
    if (!class_name_exact || g_gobj_data == 0) return 0;
    char cls_name[128];
    uintptr_t best = 0;
    for (int i = 0; i < g_gobj_count; ++i) {
        const uintptr_t slot = g_gobj_data + (size_t)i * sizeof(uintptr_t);
        const uintptr_t obj  = safe_read<uintptr_t>(slot, 0);
        if (!obj) continue;
        get_class_name(obj, cls_name, sizeof(cls_name));
        if (cls_name[0] != '\0' && std::strcmp(cls_name, class_name_exact) == 0) {
            best = obj;
        }
    }
    return best;
}

// True if walking obj's Outer chain reaches an object named
// "PersistentLevel" within `max_hops` steps.
static bool outer_chain_reaches_level(uintptr_t obj, int max_hops = 8) {
    char name[128];
    uintptr_t cur = obj;
    for (int h = 0; h < max_hops && cur; ++h) {
        get_object_name(cur, name, sizeof(name));
        if (std::strcmp(name, "PersistentLevel") == 0) return true;
        cur = safe_read<uintptr_t>(cur + UOBJ_OFF_OUTER, 0);
    }
    return false;
}

uintptr_t find_live_instance(const char* class_name_exact) {
    if (!class_name_exact || g_gobj_data == 0) return 0;
    char cls_name[128];
    char obj_name[128];
    uintptr_t best = 0;
    // Scan backwards — live gameplay instances are typically last.
    for (int i = g_gobj_count - 1; i >= 0; --i) {
        const uintptr_t slot = g_gobj_data + (size_t)i * sizeof(uintptr_t);
        const uintptr_t obj  = safe_read<uintptr_t>(slot, 0);
        if (!obj) continue;
        get_class_name(obj, cls_name, sizeof(cls_name));
        if (cls_name[0] == '\0') continue;
        if (std::strcmp(cls_name, class_name_exact) != 0) continue;

        // Filter out class default objects.
        get_object_name(obj, obj_name, sizeof(obj_name));
        if (std::strncmp(obj_name, "Default__", 9) == 0) continue;

        // Require the Outer chain to reach a real level.
        if (!outer_chain_reaches_level(obj)) continue;

        best = obj;
        break;
    }
    return best;
}

void enumerate_live_classes(int top_n) {
    if (g_gobj_data == 0) return;

    struct Bucket { char name[80]; int count; };
    Bucket tally[256] = {};
    int tally_n = 0;

    int live = 0;
    // Scan the last ~50k slots; live world instances are at the tail
    // of GObjects. Full scan is too slow for routine use.
    int start = g_gobj_count - 50000;
    if (start < 0) start = 0;

    char cls[80];
    for (int i = g_gobj_count - 1; i >= start; --i) {
        const uintptr_t slot = g_gobj_data + (size_t)i * sizeof(uintptr_t);
        const uintptr_t obj  = safe_read<uintptr_t>(slot, 0);
        if (!obj) continue;
        if (!outer_chain_reaches_level(obj)) continue;
        ++live;
        get_class_name(obj, cls, sizeof(cls));
        if (cls[0] == '\0') continue;

        bool found = false;
        for (int t = 0; t < tally_n; ++t) {
            if (std::strcmp(tally[t].name, cls) == 0) {
                tally[t].count++;
                found = true;
                break;
            }
        }
        if (!found && tally_n < 256) {
            std::strncpy(tally[tally_n].name, cls, sizeof(tally[tally_n].name) - 1);
            tally[tally_n].count = 1;
            ++tally_n;
        }
    }

    // Simple selection-sort top-N by count desc.
    if (top_n > tally_n) top_n = tally_n;
    for (int k = 0; k < top_n; ++k) {
        int best = k;
        for (int j = k + 1; j < tally_n; ++j) {
            if (tally[j].count > tally[best].count) best = j;
        }
        if (best != k) {
            Bucket tmp = tally[k]; tally[k] = tally[best]; tally[best] = tmp;
        }
    }

    LOG("Live world: %d objects in-level, %d distinct classes (top %d):",
        live, tally_n, top_n);
    for (int t = 0; t < top_n; ++t) {
        LOG("  %5d x %s", tally[t].count, tally[t].name);
    }
}

void log_position_candidates(uintptr_t obj, const char* label) {
    if (!obj) return;
    LOG("Position scan @ %s 0x%p:", label, (void*)obj);

    int hits = 0;
    for (int off = 0x40; off < 0x600; off += 4) {
        if (!is_readable(obj + off, 12)) continue;
        float x = safe_read<float>(obj + off + 0, 0.f);
        float y = safe_read<float>(obj + off + 4, 0.f);
        float z = safe_read<float>(obj + off + 8, 0.f);

        // Reject NaN (x==x is false for NaN). Infinities are caught
        // by the plausibility range check below.
        if (!(x == x) || !(y == y) || !(z == z)) continue;

        // Plausibility filter for an RL field position:
        //   X,Y in roughly [-6000, 6000]; Z in [-100, 2100];
        //   exclude (0,0,0) which is rampant in zeroed memory.
        const bool plausible =
            x > -6000.f && x < 6000.f &&
            y > -6000.f && y < 6000.f &&
            z >  -100.f && z < 2100.f &&
            !(x == 0.f && y == 0.f && z == 0.f);
        if (!plausible) continue;

        // Reject obviously non-positional patterns where any
        // component is exactly integer 0..1000 with zero fractional
        // — too noisy.
        LOG("  +0x%03X  (%9.2f, %9.2f, %9.2f)", off, x, y, z);
        if (++hits >= 24) {
            LOG("  ... (capped at 24 candidates)");
            break;
        }
    }
    if (hits == 0) LOG("  (no plausible position triples found)");
}

void log_live_status() {
    uintptr_t ge   = find_live_instance("GameEvent_Soccar_TA");
    uintptr_t ball = find_live_instance("Ball_TA");
    uintptr_t car  = find_live_instance("Car_TA");
    uintptr_t pc   = find_live_instance("PlayerController_TA");

    LOG("LIVE  ge=%s  ball=%s  car=%s  pc=%s",
        ge   ? "YES" : "no",
        ball ? "YES" : "no",
        car  ? "YES" : "no",
        pc   ? "YES" : "no");

    // When something appears, dump its address + name once for
    // confirmation.
    static uintptr_t last_ge = 0, last_ball = 0, last_car = 0, last_pc = 0;
    char buf[128];
    if (ge && ge != last_ge) {
        get_object_name(ge, buf, sizeof(buf));
        LOG("  GameEvent appeared: '%s' @ 0x%p", buf, (void*)ge);
        last_ge = ge;
    }
    if (ball && ball != last_ball) {
        get_object_name(ball, buf, sizeof(buf));
        LOG("  Ball appeared: '%s' @ 0x%p", buf, (void*)ball);
        last_ball = ball;
    }
    if (car && car != last_car) {
        get_object_name(car, buf, sizeof(buf));
        LOG("  Car appeared: '%s' @ 0x%p", buf, (void*)car);
        last_car = car;
    }
    if (pc && pc != last_pc) {
        get_object_name(pc, buf, sizeof(buf));
        LOG("  PlayerController appeared: '%s' @ 0x%p", buf, (void*)pc);
        last_pc = pc;
    }

    // First time we observe "in a match (ball+pc live) but car is
    // missing", enumerate every live class so we can identify what
    // the player vehicle is actually called.
    static bool ran_class_enum = false;
    if (!ran_class_enum && ball && pc && !car) {
        ran_class_enum = true;
        LOG("");
        LOG("=== In match but Car_TA absent — enumerating live classes ===");
        enumerate_live_classes(50);
        LOG("=== end live class enumeration ===");
    }

    // Print live world state: position + velocity for both car and
    // ball, plus a derived "speed" so the user can sanity-check the
    // velocity offset against in-game motion (cruising ~1410,
    // boosting ~2300, supersonic ~2300, parked = 0).
    if (car && ball) {
        Vec3 bp = read_actor_location(ball);
        Vec3 cp = read_actor_location(car);
        Vec3 bv = read_actor_velocity(ball);
        Vec3 cv = read_actor_velocity(car);
        Vec3 ca = read_actor_angular_velocity(car);
        float c_pitch = 0.f, c_yaw = 0.f, c_roll = 0.f;
        read_actor_rotation(car, &c_pitch, &c_yaw, &c_roll);
        const float c_speed = std::sqrt(cv.x*cv.x + cv.y*cv.y + cv.z*cv.z);
        const float b_speed = std::sqrt(bv.x*bv.x + bv.y*bv.y + bv.z*bv.z);
        LOG("  CAR  pos=(%7.1f,%7.1f,%6.1f)  vel=(%7.1f,%7.1f,%6.1f)  spd=%6.1f",
            cp.x, cp.y, cp.z, cv.x, cv.y, cv.z, c_speed);
        LOG("       rot(pyr)=(%5.2f,%5.2f,%5.2f)  angvel=(%5.2f,%5.2f,%5.2f)",
            c_pitch, c_yaw, c_roll, ca.x, ca.y, ca.z);
        LOG("  BALL pos=(%7.1f,%7.1f,%6.1f)  vel=(%7.1f,%7.1f,%6.1f)  spd=%6.1f",
            bp.x, bp.y, bp.z, bv.x, bv.y, bv.z, b_speed);

        // Comprehensive diff probe — runs every tick (every 2s).
        // The user performs the "discovery routine" and we log every
        // changed offset that looks like rotation / angvel / boost /
        // bool flag.
        probe_car_dynamics(car);
    }
}

void reflection_probe() {
    LOG("");
    LOG("=== Reflection Probe ===");
    if (!reflection_init()) {
        LOG("reflection_init failed -- aborting probe");
        return;
    }

    // Self-test: GObjects[0] must resolve to a real name. With our
    // verified layout the first entry is typically the Class type
    // object itself (class name "Class", instance name "Class").
    const uintptr_t obj0 = safe_read<uintptr_t>(g_gobj_data, 0);
    char buf[128];
    get_object_name(obj0, buf, sizeof(buf));
    LOG("Self-test: GObjects[0] @ 0x%p  name='%s'", (void*)obj0, buf);
    get_class_name(obj0, buf, sizeof(buf));
    LOG("Self-test: GObjects[0] class='%s'", buf);

    // The classes the bot needs. We scan all 178k objects; expect
    // ~hundreds of ms on first run.
    LOG("Searching for GameEvent...");
    log_objects_by_class("GameEvent_Soccar_TA");
    LOG("Searching for Ball...");
    log_objects_by_class("Ball_TA");
    LOG("Searching for Car...");
    log_objects_by_class("Car_TA");
    LOG("Searching for PlayerController...");
    log_objects_by_class("PlayerController_TA");
    LOG("Searching for VehiclePickup_Boost...");
    log_objects_by_class("VehiclePickup_Boost_TA");

    LOG("=== Reflection Probe complete ===");
    LOG("");
    LOG("###############################################");
    LOG("###            WOLVOT PROBE READY           ###");
    LOG("###  Probe finished. Send this log back.    ###");
    LOG("###############################################");
}

} // namespace wolvot
