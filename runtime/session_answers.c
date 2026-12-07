// One answer table for the game's session test, main+0x45e710 ("is a play session up?"; recomp/session_test.py,
// docs/sim-online/coop.md "The session test").
//
// About 68 places in the game ask that question, each with its own idea of what "up" changes: send an event to the
// other players instead of acting, skip a reward the session hands out, and so on. Offline the answer is no. A co-op
// add-on that runs the game's own play session makes it yes everywhere, and that is not what every caller should see:
// growth the game only grants offline would stop, and the follow-up to a buff Simulated Online adds itself would go to
// the session's owner instead of running here. So owners (Simulated Online, each co-op add-on: any number) register
// rows, each keyed by the caller's return address as a main offset, with an answer: up, down, or keep the game's own.
//
// While no add-on's session is on (online_ext_on), the hook returns at once and the game answers as shipped. While one
// is, a call's answer is the first row that applies to its caller:
//   1. rows marked SESSION_ROW_OWN_CALLS first: they answer only for calls their owner made itself (a when() that is
//      true only while that owner's own call into the game is running), so they can't take a call from anyone else;
//   2. then the other rows;
//   in each group in registration order. A row whose when() says no is skipped. No row: the game's own answer.
// when(c, site) gets the call's registers and stack as the hook sees them (c->x[0..7] the caller's arguments still in
// place, c->sp the caller's stack, c->x[30] the return address), so a row can answer for some calls from a caller and
// not others: by an argument, by a value the caller saved on its stack, or by state of its own.
// When a later applicable row at the same caller (another owner's, or the same owner's) gives a different answer, the
// first still answers and the clash is logged once per caller. Own-calls rows don't clash: the first that applies answers. Each caller is logged once per answer it gets, with who gave it (so a row that answers only now and then shows).
//
// The key is the return address at the function's entry, x30. A caller that reaches the test through a tail call
// (`b`, not `bl`) passes on its own caller's return address: the functions at main+0x4dfad4 and main+0x17f588 tail-call
// the test (their `b` at main+0x4dfad8 and main+0x17f5c4), so their callers' return addresses are the keys for them.
// main+0x17f588 is only reached through a function pointer, so its callers show up in the per-caller log, not in a
// search for calls.
//
// Owner names, why strings, when() and the owners' code must stay valid for the whole run: the table keeps pointers.
//
// Rows are appended, never removed; an owner whose rows should stop applying gives them a when(). Registration may
// happen at any time from any thread; readers see a row once its count is published.
#include "host.h"
#include <stdint.h>
#include <string.h>

// SEEN_MAX: 66 calls to the test and about 108 calls to one of its tail callers, each a key of its own, and a key can
// be noted once per owner and answer; a power of two, for the hashed sets below.
enum { OWNERS_MAX = 8, ROWS_MAX = 256, SEEN_MAX = 1024 };

typedef struct {
    uint32_t site;
    signed char answer;
    unsigned char owner;
    unsigned flags;
    int (*when)(Cpu *c, uint32_t site);
    const char *why;
} Row;

static const char *owners[OWNERS_MAX];
static int owner_count;
static Row rows[ROWS_MAX];
static int row_count;       // published with release order: a reader sees every row below it complete
static char lock;
typedef struct {
    uint64_t keys[SEEN_MAX];   // 0 = empty
    int full_said;
    const char *what;
} NoteSet;
static NoteSet seen = {.what = "callers' answers"};   // (site << 8) | (owner + 1) << 2 | (answer + 2): logged
static NoteSet clashed = {.what = "clashes"};          // site + 1: the clash at this caller was logged

static void take(void) { while (__atomic_test_and_set(&lock, __ATOMIC_ACQUIRE)) {} }
static void give(void) { __atomic_clear(&lock, __ATOMIC_RELEASE); }

static const char *answer_name(int a) { return a == SESSION_UP ? "up" : a == SESSION_DOWN ? "down" : "the game's"; }

int session_answer_owner(const char *name) {
    if (!name || !*name) return -1;
    take();
    int id = -1;
    for (int i = 0; i < owner_count; i++)
        if (!strcmp(owners[i], name)) { id = i; break; }
    if (id < 0 && owner_count < OWNERS_MAX) {
        owners[id = owner_count] = name;
        __atomic_store_n(&owner_count, owner_count + 1, __ATOMIC_RELEASE);
    }
    give();
    if (id < 0) rt_log("session test: no room for owner %s (%d owners)", name, OWNERS_MAX);
    return id;
}

int session_answer_row(int owner, uint32_t site, int answer, int (*when)(Cpu *c, uint32_t site), unsigned flags,
                       const char *why) {
    const char *bad = answer < SESSION_KEEP || answer > SESSION_UP ? "not up, down or keep"
                      : site & 3                                ? "not a return address (not 4-aligned)"
                                                                : NULL;
    take();
    if (!bad && (owner < 0 || owner >= owner_count)) bad = "no such owner";
    if (!bad && row_count >= ROWS_MAX) bad = "the table is full";
    if (!bad) {
        rows[row_count] = (Row){site, (signed char)answer, (unsigned char)owner, flags, when, why ? why : ""};
        __atomic_store_n(&row_count, row_count + 1, __ATOMIC_RELEASE);
    }
    give();
    if (bad) rt_log("session test: row main+%#x (owner %d, answer %d) refused: %s (%d rows at most)", site, owner, answer,
                    bad, ROWS_MAX);
    return !bad;
}

// Note a key once in a set of SEEN_MAX (open addressing from the key's hash). key is never 0.
// note_once: 1 = newly noted; a full set notes nothing more and says so in the log, once. noted: already in the set.
static uint64_t *slot_of(NoteSet *set, uint64_t key, int i) {
    uint32_t h = (uint32_t)(key ^ key >> 32) * 0x9e3779b1u;
    return &set->keys[(h + (uint32_t)i) & (SEEN_MAX - 1)];
}
static int noted(NoteSet *set, uint64_t key) {
    for (int i = 0; i < SEEN_MAX; i++) {
        uint64_t v = __atomic_load_n(slot_of(set, key, i), __ATOMIC_RELAXED);
        if (v == key) return 1;
        if (!v) return 0;
    }
    return 0;
}
static int note_once(NoteSet *set, uint64_t key) {
    for (int i = 0; i < SEEN_MAX; i++) {
        uint64_t *e = slot_of(set, key, i);
        uint64_t v = __atomic_load_n(e, __ATOMIC_RELAXED);
        if (v == key) return 0;
        if (!v) {
            uint64_t zero = 0;
            if (__atomic_compare_exchange_n(e, &zero, key, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return 1;
            if (zero == key) return 0;
        }
    }
    if (!__atomic_exchange_n(&set->full_said, 1, __ATOMIC_RELAXED))
        rt_log("session test: %d %s noted, the log notes no more", SEEN_MAX, set->what);
    return 0;
}

// The row that answers this call, or NULL for the game's own answer.
static const Row *pick_row(Cpu *c, uint32_t site) {
    int n = __atomic_load_n(&row_count, __ATOMIC_ACQUIRE);
    const Row *pick = NULL;
    for (int pass = 0; pass < 2; pass++) {
        unsigned want = pass ? 0 : SESSION_ROW_OWN_CALLS;
        for (int i = 0; i < n; i++) {
            const Row *r = &rows[i];
            if (r->site != site || (r->flags & SESSION_ROW_OWN_CALLS) != want) continue;
            if (pick && (r->answer == pick->answer || noted(&clashed, site + 1))) continue;   // nothing to learn: skip when()
            if (r->when && !r->when(c, site)) continue;
            if (!pick) {
                pick = r;
                if (want) break;   // an own-calls row answers alone
                continue;
            }
            if (note_once(&clashed, site + 1))
                rt_log("session test: main+%#x: %s answers %s, %s would answer %s; %s's row comes first", site,
                       owners[pick->owner], answer_name(pick->answer), owners[r->owner], answer_name(r->answer),
                       owners[pick->owner]);
        }
        if (pick && pass == 0) break;
    }
    return pick;
}

int session_answer_for(Cpu *c, uint32_t site, const char **who) {
    const Row *pick = pick_row(c, site);
    if (who) *who = pick ? owners[pick->owner] : "nobody";
    return pick ? pick->answer : SESSION_KEEP;
}

// The entry hook (recomp/session_test.py): 1 = answered, x0 holds the answer and the function returns to its caller.
int rt_session_test(Cpu *c) {
    if (!online_ext_on()) return 0;
    const RtLoaded *m = ldr_module(0);
    uint64_t lr = c->x[30];
    if (!m || lr < m->base || lr - m->base >= m->size) return 0;
    uint32_t site = (uint32_t)(lr - m->base);
    const Row *pick = pick_row(c, site);
    int a = pick ? pick->answer : SESSION_KEEP, who = pick ? pick->owner + 1 : 0;   // who: 0 = nobody's row
    if (note_once(&seen, (uint64_t)site << 8 | (uint64_t)who << 2 | (uint64_t)(a + 2)))
        rt_log("session test: caller main+%#x gets %s (%s)", site, answer_name(a), who ? owners[who - 1] : "nobody");
    if (a == SESSION_KEEP) return 0;
    c->x[0] = (uint64_t)a;
    return 1;
}

// The table in the log, once an add-on's session begins (sim_online.c online_ext_session), and the per-caller notes
// start over, so each session logs its own callers. Called on the thread that starts the session.
void session_answers_log(void) {
    memset(seen.keys, 0, sizeof seen.keys), seen.full_said = 0;
    memset(clashed.keys, 0, sizeof clashed.keys), clashed.full_said = 0;
    int n = __atomic_load_n(&row_count, __ATOMIC_ACQUIRE);
    rt_log("session test: %d rows from %d owners", n, __atomic_load_n(&owner_count, __ATOMIC_ACQUIRE));
    for (int i = 0; i < n; i++)
        rt_log("session test:   main+%#x %s by %s%s%s: %s", rows[i].site, answer_name(rows[i].answer),
               owners[rows[i].owner], rows[i].flags & SESSION_ROW_OWN_CALLS ? ", own calls only" : "",
               rows[i].when ? ", when its test says so" : "", rows[i].why);
}
