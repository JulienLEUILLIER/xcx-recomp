// Simulated online. The game believes it is online and in a squad while nothing reaches
// a network. It sits at the game's own online manager (main+0x4dd000..0x4f8000), above Nintendo's online library,
// which stays asleep: patch set sim_online (XCX_SIM_ONLINE, recomp/patches-upd.txt) sends a few of the manager's
// functions to the host functions here. Each redirected function starts with
//     adrp x16, <patch page>; ldr x16, [x16, #slot]; br x16
// and the slot holds the synthetic guest address of the host function (hostfn_register), written at boot before the
// guest runs. The host function returns to the game function's caller (x30 is untouched by the br).
//
// State: "logged in" whenever the set is on (Connect to Server then builds the online HUD); "joined" once the player
// picks a squad (Quick Assignment's request, main+0x4de270), after which the manager's "connected" queries say yes.
// Leaving: back at the title (the world unloads); the game's own disconnect is still to find.
//
// The switch: the Online mode row (xcx.ini online_mode, the F1 menu's Game tab; default Simulated). Off leaves the
// game's online code as shipped. Read at start only, like the game's text file our wording goes in (sim_text.c), so a
// run is wholly simulated or wholly as shipped, never half of each.
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "test_hooks.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c

enum { SIM_SLOTS = 0x400, SIM_NSLOTS = 32 };   // patch page +0x400..+0x4ff: host function addresses
_Static_assert(SIM_SLOTS + 8 * SIM_NSLOTS <= 0x1000, "the simulated online slots must fit on the patch page");

static int sim_set = -1, join_on_load, leave_after_s;
// The squad state: written by the game's online manager calls, the controller poll and a co-op add-on
// (online_ext_session), read by them and by the add-on's thread (online_session, online_ext_on), so read and
// written whole with relaxed atomics.
static int joined, connected_seen, ext_session;
static uint64_t joined_at;
#define GET(v) __atomic_load_n(&(v), __ATOMIC_RELAXED)
#define SET(v, x) __atomic_store_n(&(v), (x), __ATOMIC_RELAXED)
static unsigned long calls[SIM_NSLOTS];

static uint64_t now_s(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec;
}

static void join(const char *how) {
    if (!GET(joined)) rt_log("sim online: joined a squad (%s)", how);
    SET(joined_at, now_s());
    __atomic_store_n(&joined, 1, __ATOMIC_RELEASE);   // a poll that sees joined (acquire) sees this join's time
}

static void leave(const char *why) {
    if (GET(joined)) rt_log("sim online: left the squad (%s)", why);
    SET(joined, 0), SET(connected_seen, 0);
}

static void log_call(int slot, const char *what, Cpu *c) {
    if (calls[slot]++ < 3)
        rt_log("sim online: %s (x0 %#llx, from main+%#llx)", what, (unsigned long long)c->x[0],
               (unsigned long long)(c->x[30] - ldr_module(0)->base));
}

// main+0x4e3ae4 (online manager, logged in): network up, client library connected, game session ready. The site is
// the function's second instruction (main+0x4e3ae8), after its frame push (stp x29, x30, [sp, #-0x20]!), so the
// first instruction stays the game's: a checked entry hook there (jmars125/xcx-recomp#142 hooks this function) runs
// first and this answers when it doesn't. The push only stored x29 and x30, so popping it is sp + 0x20.
static void sim_logged_in(Cpu *c) {
    c->sp += 0x20;
    int ours = sim_owns(OPT_CONNECT);
    log_call(0, ours ? "logged in? yes" : "logged in? no (Connect to Server is not ours)", c);
    if (ours) SET(connected_seen, 1);
    c->x[0] = (uint64_t)ours;
}

// main+0x4dd310 (online state, connected) and main+0x4dd3b8 (connected and the logged-in user matches).
// In a squad is one answer for both sides (online_session): ours, or a co-op add-on's (Hybrid) through
// online_ext_session, so the game's screens see the add-on's squad as connected too.
static void sim_connected(Cpu *c) {
    int in = online_session() != SESSION_NONE;
    log_call(1, in ? "connected? yes" : "connected? no (not in a squad yet)", c);
    c->x[0] = (uint64_t)in;
}
static void sim_user_ok(Cpu *c) {
    int in = online_session() != SESSION_NONE;
    log_call(2, in ? "logged-in user? yes" : "logged-in user? no (not in a squad yet)", c);
    c->x[0] = (uint64_t)in;
}

// main+0x4dd3f8 (online state): seconds until the squad session ends (its end time minus now; 0 without one). The
// per-frame online update (main+0x15ae60) posts the game's "squad will be disbanded" notices at an hour and at five
// minutes left. While in a squad, ours or a co-op add-on's (online_session): a week, so the squad stays (the squad's
// real lifetime is a decision still open).
static void sim_squad_seconds_left(Cpu *c) {
    int in = online_session() != SESSION_NONE;
    log_call(7, in ? "squad time left: a week" : "squad time left: none", c);
    c->x[0] = in ? 7ull * 24 * 3600 : 0;
}

// main+0x4de270 (online manager, x8 = the result's shared pointer): Quick Assignment's matchmaking request. No
// request object; the squad screen's next step only asks "connected?", which now says yes.
static void sim_quick_assignment(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    if (!sim_owns(OPT_QUICK)) {   // no request: the next "connected?" says no
        log_call(3, "quick assignment request: not ours", c);
        return;
    }
    join("quick assignment");
    log_call(3, "quick assignment request", c);
}

// Sessions. A feature asks the online manager to open a named session once it is connected (online missions:
// main+0x1659dc -> 0x165a20 -> main+0x4ef090 (x0 the online state, x1 the name, x8 the result's shared pointer)) and
// keeps it (the feature's +0x38). A stand-in is a zeroed block with state +0x140 = 2 (live); its readers that only look
// at fields work on it as they are; the ones that reach into Nintendo's library are redirected here.
// One opens per Connect to Server in our runs (a feature keeps its session for the run), so 8 is room to spare. Past
// that the blocks are handed out again, oldest first, as they are (still live): a null session crashes its reader
// (main+0x165b20); the stand-ins carry no data of their own to mix up.
enum { SESS_SIZE = 0x400, SESS_MAX = 8 };
static _Alignas(16) uint8_t sessions[SESS_MAX][SESS_SIZE];
static int nsessions;

static void sim_open_session(Cpu *c) {
    uint64_t out = c->x[8];
    int i = nsessions++;
    uint8_t *b = sessions[i % SESS_MAX];
    if (i < SESS_MAX) {
        memset(b, 0, SESS_SIZE);
        uint32_t live = 2;
        memcpy(b + 0x140, &live, 4);
    } else if (i == SESS_MAX) {
        rt_log("sim online: more than %d sessions opened: handing out the stand-ins again", SESS_MAX);
    }
    uint64_t s = (uint64_t)(uintptr_t)b;
    uint64_t pair[2] = {s, 0};   // no control block: the shared pointer never frees it
    memcpy((void *)(uintptr_t)out, pair, 16);
    rt_log("sim online: open session %d (name %#llx, from main+%#llx): %#llx", nsessions, (unsigned long long)c->x[1],
           (unsigned long long)(c->x[30] - ldr_module(0)->base), (unsigned long long)s);
}

// main+0x4f69d4 (session ready to start its exchange?): no, the feature stays idle for now.
static void sim_session_ready(Cpu *c) {
    log_call(5, "session ready? no", c);
    c->x[0] = 0;
}

// A job that is done but failed. The screens keep a request's job and ask its +0x20 first as "finished?" (non-zero)
// and then as the status (1: joined), so it answers 2 (sim_job_failed); its other methods say 0 (main+0x15e25c,
// "return 0"). No control block, so nothing frees it.
static uint64_t failed_status_fn;
static void sim_job_failed(Cpu *c) { c->x[0] = 2; }
static uint64_t failed_job(void) {
    static uint64_t vtable[16], job[8];
    const RtLoaded *m = ldr_module(0);
    for (int k = 0; k < 16; k++) vtable[k] = m->base + 0x15e25cull;
    vtable[4] = failed_status_fn;
    job[0] = (uint64_t)(uintptr_t)vtable;
    return (uint64_t)(uintptr_t)job;
}

// main+0x4dfc7c (Play with Friends: ask to join a friend's squad; x0 the online manager, x1 the friend's parsed id;
// returns the request's number, +0xd90 + 1): online it sends the request, marks it waiting (+0xd88 = -1) and the reply
// (main+0x4dfe3c) fills in the request number (+0xd10), a result block (+0xd40, its first byte set) and a status
// (+0xd88: 0 joined, 5 timed out). The Squad Select screen (main+0x6af0c0) polls main+0x4dfdc4, which reads the
// status only for the request it asks about with a result block present, else answers 6. Nobody answers here: the
// reply is written as a timeout, as offline.
static void sim_join_friend(Cpu *c) {
    uint64_t mgr = c->x[0];
    log_call(10, "join a friend's squad: not ours", c);
    uint64_t *num = (uint64_t *)(uintptr_t)(mgr + 0xd90), rid = ++*num;
    c->x[0] = rid;
    memcpy((void *)(uintptr_t)(mgr + 0xd10), &rid, 8);   // the request this reply is for
    memset((void *)(uintptr_t)(mgr + 0xd40), 0, 0x40);   // its result block: present, empty
    *(uint8_t *)(uintptr_t)(mgr + 0xd40) = 1;
    *(int32_t *)(uintptr_t)(mgr + 0xd88) = 5;   // timed out
}

// main+0x4de770 (Create Private Squad, from the online HUD's squad screen: x0 the online manager, x8 the result's shared
// pointer; online a request through Nintendo's library, offline it reaches a session object that is not there): the
// game's offline answer, a request that fails.
static void sim_create_private(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    *(uint64_t *)(uintptr_t)out = failed_job();
    log_call(12, "create private squad request: not ours", c);
}

// main+0x4de9b0 (Play in Private Squad: join the squad with this passcode; x0 the online manager, x1 the passcode, x8
// the result's shared pointer): the job fails ("could not join").
static void sim_join_passcode(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    *(uint64_t *)(uintptr_t)out = failed_job();
    log_call(14, "join by passcode: not ours", c);
}

// main+0x4dd368 (the squad's passcode, x8 a text buffer; empty when the squad has none): none.
static void sim_squad_passcode(Cpu *c) {
    char *out = (char *)(uintptr_t)c->x[8];
    out[0] = 0;
    log_call(13, "squad passcode", c);
}

// main+0x4deba0 (Play with Friends, after a joined reply: join the friend's session with the reply's block; x8 the
// result's shared pointer): the screen keeps the reply as a job (its +0x4e8) and asks its status; it failed.
static void sim_join_session(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    *(uint64_t *)(uintptr_t)out = failed_job();
    log_call(11, "join a friend's session: not ours", c);
}

// main+0x4f7210 (session per-frame update; reaches into Nintendo's library): nothing to do.
static void sim_session_update(Cpu *c) { log_call(6, "session update", c); }

// ---- Who serves each Online option: the routing table is runtime/online_route.c (shared with a co-op add-on, which
// registers there). At start it fills the table from the Online row's mode; the patch set runs while any option is
// ours, so Off and Co-op leave the game's code as shipped.
static void online_owners_init(void) { rt_patch_switch(sim_set, online_route_apply()); }

int sim_owns(int opt) { return sim_online_active() && online_owner(opt) == OWN_SIM; }

// Who holds the squad session: ours (joined through one of our options) or an external owner's, which says so
// through online_ext_session. Every "are we in a squad" question should go through here as owners mix. With both on
// (Hybrid) it reports ours, so an add-on asks online_ext_on whether its own session is on.
int online_session(void) { return GET(joined) ? SESSION_SIM : GET(ext_session) ? SESSION_EXT : SESSION_NONE; }
int online_ext_on(void) { return GET(ext_session); }
void online_ext_session(int on) {
    int was = __atomic_exchange_n(&ext_session, !!on, __ATOMIC_RELAXED);
    if (was != !!on) rt_log("sim online: external session %s", on ? "began" : "ended");
    if (on && !was) session_answers_log();   // who answers the game's session test from now on
}

static const struct { int slot; const char *name; GuestFn fn; } fns[] = {
    {0, "sim online: logged in", sim_logged_in},
    {1, "sim online: connected", sim_connected},
    {2, "sim online: logged-in user", sim_user_ok},
    {3, "sim online: quick assignment", sim_quick_assignment},
    {4, "sim online: open session", sim_open_session},
    {5, "sim online: session ready", sim_session_ready},
    {6, "sim online: session update", sim_session_update},
    {7, "sim online: squad time left", sim_squad_seconds_left},
    {10, "sim online: join a friend", sim_join_friend},
    {11, "sim online: join a friend's session", sim_join_session},
    {12, "sim online: create private squad", sim_create_private},
    {13, "sim online: squad passcode", sim_squad_passcode},
    {14, "sim online: join by passcode", sim_join_passcode},
};

// After rt_patches_init, before hostfn_seal (boot.c).
void sim_online_init(void) {
    uint8_t *page = rt_patch_page();
    if (!page || (sim_set = rt_patch_set("sim_online")) < 0) {
        online_route_close();   // no online play to route on this game build
        return;
    }
    online_owners_init();   // the Online row's mode; switches the set to match (Off and Co-op: the game's code)
#ifndef XCX_NO_TEST_HOOKS
    join_on_load = test_key_set("XCX_SIM_JOINED");   // test key: in a squad as soon as the world loads
    const char *l = test_key("XCX_SIM_LEAVE_AFTER");   // test key: leave the squad this many seconds after joining
    leave_after_s = l && *l ? atoi(l) : 0;
#endif
    failed_status_fn = hostfn_register("sim online: failed job status", sim_job_failed);
    for (size_t i = 0; i < sizeof fns / sizeof *fns; i++) {
        uint64_t a = hostfn_register(fns[i].name, fns[i].fn);
        memcpy(page + SIM_SLOTS + 8 * fns[i].slot, &a, 8);
    }
}

int sim_online_joined(void) { return GET(joined); }
int sim_online_connected(void) { return GET(joined) || GET(connected_seen); }   // logged in by Connect to Server, or in a squad

int sim_online_available(void) { return sim_set >= 0; }

int sim_online_active(void) { return sim_set >= 0 && rt_patch_enabled(sim_set); }

// Every controller read (ov_input.c npad_states): simulated online's poll, leaving the squad and the test keys.
void sim_online_poll(void) {
    static int was_loaded;   // the controller-read thread only
    int loaded = rt_world_loaded();
    if (was_loaded && !loaded) party_slots_reset();   // back at the title: held party entries end with the world
    was_loaded = loaded;
    if (!sim_online_active()) return;
    if ((GET(joined) || GET(connected_seen)) && !loaded) leave("back at the title");
    if (!GET(joined) && loaded && join_on_load) join_on_load = 0, join("test key XCX_SIM_JOINED");
    if (__atomic_load_n(&joined, __ATOMIC_ACQUIRE) && leave_after_s > 0 &&
        now_s() >= GET(joined_at) + (uint64_t)leave_after_s)
        leave_after_s = 0, leave("test key XCX_SIM_LEAVE_AFTER");
}
