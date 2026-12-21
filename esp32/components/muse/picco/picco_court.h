/* Courtroom adventure (generic, no Phoenix Wright IP): dash the
 * little lawyer defends three clients. Investigate two scenes
 * (tap hotspots, collect evidence), talk to the client, then
 * cross-examine the witness: press statements for detail, present
 * the evidence that contradicts a lie. Wrong presents cost
 * health; running out restarts the court stage, never the case.
 * Pure logic + content tables; UI in picco_ui.cpp. */
#ifndef PICCO_COURT_H
#define PICCO_COURT_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_CT_CASES_N 3
#define PICCO_CT_SCENES 2
#define PICCO_CT_HOTSPOTS 3
#define PICCO_CT_EVIDENCE 6
#define PICCO_CT_TOPICS 3
#define PICCO_CT_STAGES 2
#define PICCO_CT_STMTS 5
#define PICCO_CT_HEALTH 5
#define PICCO_CT_TALK 2        /* scene index: talk to client */

enum {
    PICCO_CT_MENU = 0,
    PICCO_CT_INTRO,
    PICCO_CT_INVEST,
    PICCO_CT_COURT,
    PICCO_CT_VERDICT,
};

typedef struct {
    const char *title;
    const char *client;
    const char *charge;
    const char *intro[2];
    const char *scene_name[PICCO_CT_SCENES];
    const char *scene_desc[PICCO_CT_SCENES][2];
    const char *hotspot[PICCO_CT_SCENES][PICCO_CT_HOTSPOTS];
    const char *hot_text[PICCO_CT_SCENES][PICCO_CT_HOTSPOTS];
    const char *ev_name[PICCO_CT_EVIDENCE];
    const char *ev_desc[PICCO_CT_EVIDENCE];
    const char *topic[PICCO_CT_TOPICS];
    const char *topic_text[PICCO_CT_TOPICS];
    const char *witness;
    const char *stmt[PICCO_CT_STAGES][PICCO_CT_STMTS];
    const char *press[PICCO_CT_STAGES][PICCO_CT_STMTS];
    const char *break_text[PICCO_CT_STAGES];
    const char *verdict[2];
    uint8_t contra_stmt[PICCO_CT_STAGES];
    uint8_t contra_ev[PICCO_CT_STAGES];
    uint8_t req_ev_mask;
    uint8_t req_talk_mask;
} picco_ct_case_t;

static const picco_ct_case_t PICCO_CT_CASES[PICCO_CT_CASES_N] = {
    {   /* Case 1 */
        "THE EMPTY TIN", "PIA THE BAKER", "STEALING THE BAKE SALE TIN",
        { "THE CHARITY TIN VANISHED LAST NIGHT.",
          "PIA WAS LAST AT THE COUNTER. DEFEND HER!" },
        { "BAKERY", "ALLEY" },
        { { "FLOUR DUST HANGS IN THE AIR.", "THE COUNTER STANDS BARE." },
          { "RAIN PUDDLES BY THE BACK DOOR.", "A SCOOTER LEANS ON CRATES." } },
        { { "COUNTER", "OVEN", "BACK DOOR" },
          { "CRATES", "DRAIN", "SCOOTER" } },
        { { "THE TIN IS GONE. ITS LID WAS BENT OUTWARD, NOT PRIED.",
            "WARM BUNS. PIA BAKED UNTIL NINE, AS SHE SAID.",
            "A BIG MUDDY BOOT PRINT. PIA WEARS TINY SHOES." },
          { "A PAWN RECEIPT, 9:40 PM, WITH MR HO LOYALTY NUMBER.",
            "THE SPARE KEY, IN THE DRAIN, DABBED WITH GREEN PAINT.",
            "FRESH GREEN PAINT SCRATCHED ALONG THE SIDE." } },
        { "EMPTY TIN LID", "WARM TRAY", "MUDDY BOOT PRINT",
          "PAWN RECEIPT", "SPARE KEY", "GREEN PAINT" },
        { "LID BENT OUTWARD FROM INSIDE THE TIN.",
          "BUNS BAKED AT NINE THAT NIGHT.",
          "BIG BOOT PRINT BY THE BACK DOOR.",
          "PAWN SHOP, 9:40 PM, HO NUMBER ON IT.",
          "SPARE KEY IN THE DRAIN, GREEN PAINT ON IT.",
          "FRESH SCRATCH ON MR HO SCOOTER." },
        { "THE TIN", "THAT NIGHT", "MR HO" },
        { "I COUNTED IT TWICE. FORTY COINS FOR THE SHELTER.",
          "I BAKED TILL NINE, THEN LOCKED THE FRONT AND LEFT.",
          "HE KEEPS A SPARE KEY IN HIS DESK. ONLY HE DOES." },
        "MR HO THE MANAGER",
        { { "I LOCKED UP ALONE AT EIGHT SHARP.",
            "PIA WAS LAST AT THE COUNTER.",
            "NOBODY USED THE BACK DOOR.",
            "I WENT STRAIGHT HOME AFTER.",
            "THE SPARE KEY STAYS IN MY DESK." },
          { "FINE. I STOPPED AT THE PAWN SHOP.",
            "I PAWNED MY OWN WATCH. THAT IS ALL.",
            "I NEVER WENT BACK TO THE BAKERY.",
            "THE SPARE KEY NEVER LEFT MY DESK.",
            "GREEN PAINT MEANS NOTHING TO ME." } },
        { { "EIGHT? BUT PIA BAKED UNTIL NINE...",
            "LAST AT THE COUNTER IS NOT A CRIME.",
            "HOW CAN YOU BE SO SURE, MR HO?",
            "STRAIGHT HOME. NO STOPS AT ALL?",
            "WHO ELSE KNOWS ABOUT THAT KEY?" },
          { "A WATCH. AT 9:40 AT NIGHT?",
            "YOUR OWN WATCH. CONVENIENT.",
            "NOT EVEN PAST THE ALLEY?",
            "NEVER LEFT THE DESK. YOU ARE CERTAIN?",
            "YOUR SCOOTER SAYS OTHERWISE." } },
        { "OBJECTION! THIS RECEIPT PUTS YOU OUT AT 9:40!",
          "OBJECTION! THE SPARE KEY WAS IN THE DRAIN!" },
        { "HO USED HIS OWN SPARE KEY AND TOOK THE TIN.",
          "PIA IS CLEARED. THE SHELTER GETS ITS COINS!" },
        { 3, 3 }, { 3, 4 },
        (uint8_t)((1u << 2) | (1u << 3) | (1u << 4)),
        (uint8_t)(1u << 1),
    },
    {   /* Case 2 */
        "THE SILENT BELL", "TOMO THE RINGER", "CUTTING THE BELL ROPE",
        { "THE HARBOUR BELL NEVER RANG AT SIX.",
          "THE FERRY WAITED. TOMO IS BLAMED. DEFEND HIM!" },
        { "BELL TOWER", "DOCK" },
        { { "THE GREAT BELL HANGS SILENT.", "ITS ROPE ENDS IN A STUMP." },
          { "FOG OVER BLACK WATER.", "NETS AND TAR POTS LINE THE DOCK." } },
        { { "ROPE", "LOGBOOK", "WINDOW" },
          { "BOAT", "NETS", "LAMP" } },
        { { "CUT CLEAN, NOT FRAYED. BLACK TAR ON THE FIBRES.",
            "LAST ENTRY 6:10, IN FRESHER INK THAN THE REST.",
            "A TARRY HANDPRINT ON THE LATCH, STILL TACKY." },
          { "HARBOUR MUD ON THE FOOTBOARD, STILL WET.",
            "A TAR BRUSH WRAPPED INSIDE THE NETS.",
            "BROKEN LAMP GLASS, SWEPT INTO A NEAT PILE." } },
        { "CUT ROPE", "LOGBOOK", "TARRY HANDPRINT",
          "WET FOOTBOARD", "TAR BRUSH", "BROKEN LAMP" },
        { "ROPE CUT CLEAN, TAR ON THE FIBRES.",
          "6:10 ENTRY IN FRESHER INK.",
          "TARRY HANDPRINT ON THE TOWER LATCH.",
          "WET HARBOUR MUD ON THE BOAT.",
          "TAR BRUSH HIDDEN IN WREN NETS.",
          "LAMP GLASS SWEPT INTO A PILE." },
        { "THE BELL", "THAT EVENING", "WREN" },
        { "SIX O CLOCK, EVERY DAY, RAIN OR FOG. THAT IS MY JOB.",
          "I LEFT AT FIVE. THE ROPE WAS SOUND, I CHECKED IT.",
          "WREN FISHES NIGHTS. SHE HATES THE FERRY WAKE." },
        "WREN THE FISHER",
        { { "I MENDED NETS ALL EVENING.",
            "I NEVER CLIMBED THE BELL TOWER.",
            "THE BELL RANG AT SIX, AS USUAL.",
            "TOMO CARRIED A KNIFE THAT DAY.",
            "I LEFT BEFORE THE FOG CAME IN." },
          { "I ONLY LOOKED IN THE TOWER DOOR.",
            "THE ROPE WAS ALREADY FRAYED.",
            "I NEVER TOUCHED ANY TAR.",
            "MY BOAT STAYED TIED UP ALL NIGHT.",
            "THE LAMP BROKE BY ITSELF." } },
        { { "NETS ALL EVENING. NOBODY SAW YOU?",
            "NEVER CLIMBED IT. NOT ONCE?",
            "RANG AT SIX? THE FERRY DISAGREES.",
            "A ROPE KNIFE. EVERY RINGER HAS ONE.",
            "BEFORE THE FOG. CONVENIENT TIMING." },
          { "LOOKED IN. FROM THE DOORWAY?",
            "FRAYED? IT WAS CUT CLEAN THROUGH.",
            "NEVER TOUCHED TAR. ON A FISHING DOCK?",
            "TIED UP. THEN WHY THE WET MUD?",
            "LAMPS RARELY SWEEP THEMSELVES." } },
        { "OBJECTION! YOUR TARRY HANDPRINT IS ON THE LATCH!",
          "OBJECTION! YOUR TAR BRUSH WAS IN YOUR NETS!" },
        { "WREN CUT THE ROPE TO DELAY THE FERRY.",
          "TOMO RINGS AGAIN AT SIX. CASE CLOSED!" },
        { 1, 2 }, { 2, 4 },
        (uint8_t)((1u << 0) | (1u << 2) | (1u << 4)),
        (uint8_t)(1u << 1),
    },
    {   /* Case 3 */
        "THE MIDNIGHT MANGA", "REN THE ARCHIVIST",
        "STEALING A RARE MANGA VOLUME",
        { "A RARE VOLUME VANISHED FROM THE ARCHIVE.",
          "REN HELD THE ONLY KEY. DEFEND REN!" },
        { "ARCHIVE", "GARDEN" },
        { { "SHELVES OF SLEEPING STORIES.", "ONE SLEEVE STANDS EMPTY." },
          { "MOONLIGHT ON GRAVEL.", "A SHED AND A TALL GATE." } },
        { { "SHELF", "DESK", "WINDOW" },
          { "PATH", "SHED", "GATE" } },
        { { "DUST OUTLINE WHERE THE VOLUME SAT FOR YEARS.",
            "READING GLOVES. THE LEFT ONE IS MISSING.",
            "LOCKED FROM INSIDE. DUST ON THE SILL UNBROKEN." },
          { "NARROW WHEEL MARKS IN THE GRAVEL, FRESH.",
            "THE BOOK CART, MUDDY. A GLOVE INSIDE IT.",
            "A GATE PASS STUB, STAMPED 11 PM THAT NIGHT." } },
        { "EMPTY SLEEVE", "READING GLOVES", "LOCKED WINDOW",
          "WHEEL MARKS", "MISSING GLOVE", "GATE PASS" },
        { "DUST OUTLINE OF THE MISSING VOLUME.",
          "LEFT READING GLOVE MISSING FROM DESK.",
          "WINDOW LOCKED, SILL DUST UNBROKEN.",
          "FRESH NARROW WHEEL MARKS ON PATH.",
          "MONOGRAM GLOVE FOUND IN THE BOOK CART.",
          "GATE PASS STAMPED 11 PM THAT NIGHT." },
        { "THE VOLUME", "THAT NIGHT", "VEX" },
        { "VOLUME ONE, FIRST PRINTING. PRICELESS TO US.",
          "I LOCKED UP AT SIX AND WENT HOME. ASK ANYONE.",
          "VEX COLLECTS. HE OFFERED GOLD FOR THAT VOLUME." },
        "VEX THE COLLECTOR",
        { { "I LEFT THE ARCHIVE AT FIVE.",
            "I NEVER WENT NEAR THE SHELF.",
            "THE WINDOW WAS OPEN WHEN I LEFT.",
            "I TOOK NOTHING BUT MY COAT.",
            "I WALKED HOME THROUGH THE GARDEN." },
          { "THE WINDOW DETAIL WAS A MISTAKE.",
            "I NEVER TOUCHED THE BOOK CART.",
            "MY GLOVES ARE BOTH AT HOME.",
            "I DID NOT RETURN THAT EVENING.",
            "THE GATE WAS LOCKED BEHIND ME." } },
        { { "AT FIVE. WHO SAW YOU LEAVE?",
            "NEVER NEAR IT. NOT EVEN TO LOOK?",
            "OPEN? ARE YOU QUITE SURE?",
            "JUST A COAT. NOTHING HEAVY?",
            "THROUGH THE GARDEN. PAST THE SHED?" },
          { "A MISTAKE. HOW MANY MORE, VEX?",
            "NEVER TOUCHED IT. NOT ONCE?",
            "BOTH GLOVES AT HOME. BOTH?",
            "NOT THAT EVENING. NOT AT ALL?",
            "LOCKED BEHIND YOU. AT FIVE?" } },
        { "OBJECTION! THE WINDOW WAS LOCKED, DUST UNBROKEN!",
          "OBJECTION! YOUR GLOVE WAS IN THE BOOK CART!" },
        { "VEX WHEELED THE VOLUME OUT IN THE CART.",
          "REN IS CLEARED. THE VOLUME COMES HOME!" },
        { 2, 2 }, { 2, 4 },
        (uint8_t)((1u << 0) | (1u << 2) | (1u << 4)),
        (uint8_t)(1u << 2),
    },
};

typedef struct {
    uint8_t phase;
    uint8_t case_idx;
    uint8_t scene;             /* 0,1 scenes; PICCO_CT_TALK talk */
    uint8_t ev_mask;
    uint8_t talk_mask;
    uint8_t stage;
    uint8_t stmt;
    uint8_t health;
    uint8_t solved_mask;
    uint8_t last_kind;         /* 0 none 1 hotspot 2 talk 3 press
                                  4 break 5 penalty 6 retry */
    uint8_t last_idx;          /* hotspot/topic/stmt index */
    uint16_t wins;
    uint16_t penalties;
    uint16_t retries;
} picco_court_t;

#define PICCO_CT_SAVE_MAX 64

static inline void picco_court_init(picco_court_t *g)
{
    memset(g, 0, sizeof(*g));
    g->phase = PICCO_CT_MENU;
    g->health = PICCO_CT_HEALTH;
}

static inline bool picco_court_unlocked(const picco_court_t *g, int idx)
{
    if (idx < 0 || idx >= PICCO_CT_CASES_N) return false;
    if (idx == 0) return true;
    return (g->solved_mask & (1u << (idx - 1))) != 0;
}

static inline bool picco_court_start(picco_court_t *g, int idx)
{
    if (!picco_court_unlocked(g, idx)) return false;
    g->case_idx = (uint8_t)idx;
    g->phase = PICCO_CT_INTRO;
    g->scene = 0;
    g->ev_mask = 0;
    g->talk_mask = 0;
    g->stage = 0;
    g->stmt = 0;
    g->health = PICCO_CT_HEALTH;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_begin(picco_court_t *g)
{
    if (g->phase != PICCO_CT_INTRO) return false;
    g->phase = PICCO_CT_INVEST;
    g->scene = 0;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_menu(picco_court_t *g)
{
    g->phase = PICCO_CT_MENU;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_scene(picco_court_t *g, int scene)
{
    if (g->phase != PICCO_CT_INVEST) return false;
    if (scene < 0 || scene > PICCO_CT_TALK) return false;
    g->scene = (uint8_t)scene;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_hotspot(picco_court_t *g, int hot)
{
    if (g->phase != PICCO_CT_INVEST) return false;
    if (g->scene >= PICCO_CT_SCENES) return false;
    if (hot < 0 || hot >= PICCO_CT_HOTSPOTS) return false;
    int ev = g->scene * PICCO_CT_HOTSPOTS + hot;
    g->ev_mask |= (uint8_t)(1u << ev);
    g->last_kind = 1;
    g->last_idx = (uint8_t)hot;
    return true;
}

static inline bool picco_court_talk(picco_court_t *g, int topic)
{
    if (g->phase != PICCO_CT_INVEST) return false;
    if (g->scene != PICCO_CT_TALK) return false;
    if (topic < 0 || topic >= PICCO_CT_TOPICS) return false;
    g->talk_mask |= (uint8_t)(1u << topic);
    g->last_kind = 2;
    g->last_idx = (uint8_t)topic;
    return true;
}

static inline int picco_court_missing(const picco_court_t *g)
{
    const picco_ct_case_t *c = &PICCO_CT_CASES[g->case_idx];
    int n = 0;
    for (int i = 0; i < PICCO_CT_EVIDENCE; i++)
        if ((c->req_ev_mask & (1u << i)) && !(g->ev_mask & (1u << i)))
            n++;
    for (int i = 0; i < PICCO_CT_TOPICS; i++)
        if ((c->req_talk_mask & (1u << i)) &&
            !(g->talk_mask & (1u << i)))
            n++;
    return n;
}

static inline bool picco_court_can_court(const picco_court_t *g)
{
    return g->phase == PICCO_CT_INVEST &&
           picco_court_missing(g) == 0;
}

static inline bool picco_court_to_court(picco_court_t *g)
{
    if (!picco_court_can_court(g)) return false;
    g->phase = PICCO_CT_COURT;
    g->stage = 0;
    g->stmt = 0;
    g->health = PICCO_CT_HEALTH;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_statement(picco_court_t *g, int stmt)
{
    if (g->phase != PICCO_CT_COURT) return false;
    if (stmt < 0 || stmt >= PICCO_CT_STMTS) return false;
    g->stmt = (uint8_t)stmt;
    g->last_kind = 0;
    return true;
}

static inline bool picco_court_press(picco_court_t *g)
{
    if (g->phase != PICCO_CT_COURT) return false;
    g->last_kind = 3;
    g->last_idx = g->stmt;
    return true;
}

/* Present evidence against the current statement. True only for
 * the stage contradiction; a collected-but-wrong present costs
 * health (out of health restarts the stage, health refilled). */
static inline bool picco_court_present(picco_court_t *g, int ev)
{
    if (g->phase != PICCO_CT_COURT) return false;
    if (ev < 0 || ev >= PICCO_CT_EVIDENCE) return false;
    if (!(g->ev_mask & (1u << ev))) return false;
    const picco_ct_case_t *c = &PICCO_CT_CASES[g->case_idx];
    if (g->stmt == c->contra_stmt[g->stage] &&
        ev == c->contra_ev[g->stage]) {
        g->last_kind = 4;
        g->last_idx = g->stage;
        g->stage++;
        g->stmt = 0;
        if (g->stage >= PICCO_CT_STAGES) {
            g->phase = PICCO_CT_VERDICT;
            if (!(g->solved_mask & (1u << g->case_idx)))
                g->wins++;
            g->solved_mask |= (uint8_t)(1u << g->case_idx);
        }
        return true;
    }
    g->penalties++;
    if (g->health > 0) g->health--;
    if (g->health == 0) {
        g->health = PICCO_CT_HEALTH;
        g->retries++;
        g->stmt = 0;
        g->last_kind = 6;
    } else {
        g->last_kind = 5;
    }
    g->last_idx = (uint8_t)ev;
    return false;
}

static inline uint32_t picco_ct_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static inline int picco_court_pack(const picco_court_t *g,
                                   uint8_t *buf, int cap)
{
    enum { LEN = 20 };
    if (cap < LEN) return -1;
    memset(buf, 0, LEN);
    buf[0] = 'C'; buf[1] = 'T'; buf[2] = 1;
    buf[3] = g->phase;
    buf[4] = g->case_idx;
    buf[5] = g->scene;
    buf[6] = g->ev_mask;
    buf[7] = g->talk_mask;
    buf[8] = g->stage;
    buf[9] = g->stmt;
    buf[10] = g->health;
    buf[11] = g->solved_mask;
    buf[12] = g->last_kind;
    buf[13] = g->last_idx;
    buf[14] = (uint8_t)(g->wins & 0xFF);
    buf[15] = (uint8_t)(g->wins >> 8);
    buf[16] = (uint8_t)(g->penalties & 0xFF);
    buf[17] = (uint8_t)(g->penalties >> 8);
    buf[18] = (uint8_t)(g->retries & 0xFF);
    buf[19] = (uint8_t)(g->retries >> 8);
    uint32_t h = picco_ct_fnv(buf, LEN);
    if (cap < LEN + 4) return -1;
    buf[LEN] = (uint8_t)h;
    buf[LEN + 1] = (uint8_t)(h >> 8);
    buf[LEN + 2] = (uint8_t)(h >> 16);
    buf[LEN + 3] = (uint8_t)(h >> 24);
    return LEN + 4;
}

static inline bool picco_court_unpack(picco_court_t *g,
                                      const uint8_t *buf, int len)
{
    enum { LEN = 20 };
    if (len != LEN + 4) return false;
    if (buf[0] != 'C' || buf[1] != 'T' || buf[2] != 1) return false;
    uint32_t h = picco_ct_fnv(buf, LEN);
    uint32_t stored = (uint32_t)buf[LEN] |
                      ((uint32_t)buf[LEN + 1] << 8) |
                      ((uint32_t)buf[LEN + 2] << 16) |
                      ((uint32_t)buf[LEN + 3] << 24);
    if (h != stored) return false;
    picco_court_t t;
    memset(&t, 0, sizeof(t));
    t.phase = buf[3];
    t.case_idx = buf[4];
    t.scene = buf[5];
    t.ev_mask = buf[6];
    t.talk_mask = buf[7];
    t.stage = buf[8];
    t.stmt = buf[9];
    t.health = buf[10];
    t.solved_mask = buf[11];
    t.last_kind = buf[12];
    t.last_idx = buf[13];
    t.wins = (uint16_t)(buf[14] | (buf[15] << 8));
    t.penalties = (uint16_t)(buf[16] | (buf[17] << 8));
    t.retries = (uint16_t)(buf[18] | (buf[19] << 8));
    if (t.phase > PICCO_CT_VERDICT) return false;
    if (t.case_idx >= PICCO_CT_CASES_N) return false;
    if (t.scene > PICCO_CT_TALK) return false;
    if (t.ev_mask & ~0x3Fu) return false;
    if (t.talk_mask & ~0x7u) return false;
    if (t.stage > PICCO_CT_STAGES) return false;
    if (t.stmt >= PICCO_CT_STMTS) return false;
    if (t.health > PICCO_CT_HEALTH) return false;
    if (t.solved_mask & ~0x7u) return false;
    if (t.last_kind > 6) return false;
    /* court/verdict saves must hold the gate evidence */
    if (t.phase == PICCO_CT_COURT || t.phase == PICCO_CT_VERDICT) {
        const picco_ct_case_t *c = &PICCO_CT_CASES[t.case_idx];
        if ((t.ev_mask & c->req_ev_mask) != c->req_ev_mask)
            return false;
        if ((t.talk_mask & c->req_talk_mask) != c->req_talk_mask)
            return false;
    }
    if (t.phase == PICCO_CT_VERDICT &&
        !(t.solved_mask & (1u << t.case_idx)))
        return false;
    *g = t;
    return true;
}

#endif /* PICCO_COURT_H */
