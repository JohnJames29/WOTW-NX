// v0.93 achievements (included by main.cpp after tournament_guest.inc).
//
// The 55 achievements of the RetroAchievements set for this game
// (retroachievements.org/game/21156, PlayStation 2 base set: titles, descriptions,
// points). RetroAchievements conditions read PS2 memory, so every condition here is
// re-derived from the Xbox game's own state. Badge images are not copied: the icons
// are the character portraits and medals from the user's installed game files.
//
// v0.95: all 55 are detected from the original game's own state (`tracked`); the stage ones
// read the arenas' hidden weapons, statuses and hazards (see achStageRound / achStageFrame).
// Progress is per save profile (achievements.dat beside the profile's difficulty.dat, atomic
// writes, checked on load).
namespace {
enum AchIcon : uint8_t { IconMedal = 255 };
struct AchDef { const char* title; const char* text; uint8_t points; uint8_t icon; bool tracked; };
constexpr unsigned kAchCount = 55;
// Character ids (front-end order): 0 TOM 1 JERRY 2 SPIKE 3 BUTCH 4 NIBBLES 5 DUCKLING
// 6 TYKE 7 EAGLE 8 MONSTER JERRY 9 ROBOT CAT 10 LION.
const AchDef kAch[kAchCount] = {
    {"THE CAT CONCERTO", "BEAT CHALLENGE MODE AS TOM.", 5, 0, true},
    {"MOUSE TROUBLE", "BEAT CHALLENGE MODE AS JERRY.", 5, 1, true},
    {"QUIET PLEASE!", "BEAT CHALLENGE MODE AS SPIKE.", 5, 2, true},
    {"CASANOVA CAT", "BEAT CHALLENGE MODE AS BUTCH.", 5, 3, true},
    {"THE MILKY WAIF", "BEAT CHALLENGE MODE AS NIBBLES.", 5, 4, true},
    {"LITTLE QUACKER", "BEAT CHALLENGE MODE AS DUCKLING.", 5, 5, true},
    {"THAT'S MY PUP!", "BEAT CHALLENGE MODE AS TYKE.", 5, 6, true},
    {"FLIRTY BIRDY", "BEAT CHALLENGE MODE AS EAGLE.", 5, 7, true},
    {"THE MANE EVENT", "BEAT CHALLENGE MODE AS LION.", 5, 10, true},
    {"I FEAR NO MAN, BUT THAT THING... NEITHER", "DEFEAT MONSTER JERRY IN CHALLENGE MODE ON HARD BEFORE HE DEVOLVES.", 10, 8, true},
    {"GIVE IT A SPIN", "DEFEAT ROBOT CAT IN CHALLENGE MODE ON HARD, KEEPING CLEAR OF HIS ROTARY ATTACK.", 10, 9, true},
    {"KING OF THE WHISKERS!", "BEAT CHALLENGE MODE WITH EVERY CHARACTER.", 25, IconMedal, true},
    {"MUSCLE BEACH TOM", "UNLOCK ALL THE COSTUMES FOR TOM.", 2, 0, true},
    {"CRUISE MOUSE", "UNLOCK ALL THE COSTUMES FOR JERRY.", 2, 1, true},
    {"HELLISH POOCH", "UNLOCK ALL THE COSTUMES FOR SPIKE.", 2, 2, true},
    {"TRAP HAPPY", "UNLOCK ALL THE COSTUMES FOR BUTCH.", 2, 3, true},
    {"THE TWO MOUSEKETEERS", "UNLOCK ALL THE COSTUMES FOR NIBBLES.", 2, 4, true},
    {"SNOWBODY LOVES ME", "UNLOCK ALL THE COSTUMES FOR DUCKLING.", 2, 5, true},
    {"YOLK'S ON YOU", "POISON AN OPPONENT UNTIL KNOCKOUT IN A FRIDGE TOO FAR WITH ITS SPECIAL WEAPON.", 5, IconMedal, true},
    {"STABOTAGE COMPLETED - GHOST IS CLEAR", "DEFEAT AN OPPONENT IN HAUNTED MOUSE WITH A 3-HIT COMBO OF ITS SPECIAL WEAPON.", 10, IconMedal, true},
    {"ACCIDENTS WHEEL HAPPEN", "DEFEAT AN OPPONENT IN SCRAP YARD SCRAPE UP WITH ITS SPECIAL WEAPON.", 3, IconMedal, true},
    {"SORRY FOR THE INKONVENIENCE", "DEFEAT AN OPPONENT IN THAT SINKING FELINE WITH ITS SPECIAL WEAPON.", 5, IconMedal, true},
    {"FROST COME, FROST SERVED", "FREEZE AN OPPONENT UNTIL KNOCKOUT IN SNOW FIGHT WITH ITS SPECIAL WEAPON.", 5, IconMedal, true},
    {"MARK MY SWORDS!", "DEFEAT AN OPPONENT IN LUNCHEONS AND DRAGONS WITH A 3-HIT COMBO OF ITS SPECIAL WEAPON.", 3, IconMedal, true},
    {"EELECTRIC SHOCK!", "DEFEAT AN OPPONENT IN PAWS WITH ITS SPECIAL WEAPON.", 3, IconMedal, true},
    {"YOU REALLY BLEW THIS ONE", "DEFEAT AN OPPONENT IN TOWERING INFURNO WITH A PERFECT HIT OF ITS SPECIAL WEAPON.", 5, IconMedal, true},
    {"THAT HERTZ!", "DEFEAT AN OPPONENT IN FRANKENMOUSE WITH ITS SPECIAL WEAPON OR A STAGE HAZARD.", 5, IconMedal, true},
    {"THIS MATCH ONLY SPARKS 10 SECONDS OF FLAME", "DEFEAT AN OPPONENT IN UNFURGIVEN WITH ITS SPECIAL WEAPON.", 3, IconMedal, true},
    {"HONEY, BEEHAVE!", "CALL THE BEES IN CIAO MEOW WITH ITS SPECIAL WEAPON AND LET THEM DEFEAT YOUR OPPONENT.", 10, IconMedal, true},
    {"G.O.O.D. BOYS", "TAG: WIN AS TOM & BUTCH VS JERRY & NIBBLES IN A FRIDGE TOO FAR LEAVING THE MAP INTACT.", 5, 0, true},
    {"DYNAMIC BEAT UP", "WIN AS LION VS MONSTER JERRY IN HAUNTED MOUSE WITHOUT REPEATING ANY ATTACK.", 10, 10, true},
    {"I'VE GOT A BIG CRUSH ON YOU", "GET THE OPPONENT INSIDE THE CRUSHA FOUR TIMES IN ONE ROUND OF SCRAP YARD SCRAPE UP.", 5, IconMedal, true},
    {"CRUISIN' FOR A BRUISIN'", "WIN AS TOM VS JERRY IN THAT SINKING FELINE ONLY WITH ITEMS THE CPU THROWS AT YOU.", 25, 0, true},
    {"SNOWBALL FIGHT GONE WRONG", "WIN AS JERRY VS DUCKLING IN SNOW FIGHT ONLY BY THROWING ITEMS.", 5, 1, true},
    {"TOUCHE, PUSSY CAT", "WIN AS TOM VS NIBBLES IN LUNCHEONS AND DRAGONS ATTACKING ONLY WITH MELEE WEAPONS.", 5, 0, true},
    {"BLACK CAT BOSSA NOVA", "WIN AS BUTCH VS TOM IN PAWS WITHOUT THE BERSERK BAR REACHING 100%.", 10, 3, true},
    {"SOLID", "GET THE OPPONENT STUCK IN THE CEMENT IN TOWERING INFURNO ON HARD.", 3, IconMedal, true},
    {"ME, MYSELF, AND I", "TAG: WIN AS TOM & ROBOT CAT VS JERRY & MONSTER JERRY IN FRANKENMOUSE, SWITCHING EVERY 10 S.", 10, 9, true},
    {"NOWHERE TO HIDE", "TAG: WIN A ROUND IN UNFURGIVEN WITHOUT LETTING THE CPU SWITCH CHARACTERS.", 5, IconMedal, true},
    {"THE TORTOISE AND THE HARE: REIMAGINED", "TAG: WIN AS EAGLE & BUTCH VS NIBBLES & DUCKLING IN CIAO MEOW ATTACKING ONLY IN BERSERK.", 5, 7, true},
    {"BLUE CAT BLUES", "BEAT CHALLENGE MODE AS TOM IN 3:30 OR LESS (HARD, UNLIMITED TIME).", 10, 0, true},
    {"DR. JEKYLL AND MR. MOUSE", "BEAT CHALLENGE MODE AS JERRY IN 3:55 OR LESS (HARD, UNLIMITED TIME).", 10, 1, true},
    {"NO BONES ABOUT IT", "BEAT CHALLENGE MODE AS SPIKE IN 3:15 OR LESS (HARD, UNLIMITED TIME).", 10, 2, true},
    {"QUICK AND PLEASANT BUTCHER", "BEAT CHALLENGE MODE AS BUTCH IN 3:25 OR LESS (HARD, UNLIMITED TIME).", 10, 3, true},
    {"NO NAPPIES ZONE", "BEAT CHALLENGE MODE AS NIBBLES IN 4:30 OR LESS (HARD, UNLIMITED TIME).", 10, 4, true},
    {"WITHOUT FEATHER ADO...", "BEAT CHALLENGE MODE AS DUCKLING IN 4:10 OR LESS (HARD, UNLIMITED TIME).", 10, 5, true},
    {"HOUNDED ON A SILVER PLATTER", "BEAT CHALLENGE MODE AS TYKE IN 4:15 OR LESS (HARD, UNLIMITED TIME).", 10, 6, true},
    {"EVERY CHICK IN THE BOOK", "BEAT CHALLENGE MODE AS EAGLE IN 2:35 OR LESS (HARD, UNLIMITED TIME).", 10, 7, true},
    {"RACE COLORED LION", "BEAT CHALLENGE MODE AS LION IN 3:40 OR LESS (HARD, UNLIMITED TIME).", 10, 10, true},
    {"THE TIME IS MEOW", "TAG: DEFEAT JERRY & MONSTER JERRY IN HAUNTED MOUSE IN 2:00 OR LESS USING ONLY ROBOT CAT.", 25, 9, true},
    {"POOR FRAGILE THINGIES...", "TAG: DEFEAT TOM & BUTCH IN FRANKENMOUSE IN 0:30 OR LESS USING ONLY MONSTER JERRY.", 10, 8, true},
    {"PURRFECT!", "WIN A ROUND WITH A PURRFECT SCORE.", 2, IconMedal, true},
    {"CAN'T GET ANY MORE PURRFECT THAN THIS!", "WIN A ROUND WITH A PURRFECT SCORE WITHOUT HEALING (HARD, CPU MAX POWER, NOT ROBOT CAT).", 5, IconMedal, true},
    {"FLASKTASTROPHE", "CHALLENGE: DEVOLVE MONSTER JERRY WITH THE KJELDAHL FLASK IN THE FIRST 5 SECONDS.", 2, 8, true},
    {"COMPULSIVE UNLOCKING DISORDER", "UNLOCK FOUR COSTUMES DURING THE SAME ROUND.", 10, IconMedal, true},
};
// Challenge characters -> their achievements (ids are 0-based indexes into kAch)
constexpr uint8_t kChallengeChar[9] = {0, 1, 2, 3, 4, 5, 6, 7, 10};
constexpr uint16_t kChallengeSeconds[9] = {210, 235, 195, 205, 270, 250, 255, 155, 220};
constexpr uint8_t kCostumeTotal[6] = {5, 5, 3, 3, 3, 3};   // Tom .. Duckling (original full-unlock table 0x16A058)
struct Achievements {
    bool loaded = false; int profile = -1; uint64_t bits = 0;
    uint64_t cheatBits = 0;   // v0.94: unlocked through an original cheat code (shown as UNLOCKED (CHEAT))
    // pop-up queue
    uint8_t queue[8]{}; unsigned queued = 0; uint32_t shownSince = 0; bool showing = false;
    // Challenge timing (from the main menu's Challenge choice to the final win)
    bool challenge = false, challengeHard = true, challengeUnlimited = true; uint32_t challengeFrames = 0; uint64_t lastEpoch = 0;
    // costumes
    uint32_t nextCostumeCheck = 0; int roundCostumes = -1; uint64_t roundMark = ~0ull; int costumeTotal = -1, costumeBase = -1; uint32_t costumeSince = 0, fightFrame = 0;
    // achievements page (opened from the game's OPTIONS screen)
    unsigned selected = 0; bool pageOpen = false; uint64_t previous = 0; tj::platform::MenuMotion motion;
    // save-profile progress recognised once per profile load (one summary pop-up)
    bool retroDone = false; uint32_t menuSince = 0; unsigned retroCount = 0;
    uint8_t summaries[8]{}; unsigned summaryCount = 0;   // counts of the queued summary pop-ups
    char optionsLabel[48]{};
} gAch;

std::string achPath() { auto root = gProfiles.SaveDirectory(gProfiles.Active()); return root.substr(0, root.size() - 7) + "/achievements.dat"; }
uint64_t achHash(const uint8_t* p, size_t n) { uint64_t h = 1469598103934665603ull; while (n--) { h ^= *p++; h *= 1099511628211ull; } return h; }
unsigned achUnlockedCount() { return (unsigned)__builtin_popcountll(gAch.bits); }
unsigned achPoints(bool unlockedOnly) { unsigned p = 0; for (unsigned i = 0; i < kAchCount; ++i) if (!unlockedOnly || (gAch.bits >> i & 1)) p += kAch[i].points; return p; }
bool achSave() {
    if (gProfiles.Active() < 0) return false;
    // bytes 16..23 (v0.94): the cheat marks; inside the checked range, ignored by v0.93
    uint8_t b[32]{}; std::memcpy(b, "WAC1", 4); b[4] = 1; b[5] = (uint8_t)kAchCount; std::memcpy(b + 8, &gAch.bits, 8);
    const uint64_t cheat = gAch.cheatBits & gAch.bits; std::memcpy(b + 16, &cheat, 8);
    const uint64_t h = achHash(b, 24); std::memcpy(b + 24, &h, 8);
    return tj::platform::AtomicWriteFile(achPath(), b, sizeof b);
}
}  // namespace

// Profile selected: load its progress (absent or damaged file: nothing unlocked yet;
// a damaged file is left in place, the next unlock writes a fresh one).
static void achievementsLoadProfile() {
    gAch = Achievements{}; gAch.profile = gProfiles.Active(); if (gAch.profile < 0) return;
    const auto path = achPath(); tj::platform::RecoverAtomicFile(path); bool ok = false;
    for (const auto& p : {path, path + ".previous"}) {
        uint8_t b[33]{}; FILE* f = std::fopen(p.c_str(), "rb"); if (!f) continue;
        const size_t n = std::fread(b, 1, sizeof b, f); std::fclose(f);
        uint64_t h = 0; if (n == 32) std::memcpy(&h, b + 24, 8);
        if (n == 32 && !std::memcmp(b, "WAC1", 4) && b[4] == 1 && b[5] == kAchCount && h == achHash(b, 24)) { std::memcpy(&gAch.bits, b + 8, 8); gAch.bits &= (1ull << kAchCount) - 1;
            std::memcpy(&gAch.cheatBits, b + 16, 8); gAch.cheatBits &= gAch.bits; ok = true; break; }
    }
    gAch.loaded = true;
    std::printf("[achievements] profile=%d loaded=%u unlocked=%u/%u points=%u/%u viaCheat=%u\n", gAch.profile + 1, ok, achUnlockedCount(), kAchCount, achPoints(true), achPoints(false),
                (unsigned)__builtin_popcountll(gAch.cheatBits));
}
constexpr uint8_t kAchSummary = 0xFF;   // pop-up: "n achievements recognised from your save"
static void achUnlock(unsigned id, const char* why, bool quiet = false, bool cheat = false) {
    if (id >= kAchCount || !gAch.loaded || gProfiles.Active() != gAch.profile || (gAch.bits >> id & 1)) return;
    gAch.bits |= 1ull << id; if (cheat) gAch.cheatBits |= 1ull << id; const bool saved = achSave();
    if (quiet) ++gAch.retroCount; else if (gAch.queued < 8) gAch.queue[gAch.queued++] = (uint8_t)id;
    std::printf("[achievements] f=%u unlocked #%u \"%s\" points=%u (%s) saved=%u total=%u/%u\n", gSwapCount, id + 1, kAch[id].title, kAch[id].points, why, saved, achUnlockedCount(), kAchCount);
    if (id < 9) {   // King of the Whiskers: every Challenge character
        bool all = true; for (unsigned k = 0; k < 9; ++k) all &= (gAch.bits >> k & 1) != 0; if (all) achUnlock(11, "every challenge character", quiet);
    }
}
// Main-menu Challenge choice (H_ChallengeEntry): the run's clock starts.
static void achChallengeEntry() {
    gAch.challenge = true; gAch.challengeHard = true; gAch.challengeUnlimited = true; gAch.challengeFrames = 0; gAch.lastEpoch = 0;
}
// Each match being built (H_DifficultyMatchSync): the run must stay on Hard (or
// EXTREME/UNFAIR) with unlimited time to count for the timed achievements.
static void achMatchBuilt(unsigned difficulty) {
    if (!gAch.challenge) return;
    gAch.challengeHard &= difficulty >= 2;
    gAch.challengeUnlimited &= featureRead<uint32_t>(0x16A264, 0) == 0xFFFFFFFFu;
}
// Original Challenge progress (0x2DE50, final stage branch at 0x2DEAB): `character`
// has beaten Challenge mode.
static void achChallengeWon(unsigned character) {
    unsigned k = 0; while (k < 9 && kChallengeChar[k] != character) ++k;
    std::printf("[achievements] f=%u challenge complete character=%u run=%u seconds=%.1f hard=%u unlimited=%u\n", gSwapCount, character, gAch.challenge,
                gAch.challengeFrames / 60.0, gAch.challengeHard, gAch.challengeUnlimited);
    if (k >= 9) return;
    achUnlock(k, "challenge complete");
    if (gAch.challenge && gAch.challengeHard && gAch.challengeUnlimited && gAch.challengeFrames <= kChallengeSeconds[k] * 60u) achUnlock(40 + k, "timed challenge");
    gAch.challenge = false;
}
// ---- v0.94: gameplay achievements ----------------------------------------------------
// One tracker per match (gMatchEpoch) and round (gRoundResets). Everything is read from
// the original game's own state, checked against the supported XBE:
//  match   front end (master+0x4D4): mode family +0x502 (0 Challenge, 4 Quick Game),
//          Challenge stage kind +0x503 (2 = the Monster Jerry stage, 0x1D758), arena +0x501,
//          original Classic tournament +0x508, tag match +0x507 (the commit sets it for the
//          setup's TAG type, 0x26143); time limit 0x16A264 (-1 = unlimited).
//  round   master+0x1C919: set when a round is decided (0x45FF2), cleared when the next
//          round is set up (0x18A50); a tag fighter's health resets when it first tags in,
//          so health resets do not mark rounds.
//  fighter master+0x4E0 + i*0x7080: team +0x701C, member +0x701D, character +0x701F
//          (fighter init 0x40B10), CPU +0x7074, held item +0x556F (0x63 none), action
//          +0x5510, berserk bar +0x5590 (capped at 100, 0x45AB4) and berserk +0x5594.
//  power   front-end team record +0x4A4 + team*0x17: SET POWER of each member at +4+member
//          (0..5; the fighter's stats move (100-base)*power/6 towards 100 at 0x40C2C, so
//          5 = six bolts = "max power", 0 = one bolt = "min power").
//  devolve 0x15C47C4: Monster Jerry devolves (flask hit 0x3F437, berserk end 0x458DA,
//          countdown 0x4A708); cleared at the start of the stage (0x3A07B).
// Hits are classified by the original damage call site (H_CombatDamage): fighter strike
// 0x3ACCA (armed when the striker holds an item), thrown/projectile object 0x3F668/0x3F688/
// 0x3FFBC/0x4001F (owned object), thrown fighter 0x40A7D, status damage 0x41B75.
enum AchHit : uint8_t { HitStrike, HitArmed, HitThrown, HitFighterThrow, HitStatus, HitKinds };
struct AchLast { uint32_t frame = 0, caller = 0; int8_t attacker = -1, item = -1, effect = -1, column = -1, special = -1; uint8_t kind = 255, chain = 0; bool blast = false; };
struct AchFighterInfo { bool used = false, human = false; uint8_t team = 255, member = 0, character = 255, power = 255; };
struct AchTracker {
    uint64_t epoch = ~0ull; bool valid = false;
    uint8_t family = 255, stage = 0, arena = 255, type = 0, count = 0; bool tournament = false, unlimited = false; unsigned difficulty = 0;
    AchFighterInfo f[4];
    // round
    bool live = false, decided = false, devolved = false, intro = false; uint32_t frames = 0, roundSince = 0, roundNumber = 0;
    bool full[4]{}, hurt[4]{}, fullRage[4]{}, repeat[4]{}, rotaryHit[4]{}; uint8_t action[4]{}; float clock[4]{}; uint8_t used[4][32]{};   // attack ids used (bitset)
    uint16_t dealt[4][HitKinds]{}, dealtCalm[4]{};
    // tag: per team, the member fighter on stage, since when, the longest stint, switches, fighters used
    int8_t onStage[4]{-1, -1, -1, -1}; uint32_t stint[4]{}, longest[4]{}; uint8_t switches[4]{}, usedMask[4]{};
    // v0.95: the last damage each fighter took (the blow that knocked it out when the round
    // ends with it at 0 health), special-weapon combos, statuses and stage events
    AchLast last[4];
    uint8_t chain[4][4]{}; int8_t chainColumn[4][4]{}; uint32_t chainFrame[4][4]{};   // [attacker][victim]: special-weapon strike combo
    bool cpuThrown[50]{}; uint32_t objDesc[50]{}; uint8_t heldPrev[4]{0x63, 0x63, 0x63, 0x63}; bool itemsBad = false; uint16_t itemsGood = 0;   // #33
    int8_t poisonBy[4]{-1, -1, -1, -1}, freezeBy[4]{-1, -1, -1, -1}, burnItemBy[4]{-1, -1, -1, -1}, beesBy = -1;
    int8_t specialBy[4]{-1, -1, -1, -1}; uint32_t specialFrame[4]{};                    // last effect-17 hit (special status)
    bool frozen[4]{}; uint8_t crushIn[4]{}, crushes[4]{}, stuck[4]{}, stuckCount[4]{}; uint16_t mapDestroyed = 0; bool mapRead = false;
    int8_t hiveBy[4]{-1, -1, -1, -1}; int8_t beesCarrier = -1; uint32_t beesCallFrame = 0; uint8_t beeState = 0;   // #29
    unsigned logs = 0;
} gAchMatch;
static bool achVerbose() {
#if defined(TJ_HARNESS)
    static int v = -1; if (v < 0) v = getenv("HARNESS_ACHLOG") ? 1 : 0; return v == 1;
#else
    return false;
#endif
}
static bool achHumanAt(unsigned i) { const auto& t = gAchMatch; return i < t.count && t.f[i].used && t.f[i].human; }
// Fighter on stage: the original's own test (time-up average 0x41EE0, tag teams): +0x7023 == 1.
static bool achOnStage(uint32_t fighter) { return featureRead<uint8_t>(fighter + 0x7023) == 1; }
static void achReadMatch() {
    auto& t = gAchMatch; t = AchTracker{}; t.epoch = gMatchEpoch;
    const uint32_t m = featureMaster(), fe = m ? featureRead<uint32_t>(m + 0x4D4) : 0; if (!fe) return;
    t.family = featureRead<uint8_t>(fe + 0x502, 255); t.stage = featureRead<uint8_t>(fe + 0x503); t.arena = featureRead<uint8_t>(fe + 0x501, 255);
    t.tournament = featureRead<uint8_t>(fe + 0x508) != 0 || gTour.phase == TPh_Live;
    t.type = featureRead<uint8_t>(fe + 0x507) == 1 ? 2 : 0;   // tag flag written by the Quick Game commit (0x26143)
    t.unlimited = featureRead<uint32_t>(0x16A264, 0) == 0xFFFFFFFFu; t.difficulty = gMatchDifficulty;
    t.count = (uint8_t)std::min<unsigned>(featureRead<uint8_t>(m + 0x1C8E4), 4);
    for (unsigned i = 0; i < t.count; ++i) { const uint32_t a = m + 0x4E0 + i * 0x7080; auto& x = t.f[i];
        x.team = featureRead<uint8_t>(a + 0x701C, 255); x.member = featureRead<uint8_t>(a + 0x701D); x.character = featureRead<uint8_t>(a + 0x701F, 255);
        x.human = !isCpuFighter(a); x.used = x.team < 4 && x.member < 3 && x.character < 11;
        x.power = x.used ? featureRead<uint8_t>(fe + 0x4A4 + x.team * 0x17 + 4 + x.member, 255) : 255; }
    t.valid = t.family != 255 && t.count >= 2;
    std::printf("[achievements] f=%u match epoch=%llu mode=%s stage=%u arena=%u type=%u difficulty=%u unlimited=%u fighters=", gSwapCount, (unsigned long long)t.epoch,
                t.family == 0 ? "challenge" : t.tournament ? "tournament" : t.family == 4 ? "versus" : "other", t.stage, t.arena, t.type, t.difficulty, t.unlimited);
    for (unsigned i = 0; i < t.count; ++i) std::printf("%s%u:t%u/m%u/c%u/p%u/%s", i ? " " : "", i, t.f[i].team, t.f[i].member, t.f[i].character, t.f[i].power, t.f[i].human ? "human" : "cpu");
    std::printf("\n");
}
static void achRoundStart() {
    auto& t = gAchMatch; const uint32_t m = featureMaster();
    t.live = true; t.decided = false; t.intro = false; ++t.roundNumber; t.devolved = featureRead<uint8_t>(0x15C47C4) != 0; t.frames = 0; t.roundSince = gSwapCount;
    std::memset(t.full, 0, sizeof t.full); std::memset(t.rotaryHit, 0, sizeof t.rotaryHit); std::memset(t.hurt, 0, sizeof t.hurt); std::memset(t.fullRage, 0, sizeof t.fullRage); std::memset(t.repeat, 0, sizeof t.repeat);
    std::memset(t.action, 0, sizeof t.action); std::memset(t.used, 0, sizeof t.used); std::memset(t.dealt, 0, sizeof t.dealt); std::memset(t.dealtCalm, 0, sizeof t.dealtCalm);
    for (unsigned k = 0; k < 4; ++k) { t.onStage[k] = -1; t.stint[k] = t.longest[k] = 0; t.switches[k] = t.usedMask[k] = 0; t.clock[k] = 0; }
    for (unsigned k = 0; k < 4; ++k) { t.last[k] = AchLast{}; t.poisonBy[k] = t.freezeBy[k] = t.burnItemBy[k] = t.specialBy[k] = -1; t.specialFrame[k] = 0;
        t.frozen[k] = false; t.crushIn[k] = t.crushes[k] = t.stuck[k] = t.stuckCount[k] = 0; }
    std::memset(t.chain, 0, sizeof t.chain); t.beesBy = -1; t.mapDestroyed = 0; t.mapRead = false;
    for (auto& v : t.hiveBy) v = -1; t.beesCarrier = -1; t.beesCallFrame = 0; t.beeState = 0;
    std::memset(t.cpuThrown, 0, sizeof t.cpuThrown); std::memset(t.objDesc, 0, sizeof t.objDesc); std::memset(t.heldPrev, 0x63, sizeof t.heldPrev); t.itemsBad = false; t.itemsGood = 0;
    (void)m;
}
static bool achStageEventRules(unsigned victim);
// v0.95: per frame, the states the stage achievements read (the original's own fields):
//  - status 2 over (0x7008 back to 0x63): the special weapon's poison/burning credit ends;
//  - Snow Fight: the freeze is fighter flag 0x4000 (+0x7068, set by 0x3B1A0; it drains health
//    at 0x43C9C until it thaws); credited to the special-weapon hit that started it;
//  - Scrap Yard: the Crusha (level object master+0x1C8F0, Scrap class 0x699C0): +0xC0A+i is
//    set while fighter i is inside it (0x69ACA/0x69C98) and read when it crushes (0x69DB7);
//  - A Fridge Too Far: destroyed map parts, the destructibles manager objmgr+0x145C
//    (0x36A70: count +0x474, destroyed +0x476, reset each round at 0x36CC0; all destroyed =
//    MAP DESTROYED, 0x3701C).
static void achStageFrame(uint32_t m) {
    auto& t = gAchMatch;
    const uint32_t level = featureRead<uint32_t>(m + 0x1C8F0), world = featureRead<uint32_t>(m + 0x1C8EC);
    for (unsigned i = 0; i < t.count; ++i) { if (!t.f[i].used) continue; const uint32_t a = m + 0x4E0 + i * 0x7080;
        if (featureRead<uint8_t>(a + 0x7008, 0x63) != 2) t.poisonBy[i] = t.burnItemBy[i] = -1;
        if (t.arena == 4) { const bool frozen = (featureRead<uint32_t>(a + 0x7068) & 0x4000) != 0;
            if (frozen && !t.frozen[i]) { t.freezeBy[i] = t.specialBy[i] >= 0 && t.specialFrame[i] + 3 >= gSwapCount ? t.specialBy[i] : -1;
                if (achVerbose()) std::printf("[ach-stage] f=%u fighter=%u frozen by=%d\n", gSwapCount, i, t.freezeBy[i]); }
            if (!frozen) t.freezeBy[i] = -1; t.frozen[i] = frozen; }
        if (t.arena == 2 && level) { const uint8_t in = featureRead<uint8_t>(level + 0xC0A + i);
            if (in && !t.crushIn[i] && t.crushes[i] < 255) { ++t.crushes[i]; std::printf("[achievements] f=%u fighter=%u inside the crusha (%u this round)\n", gSwapCount, i, t.crushes[i]);
                if (t.crushes[i] >= 4 && achStageEventRules(i)) achUnlock(31, "opponent inside the crusha 4 times"); }
            t.crushIn[i] = in; }
    }
    // #33: every object the CPU throws (class +0x1408 = 6 in flight, thrower +0x1409 when
    // +0x140E is not 0x63) is remembered until its slot holds another object; what a human
    // grabs (+0x556F) must be one of them
    if (t.arena == 3 && t.family == 4 && world) {
        for (unsigned k = 0; k < 50; ++k) { const uint32_t o = world + 0x2068 + k * 0x1414; const uint32_t ds = featureRead<uint32_t>(o + 0x13F8); const uint8_t cls = featureRead<uint8_t>(o + 0x1408);
            if (ds != t.objDesc[k] || cls == 0) { t.cpuThrown[k] = false; t.objDesc[k] = ds; }
            if (cls == 6 && featureRead<uint8_t>(o + 0x140E, 0x63) != 0x63) { const uint8_t by = featureRead<uint8_t>(o + 0x1409, 255); if (by < t.count && t.f[by].used && !t.f[by].human) t.cpuThrown[k] = true; } }
        for (unsigned i = 0; i < t.count; ++i) { if (!t.f[i].used || !t.f[i].human) continue; const uint8_t held = featureRead<uint8_t>(m + 0x4E0 + i * 0x7080 + 0x556F, 0x63);
            if (held != t.heldPrev[i] && held < 50) { if (!t.cpuThrown[held]) t.itemsBad = true;
                if (achVerbose()) std::printf("[ach-stage] f=%u human %u grabbed slot %u thrown-by-cpu=%u\n", gSwapCount, i, held, t.cpuThrown[held]); }
            t.heldPrev[i] = held; }
    }
    // #29: the bees start (Ciao Meow class +0xF48 becomes 2) right after a beehive came off a
    // fighter (H_BeesCalled): they were called by whoever stuck that hive on it
    if (t.arena == 11 && level) { const uint8_t st = featureRead<uint8_t>(level + 0xF48);
        if (st == 2 && t.beeState != 2) { t.beesBy = t.beesCarrier >= 0 && t.beesCallFrame + 2 >= gSwapCount ? t.hiveBy[t.beesCarrier] : -1;
            if (achVerbose() || t.beesBy >= 0) std::printf("[achievements] f=%u bees out, called by=%d (hive on fighter %d)\n", gSwapCount, t.beesBy, t.beesCarrier); }
        t.beeState = st; }
    if (t.arena == 0 && world) { const uint8_t parts = featureRead<uint8_t>(world + 0x145C + 0x474), gone = featureRead<uint8_t>(world + 0x145C + 0x476);
        if (!t.mapRead) { t.mapRead = true; if (achVerbose()) std::printf("[ach-stage] f=%u fridge map parts=%u destroyed=%u\n", gSwapCount, parts, gone); }
        if (gone > t.mapDestroyed) { t.mapDestroyed = gone; if (achVerbose()) std::printf("[ach-stage] f=%u fridge map part destroyed (%u of %u)\n", gSwapCount, gone, parts); } }
}
// Per presented match frame.
static void achTrackFrame() {
    auto& t = gAchMatch;
    if (!gMatchReady || featureScreen() >= 0) return;
    if (t.epoch != gMatchEpoch) achReadMatch();
    if (!t.valid) return;
    const uint32_t m = featureMaster(); if (!m) return;
    const bool over = featureRead<uint8_t>(m + 0x1C919, 1) != 0;
    if (over) { t.live = false; return; }
    if (!t.live) achRoundStart();
    if (t.decided) return;
    // round clock: master+0x1C90C is set by the round set-up (0x18A43) and cleared when the
    // fight starts after the READY/FIGHT introduction; the clock counts the fight only
    if (featureRead<uint8_t>(m + 0x1C90C)) { t.frames = 0; t.intro = true; return; }
    ++t.frames;
    if (featureRead<uint8_t>(0x15C47C4)) t.devolved = true;
    int stage[4] = {-1, -1, -1, -1};
    for (unsigned i = 0; i < t.count; ++i) { if (!t.f[i].used) continue; const uint32_t a = m + 0x4E0 + i * 0x7080;
        if (achOnStage(a) && t.f[i].team < 4 && stage[t.f[i].team] < 0) stage[t.f[i].team] = (int)i;
        // hurt: below its maximum after having been at it this round (the round set-up and
        // a tag fighter's entry start from 0 / a reset)
        if (!gFeatureFighters[i].pending) { const float hp = featureRead<float>(a + 0x559C, 0.f), top = gFeatureFighters[i].maxHealth;
            if (hp >= top - .001f) t.full[i] = true; else if (t.full[i]) t.hurt[i] = true; }
        if (featureRead<uint8_t>(a + 0x5594) || featureRead<float>(a + 0x5590, 0.f) >= 100.f) t.fullRage[i] = true;
        // attacks: a new attack action (original attack class 1..18, table 0x172D00), or the
        // same attack restarted (its animation clock went back)
        const uint8_t action = featureRead<uint8_t>(a + 0x5510); const float clock = featureRead<float>(a + 0x868 + 0x4C90, 0.f);
        const uint8_t cls = action < 0x4C ? featureRead<uint8_t>(0x172D00 + action * 14 + 11) : 0;
        if (cls > 0 && cls < 19 && (action != t.action[i] || clock + .05f < t.clock[i])) {
            if (t.used[i][action >> 3] >> (action & 7) & 1) t.repeat[i] = true; t.used[i][action >> 3] |= (uint8_t)(1u << (action & 7)); }
        t.action[i] = action; t.clock[i] = clock;
    }
    achStageFrame(m);
    for (unsigned k = 0; k < 4; ++k) { if (stage[k] < 0) continue;
        if (stage[k] != t.onStage[k]) { if (t.onStage[k] >= 0) ++t.switches[k]; t.onStage[k] = (int8_t)stage[k]; t.stint[k] = 0; t.usedMask[k] |= (uint8_t)(1u << stage[k]); }
        if (++t.stint[k] > t.longest[k]) t.longest[k] = t.stint[k]; }
    if (achVerbose() && (t.frames % 60) == 1) { uint8_t b[0x50]{}; probeGuest(m + 0x1C8E0, b, sizeof b); std::string hex; char x[4];
        for (unsigned k = 0; k < sizeof b; ++k) { std::snprintf(x, sizeof x, "%02x", b[k]); hex += x; } std::printf("[ach-trace] f=%u master1C8E0=%s\n", gSwapCount, hex.c_str()); }
    if (achVerbose() && (t.frames % 60) == 1)
        for (unsigned i = 0; i < t.count; ++i) { const uint32_t a = m + 0x4E0 + i * 0x7080;
            std::printf("[ach-trace] f=%u round=%u i=%u stage=%u/%u flags=%08X action=%u hp=%.1f rage=%.1f/%u item=%u devolve=%u\n", gSwapCount, t.frames, i,
                        featureRead<uint8_t>(a + 0x7023), featureRead<uint8_t>(a + 0x7024), featureRead<uint32_t>(a + 0x7068), featureRead<uint8_t>(a + 0x5510),
                        featureRead<float>(a + 0x559C), featureRead<float>(a + 0x5590), featureRead<uint8_t>(a + 0x5594), featureRead<uint8_t>(a + 0x556F), featureRead<uint8_t>(0x15C47C4)); }
}
// The arenas' hidden ("special") weapons: descriptor kind per arena (descriptor +0x6A set:
// spawned only after MAP DESTROYED, 0x316C1/0x3705D). 0 A Fridge Too Far: rotten egg carton,
// 1 Haunted Mouse: pirate sword, 2 Scrap Yard: hammer, 3 That Sinking Feline: octopus,
// 4 Snow Fight: frozen barrel, 5 Luncheons and Dragons: sword, 6 Paws: electric eel,
// 7 Towering Infurno: dynamite, 8 Frankenmouse: electric bomb, 9 Unfurgiven: branding iron,
// 11 Ciao Meow: beehive; Raging Mouse and Some Like It Hotter have none.
constexpr int8_t kSpecialWeapon[13] = {7, 5, 8, 5, 0, 11, 12, 6, 9, 8, -1, 0, -1};
static int achArena() { return gAchMatch.valid ? gAchMatch.arena : -1; }
static bool achIsSpecial(int item) { const int a = achArena(); return a >= 0 && a < 13 && item >= 0 && item == kSpecialWeapon[a]; }
static void achCpuItemsHit(const AchDmg& d);
static bool achStageEventRules(unsigned victim);
// H_CombatDamage (every hit while a match runs).
static void achDamage(const AchDmg& d) {
    auto& t = gAchMatch; const int attacker = d.attacker, victim = d.victim; const unsigned kind = d.kind; const float amount = d.amount;
    if (!t.valid || !t.live || t.decided || victim < 0 || victim >= 4 || !(amount > 0)) return;
    // the blow each fighter took last (the knockout blow when the round ends with it at 0)
    AchLast& L = t.last[victim]; L = AchLast{}; L.frame = gSwapCount; L.caller = d.caller; L.attacker = (int8_t)attacker; L.item = (int8_t)d.item;
    L.effect = (int8_t)d.effect; L.column = (int8_t)d.column; L.kind = (uint8_t)kind; L.blast = d.blast;
    // a special weapon's status draining the victim is credited to it: the poison drain
    // 0x41B75 of the rotten eggs, the burning of the branding iron, the freeze drain 0x43CA1
    // of the frozen barrel ("until knockout": the status itself ends the round)
    if (d.caller == 0x41B75) L.special = t.arena == 0 ? t.poisonBy[victim] : t.arena == 9 ? t.burnItemBy[victim] : -1;
    if (t.arena == 4 && t.frozen[victim] && d.caller == 0x43CA1) L.special = t.freezeBy[victim];   // the freeze's own drain (0x43C9C)
    if (attacker >= 0 && attacker < 4 && t.f[attacker].human) achCpuItemsHit(d);
    // special-weapon combos (#20, #24): consecutive strikes with the stage's special weapon
    // on the same victim, each within 3 s of the previous one, nothing else landed by the
    // attacker in between and no hit back from the victim (the sword's original chain is
    // actions 36/37/38, strike columns 0/1/2; the pirate sword knocks back on every column of
    // its effect row 0x173A88, so its three hits are rarely a single uninterrupted chain)
    if (attacker >= 0 && attacker < 4) {
        uint8_t& c = t.chain[attacker][victim];
        if (kind == HitArmed && achIsSpecial(d.item)) {
            c = c > 0 && gSwapCount - t.chainFrame[attacker][victim] <= 180 ? (uint8_t)std::min(c + 1, 250) : 1;
            t.chainColumn[attacker][victim] = (int8_t)d.column; t.chainFrame[attacker][victim] = gSwapCount; L.chain = c;
        } else c = 0;
        t.chain[victim][attacker] = 0;   // the victim's own chain on the attacker is broken
    }
    // a special-weapon hit: the status its request bits start on the victim's next step is
    // credited to it (rotten eggs, effect 17 -> poison 0x3BA83, status 2 for 10 s; frozen
    // barrel, effect 17 -> freeze 0x3B1A0, flag 0x4000; branding iron, effect 5 -> burning)
    if (achIsSpecial(d.item)) { t.specialBy[victim] = (int8_t)attacker; t.specialFrame[victim] = gSwapCount; }
    if (t.arena == 11 && d.item == 0 && d.effect == 8) t.hiveBy[victim] = (int8_t)attacker;   // the beehive stuck on the victim's head
    if (d.caller == 0x3FDE2 && t.arena == 11) L.special = t.beesBy;                         // a sting of the stage's bees (Ciao class 0x692A0 -> 0x3FDB0)
    if (t.arena == 7 && d.item == 9 && d.effect == 16 && (d.caller == 0x3F688 || d.caller == 0x3F668)) {
        std::printf("[achievements] f=%u fighter=%d stuck in the cement\n", gSwapCount, victim); if (achStageEventRules((unsigned)victim)) achUnlock(36, "opponent stuck in the cement"); }
    // Robot Cat's rotary attack: his propeller spin, action 62 (harness captures: the
    // spinning rotor for as long as the action lasts). Any damage taken while an opposing
    // Robot Cat is in it counts, whichever call site delivers it.
    for (unsigned j = 0; j < t.count; ++j)
        if (t.f[j].used && t.f[j].character == 9 && t.f[j].team != t.f[victim].team && featureRead<uint8_t>(featureMaster() + 0x4E0 + j * 0x7080 + 0x5510) == 62) t.rotaryHit[victim] = true;
    if (attacker < 0 || attacker >= 4 || kind >= HitKinds) return;
    if (t.f[attacker].team == t.f[victim].team) return;
    const uint32_t a = featureMaster() + 0x4E0 + (uint32_t)attacker * 0x7080;
    if (t.dealt[attacker][kind] < 0xFFFF) ++t.dealt[attacker][kind];
    if (!featureRead<uint8_t>(a + 0x5594) && t.dealtCalm[attacker] < 0xFFFF) ++t.dealtCalm[attacker];
    if (achVerbose()) std::printf("[ach-hit] f=%u attacker=%d victim=%d kind=%u amount=%.2f berserk=%u item=%d effect=%d column=%d chain=%u blast=%u action=%u\n", gSwapCount, attacker, victim, kind, amount,
                                   featureRead<uint8_t>(a + 0x5594), d.item, d.effect, d.column, L.chain, d.blast, featureRead<uint8_t>(a + 0x5510));
}
// Original status start (H_StatusApply, 0x3FA20: [ESP+4] duration, [ESP+8] type).
static void achDiagStatus(const CpuState& s, uint32_t caller, int victim, int origin);
// A status started by the request bits of a special-weapon hit (the original's request
// handler 0x3B580 calls 0x3FA20 from 0x3BA95 on the victim's step right after the hit) is
// credited to that hit's thrower: the poison of the rotten eggs (A Fridge Too Far) and the
// burning of the branding iron (Unfurgiven). Any other start of status 2 (fire spreading,
// a mystery box, the stove) replaces it.
static void achStatusApplied(const CpuState& s, uint32_t caller, int victim, int origin) {
    achDiagStatus(s, caller, victim, origin);
    auto& t = gAchMatch; if (!t.valid || !t.live || victim < 0 || victim >= 4 || featureRead<uint8_t>(s.r[ESP] + 8) != 2) return;
    const int8_t by = caller == 0x3BA9A && t.specialBy[victim] >= 0 && t.specialFrame[victim] + 2 >= gSwapCount ? t.specialBy[victim] : -1;
    t.poisonBy[victim] = t.arena == 0 ? by : -1; t.burnItemBy[victim] = t.arena == 9 ? by : -1;
    if (achVerbose()) std::printf("[ach-status] f=%u victim=%d caller=%05X special-by=%d arena=%u\n", gSwapCount, victim, caller, by, t.arena);
}
// Original flask devolve (0x3F437: Monster Jerry stage, team 1 hit by the stage's flask,
// descriptor kind 2): Flasktastrophe when the human threw it within 5 s of the round.
static void achFlask(uint32_t object) {
    auto& t = gAchMatch; if (!t.valid || !t.live || t.family != 0 || t.stage != 2) return;
    const int thrower = fighterIndex(ownedObjectFighter(object));
    std::printf("[achievements] f=%u flask devolve thrower=%d roundFrames=%u\n", gSwapCount, thrower, t.frames);
    if (thrower >= 0 && achHumanAt((unsigned)thrower) && t.frames <= 5 * 60) achUnlock(53, "flask devolve in 5 s");
}
static bool achChars(const uint8_t* team, unsigned n, uint8_t teamIndex) {   // the team's characters are exactly `team` (any order)
    const auto& t = gAchMatch; unsigned found = 0, members = 0;
    for (unsigned i = 0; i < t.count; ++i) { if (!t.f[i].used || t.f[i].team != teamIndex) continue; ++members;
        for (unsigned k = 0; k < n; ++k) if (t.f[i].character == team[k] && !(found >> k & 1)) { found |= 1u << k; break; } }
    return members == n && found == (1u << n) - 1;
}
static bool achAllPower(uint8_t power) { const auto& t = gAchMatch; for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].power != power) return false; return true; }
static unsigned achTeams() { const auto& t = gAchMatch; unsigned mask = 0; for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used) mask |= 1u << t.f[i].team; return (unsigned)__builtin_popcount(mask); }
// A round was won by `team` (KO, PURRFECT or time up with a winner).
// #33: a human's hit counts only when made with an object the CPU threw (held strike or the
// object thrown back); bare strikes and grabs of the opponent do not.
static void achCpuItemsHit(const AchDmg& d) {
    auto& t = gAchMatch; if (t.arena != 3 || t.family != 4 || d.kind == HitStatus) return;
    const uint32_t world = featureRead<uint32_t>(featureMaster() + 0x1C8EC), base = world + 0x2068;
    const int slot = d.object >= base && d.object < base + 50 * 0x1414 && (d.object - base) % 0x1414 == 0 ? (int)((d.object - base) / 0x1414) : -1;
    if ((d.kind == HitArmed || d.kind == HitThrown) && slot >= 0 && t.cpuThrown[slot]) ++t.itemsGood; else t.itemsBad = true;
}
// #26 You Really Blew This One: the dynamite hitting the opponent itself (its contact hit,
// 0x3F688, effect 13), not the opponent caught in the explosion's radius (0x39110).
static bool achPerfectDynamite(const AchLast& L) { return L.kind == HitThrown && !L.blast && (L.caller == 0x3F688 || L.caller == 0x3F668); }
// #27 That Hertz!: Frankenmouse's own hazards: the electricity (Frankenmouse class 0x66B30 ->
// 0x401A0, request bit 11, returns to 0x401D1).
static bool achFrankenHazard(const AchLast& L) { return L.attacker < 0 && L.caller == 0x401D1; }
// #29 Honey, Beehave!: a sting (0x3FDB0 from the Ciao class, returns to 0x3FDE2) of the bees a
// human's beehive called.
static bool achBeesBlow(const AchLast& L, int h) { return L.special == h && L.caller == 0x3FDE2; }
static void achBeesCalled(uint32_t carrier) {
    auto& t = gAchMatch; if (!t.valid || !t.live || t.arena != 11) return; const int i = fighterIndex(carrier); if (i < 0 || i >= 4) return;
    t.beesCarrier = (int8_t)i; t.beesCallFrame = gSwapCount;
    std::printf("[achievements] f=%u beehive off fighter %d (stuck by %d)\n", gSwapCount, i, t.hiveBy[i]);
}
// Stage events that count when they happen (Challenge or Versus, Hard+, against a human's
// opponent): #32 the opponent inside the Crusha four times in one round, #37 the opponent hit
// by the cement (Towering Infurno's cement bags, kind 9, effect 16 = the original's
// immobilise request, bit 20).
static bool achStageEventRules(unsigned victim) {
    const auto& t = gAchMatch; if (!t.valid || victim >= t.count || !t.f[victim].used) return false;
    const bool mode = t.family == 0 || (t.family == 4 && !t.tournament); bool foeHuman = false;
    for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].human && t.f[i].team != t.f[victim].team) foeHuman = true;
    return mode && t.difficulty >= 2 && foeHuman && !t.f[victim].human;
}
// v0.95: the stage achievements decided by how the round ended.
static void achStageRound(unsigned team, int h, uint8_t foe, bool knockout) {
    auto& t = gAchMatch; const uint32_t m = featureMaster();
    const bool versus = t.family == 4 && !t.tournament, challenge = t.family == 0; if (!versus && !challenge) return;
    const bool hard = t.difficulty >= 2, tag = versus && t.type == 2, single = !tag && t.count == 2;
    // #19-#29: an opposing fighter knocked out (0 health) by a special-weapon blow
    for (unsigned i = 0; knockout && t.arena < 13 && i < t.count; ++i) {
        if (!t.f[i].used || t.f[i].team != foe) continue;
        const float hp = featureRead<float>(m + 0x4E0 + i * 0x7080 + 0x559C, 1.f); const AchLast& L = t.last[i];
        if (!(hp <= 0.001f) || !L.frame || gSwapCount - L.frame > 600) continue;
        const bool weapon = L.attacker == h && achIsSpecial(L.item), combo = weapon && L.kind == HitArmed && L.chain >= 3;
        std::printf("[achievements] f=%u knockout fighter=%u arena=%u blow caller=%05X attacker=%d item=%d effect=%d column=%d chain=%u blast=%u special=%d\n", gSwapCount, i, t.arena,
                    L.caller, L.attacker, L.item, L.effect, L.column, L.chain, L.blast, L.special);
        switch (t.arena) {
        case 0: if (L.caller == 0x41B75 && L.special == h) achUnlock(18, "rotten eggs poison knockout"); break;
        case 1: if (combo) achUnlock(19, "pirate sword 3-hit combo knockout"); break;
        case 2: if (weapon) achUnlock(20, "hammer knockout"); break;
        case 3: if (weapon) achUnlock(21, "octopus knockout"); break;
        case 4: if (L.caller == 0x43CA1 && L.special == h) achUnlock(22, "frozen barrel freeze knockout"); break;
        case 5: if (combo) achUnlock(23, "sword 3-hit combo knockout"); break;
        case 6: if (weapon) achUnlock(24, "electric eel knockout"); break;
        case 7: if (weapon && achPerfectDynamite(L)) achUnlock(25, "dynamite perfect hit knockout"); break;
        case 8: if (weapon || achFrankenHazard(L)) achUnlock(26, weapon ? "electric bomb knockout" : "frankenmouse hazard knockout"); break;
        case 9: if (weapon || (L.caller == 0x41B75 && L.special == h)) achUnlock(27, "branding iron knockout"); break;
        case 11: if (achBeesBlow(L, h)) achUnlock(28, "bees knockout"); break;
        default: break;
        }
    }
    // #30 G.O.O.D. Boys: Tag Versus in A Fridge Too Far, Tom & Butch against Jerry & Nibbles,
    // Hard+, unlimited, max power, no part of the map destroyed this round
    static const uint8_t tomButch[2] = {0, 3}, jerryNibbles[2] = {1, 4};
    if (tag && t.arena == 0 && hard && t.unlimited && achChars(tomButch, 2, (uint8_t)team) && achChars(jerryNibbles, 2, foe) && achAllPower(5) && t.mapRead && t.mapDestroyed == 0)
        achUnlock(29, "tag, map intact");
    // #33 Cruisin' for a Bruisin': Versus, That Sinking Feline, Tom against Jerry (CPU), Hard+,
    // unlimited, max power: everything grabbed and every hit made with what the CPU threw
    int cpu = -1; for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].team == foe) { cpu = (int)i; break; }
    if (t.arena == 3 && versus && single && hard && t.unlimited && cpu >= 0 && !t.f[cpu].human && t.f[h].character == 0 && t.f[cpu].character == 1 && achAllPower(5)) {
        std::printf("[achievements] f=%u cruisin check good=%u bad=%u\n", gSwapCount, t.itemsGood, t.itemsBad);
        if (!t.itemsBad && t.itemsGood) achUnlock(32, "tom, only items the cpu threw");
    }
}
static void achRoundWon(unsigned team, bool purrfect, bool knockout) {
    auto& t = gAchMatch; if (!t.valid || !t.live || t.decided || team >= 4) return; t.decided = true;
    // the (single) human of the winning team, and the opposing team
    int h = -1; uint8_t foe = 255; unsigned humans = 0;
    for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].human) { ++humans; if (t.f[i].team == team && h < 0) h = (int)i; }
    for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].team != team) foe = t.f[i].team;
    const bool versus = t.family == 4 && !t.tournament, challenge = t.family == 0, hard = t.difficulty >= 2, rules = hard && t.unlimited;
    const bool tag = versus && t.type == 2, two = achTeams() == 2;
    auto dealtOnly = [&](unsigned i, std::initializer_list<unsigned> allowed) { unsigned good = 0, bad = 0;
        for (unsigned k = 0; k < HitKinds; ++k) { bool ok = false; for (unsigned a : allowed) ok |= a == k; (ok ? good : bad) += k == HitStatus ? 0 : t.dealt[i][k]; }
        return good > 0 && bad == 0; };
    unsigned teamDealt = 0, teamCalm = 0, teamRepeat = 0;
    for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].team == team) { for (unsigned k = 0; k < HitKinds; ++k) teamDealt += t.dealt[i][k]; teamCalm += t.dealtCalm[i]; teamRepeat += t.repeat[i]; }
    if (t.logs++ < 64)
        std::printf("[achievements] f=%u round won team=%u human=%d purrfect=%u seconds=%.1f devolved=%u hurt=%u berserkFull=%u repeated=%u dealt=%u/%u/%u/%u/%u calm=%u switches=%u/%u longest=%.1f used=%X\n",
                    gSwapCount, team, h, purrfect, t.frames / 60.0, t.devolved, h >= 0 && t.hurt[h], h >= 0 && t.fullRage[h], h >= 0 && t.repeat[h],
                    h >= 0 ? t.dealt[h][0] : 0, h >= 0 ? t.dealt[h][1] : 0, h >= 0 ? t.dealt[h][2] : 0, h >= 0 ? t.dealt[h][3] : 0, h >= 0 ? t.dealt[h][4] : 0,
                    teamCalm, t.switches[team], foe < 4 ? t.switches[foe] : 0, t.longest[team] / 60.0, t.usedMask[team]);
    if (h < 0 || foe >= 4 || !two || !t.frames) return;   // nothing observed of this round's fight
    achStageRound(team, h, foe, knockout);
    const auto& me = t.f[h]; int cpu = -1; for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used && t.f[i].team == foe) { cpu = (int)i; break; }
    const bool single = !tag && t.count == 2, foeCpu = cpu >= 0 && !t.f[cpu].human;
    if (achVerbose()) std::printf("[ach-eval] versus=%u challenge=%u single=%u tag=%u hard=%u unlimited=%u foeCpu=%u cpu=%d me=c%u/p%u foe=c%u/p%u frames=%u stage=%u devolved=%u\n", versus, challenge, single, tag, hard,
                                  t.unlimited, foeCpu, cpu, me.character, me.power, cpu >= 0 ? t.f[cpu].character : 255, cpu >= 0 ? t.f[cpu].power : 255, t.frames, t.stage, t.devolved);
    // #10 I Fear No Man...: Challenge's Monster Jerry stage on Hard+, won before he devolves;
    // or Versus (Hard+, you power 3 = value 2, Monster Jerry CPU power 6 = value 5) in 20 s.
    if (challenge && t.stage == 2 && hard && !t.devolved) achUnlock(9, "monster jerry before devolving");
    if (versus && single && hard && foeCpu && t.f[cpu].character == 8 && me.power == 2 && t.f[cpu].power == 5 && t.frames <= 20 * 60) achUnlock(9, "versus monster jerry in 20 s");
    // #11 Give It a Spin: Robot Cat defeated without taking a hit during his rotary attack;
    // Challenge on Hard+, or Versus (Hard+, you power 3 = value 2, Robot Cat CPU power 6 = 5).
    if (!tag && t.count == 2 && foeCpu && t.f[cpu].character == 9 && hard && !t.rotaryHit[h] &&
        (challenge || (versus && me.power == 2 && t.f[cpu].power == 5))) achUnlock(10, "robot cat, rotary attack avoided");
    if (!versus || !rules) return;
    // single-fighter Versus rounds (Hard+, unlimited time)
    if (single) {
        const uint8_t c = me.character, o = t.f[cpu].character;
        if (t.arena == 1 && c == 10 && o == 8 && achAllPower(5) && !t.repeat[h] && teamDealt) achUnlock(30, "lion, no attack repeated");
        if (t.arena == 4 && c == 1 && o == 5 && achAllPower(5) && dealtOnly(h, {HitThrown})) achUnlock(33, "jerry, thrown items only");
        if (t.arena == 5 && c == 0 && o == 4 && achAllPower(5) && dealtOnly(h, {HitArmed})) achUnlock(34, "tom, melee weapons only");
        if (t.arena == 6 && c == 3 && o == 0 && me.power == 0 && t.f[cpu].power == 5 && !t.fullRage[h]) achUnlock(35, "butch, berserk bar below 100%");
    }
    if (!tag) return;
    // Tag Versus (Hard+, unlimited time, max power unless noted)
    static const uint8_t tomRobot[2] = {0, 9}, jerryMonster[2] = {1, 8}, eagleButch[2] = {7, 3}, nibblesDuck[2] = {4, 5}, tomButch[2] = {0, 3};
    unsigned only = 0; int alone = -1; for (unsigned i = 0; i < t.count; ++i) if (t.usedMask[team] >> i & 1) { ++only; alone = (int)i; }
    if (t.arena == 8 && achChars(tomRobot, 2, team) && achChars(jerryMonster, 2, foe) && achAllPower(5) && t.switches[team] && t.longest[team] <= 10 * 60) achUnlock(37, "tag, no stint over 10 s");
    if (t.arena == 11 && achChars(eagleButch, 2, team) && achChars(nibblesDuck, 2, foe) && achAllPower(5) && teamDealt && !teamCalm) achUnlock(39, "tag, attacks only in berserk");
    if (t.arena == 1 && achChars(jerryMonster, 2, foe) && achAllPower(5) && only == 1 && t.f[alone].character == 9 && t.frames <= 120 * 60) achUnlock(49, "tag, robot cat alone in 2:00");
    if (t.arena == 8 && achChars(tomButch, 2, foe) && achAllPower(5) && only == 1 && t.f[alone].character == 8 && t.frames <= 30 * 60) achUnlock(50, "tag, monster jerry alone in 0:30");
    (void)teamRepeat; (void)humans;
}
// #39 Nowhere to Hide has no difficulty/time/power rule: any Tag Versus round in Unfurgiven
// won without the CPU team changing its fighter on stage.
static void achRoundWonTagFree(unsigned team) {
    const auto& t = gAchMatch; if (!t.valid || !t.live || t.decided || t.family != 4 || t.tournament || t.type != 2 || t.arena != 9 || team >= 4 || achTeams() != 2) return;
    bool human = false, cpuFoe = true; uint8_t foe = 255;
    for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used) { if (t.f[i].team == team) human |= t.f[i].human; else { foe = t.f[i].team; cpuFoe &= !t.f[i].human; } }
    if (human && cpuFoe && foe < 4 && t.frames && t.onStage[foe] >= 0 && !t.switches[foe]) achUnlock(38, "tag, cpu never switched");
}
// Original PURRFECT site (H_TourPerfect, [ESP+11] = winning team): a human on that team.
static void achPurrfect(unsigned team) {
    const uint32_t m = featureMaster(); if (!m) return;
    auto& t = gAchMatch; if (t.valid && t.live && !t.decided && t.epoch == gMatchEpoch) {
        // #53: also never hurt this round (so never healed), Hard+, every CPU opponent at max
        // power and not Robot Cat; Challenge or Versus.
        int h = -1; bool cpus = true, any = false;
        for (unsigned i = 0; i < t.count; ++i) if (t.f[i].used) {
            if (t.f[i].team == team) { if (t.f[i].human && h < 0) h = (int)i; }
            else { any = true; cpus &= !t.f[i].human && t.f[i].power == 5 && t.f[i].character != 9; } }
        const bool mode = t.family == 0 || (t.family == 4 && !t.tournament);
        if (h >= 0 && any && cpus && mode && t.difficulty >= 2 && t.frames && t.full[h] && !t.hurt[h]) achUnlock(52, "purrfect without healing");
    }
    for (unsigned i = 0; i < 4; ++i) { const uint32_t f = m + 0x4E0 + i * 0x7080;
        if (featureRead<uint8_t>(f + 0x7023) && featureRead<uint8_t>(f + 0x701C, 255) == team && !isCpuFighter(f)) { achUnlock(51, "purrfect round"); break; } }
    achRoundWonTagFree(team); achRoundWon(team, true, true);
}
static void achRoundKO(unsigned team) { achRoundWonTagFree(team); achRoundWon(team, false, true); }
static void achRoundTimeUp(unsigned team) { if (team < 4) { achRoundWonTagFree(team); achRoundWon(team, false, false); } else gAchMatch.decided = true; }
// Progress the save itself proves (checked at the main menu once the profile's save is in
// place, then every 30 frames; unlocks are idempotent):
//  - Challenge completed with character C: the original final-stage code (0x2DE50) unlocks
//    exactly one character per Challenge character (reward byte 15 of C's ladder record at
//    0x16A148 + C*16): Tom->Spike, Jerry->Tyke, Spike->Nibbles, Butch->Lion,
//    Nibbles->Duckling, Duckling->Eagle, Tyke->Butch, Eagle->Monster Jerry,
//    Lion->Robot Cat. Nothing else unlocks those characters except the original's
//    "unlock everything" cheat code, which leaves the same state as completing them all.
//    A reward counts only if C itself is unlocked (C had to be playable).
//  - All costumes of a character: its costume record in the live table 0x16A1F8 (part of
//    the 0x74-byte progression block the game saves, 0x145D9): 5 costume ids + count; the
//    original adds each earned id once (0x2DFA0; ids by character and arena at 0x2DA50:
//    Tom/Jerry 1-4, Spike/Butch/Nibbles/Duckling 1-2, 0 = the default costume).
//  - The original ALL COSTUMES cheat code (0x207A3 -> 0x2DCB0) overwrites that table with
//    the complete one (0x16A058) and sets 0x16A253; earned costumes are not kept anywhere.
//    v0.94 (owner's decision): complete sets in that state still count, marked as cheat
//    (shown UNLOCKED (CHEAT)); without the cheat they would be unobtainable for good, as
//    the table can no longer change.
constexpr uint8_t kChallengeReward[9] = {2, 6, 4, 10, 5, 7, 3, 8, 9};
// Distinct costumes a character owns in the live table (default included); -1 = unreadable.
static int achCostumesOwned(unsigned c) {
    uint8_t r[6]; if (c >= 11 || !probeGuest(0x16A1F8 + c * 6, r, sizeof r)) return -1;
    bool seen[8]{}; int n = 0; const unsigned count = std::min<unsigned>(r[5], 5);
    for (unsigned i = 0; i < count; ++i) if (r[i] < 5 && !seen[r[i]]) { seen[r[i]] = true; ++n; }
    return n;
}
static void achCheckProgress(bool quiet) {
    uint8_t chars[11]{}, reward[9]{};
    bool table = probeGuest(0x16A23A, chars, sizeof chars);
    for (unsigned k = 0; table && k < 9; ++k) table = probeGuest(0x16A148 + kChallengeChar[k] * 16 + 15, &reward[k], 1) && reward[k] == kChallengeReward[k];
    if (table) for (unsigned k = 0; k < 9; ++k) if (chars[kChallengeChar[k]] == 1 && chars[reward[k]] == 1) achUnlock(k, "save: challenge reward unlocked", quiet);
    uint8_t everything = 0;
    if (probeGuest(0x16A253, &everything, 1))
        for (unsigned c = 0; c < 6; ++c) { const int n = achCostumesOwned(c);
            if (n >= kCostumeTotal[c]) achUnlock(12 + c, everything ? "save: all costumes (ALL COSTUMES cheat)" : "save: all costumes", quiet, everything != 0); }
}
// Per presented frame: Challenge clock, costume progress, pop-ups.
static void achPageFrame();
static void achDiagFrame();
static void achievementsFrame() {
    auto& a = gAch;
    achDiagFrame();
    if (a.pageOpen) achPageFrame();
    if (gProfiles.Active() != a.profile || !a.loaded) return;
    achTrackFrame();
    if (a.challenge && gMatchReady && featureScreen() < 0) ++a.challengeFrames;
    if (!a.retroDone) {   // first look at the save: at the main menu, after the save has loaded
        if (featureScreen() == 4) { if (!a.menuSince) a.menuSince = gSwapCount; } else a.menuSince = 0;
        if (a.menuSince && gSwapCount - a.menuSince >= 30) {
            a.retroDone = true; const unsigned before = achUnlockedCount(); achCheckProgress(true);
            uint8_t chars[11]{}; probeGuest(0x16A23A, chars, sizeof chars); uint8_t costumes[66]{}; probeGuest(0x16A1F8, costumes, sizeof costumes);
            std::printf("[achievements] f=%u save progress: characters=%u%u%u%u%u%u%u%u%u%u%u costumes owned=%d/%d/%d/%d/%d/%d of 5/5/3/3/3/3 allCostumesCheat=%u recognised=%u total=%u/%u viaCheat=%u\n", gSwapCount,
                        chars[0], chars[1], chars[2], chars[3], chars[4], chars[5], chars[6], chars[7], chars[8], chars[9], chars[10],
                        achCostumesOwned(0), achCostumesOwned(1), achCostumesOwned(2), achCostumesOwned(3), achCostumesOwned(4), achCostumesOwned(5), featureRead<uint8_t>(0x16A253),
                        achUnlockedCount() - before, achUnlockedCount(), kAchCount, (unsigned)__builtin_popcountll(a.cheatBits));
            // the whole saved progression block (0x16A1F8, 0x74 bytes: costumes, characters,
            // arenas, flags, settings) for diagnosis; no names or paths
            { uint8_t block[0x74]{}; std::string hex; char x[4]; if (probeGuest(0x16A1F8, block, sizeof block)) for (uint8_t v : block) { std::snprintf(x, sizeof x, "%02x", v); hex += x; }
              std::printf("[achievements] save block 16A1F8: %s\n", hex.c_str()); }
            (void)costumes;
            if (a.retroCount && a.queued < 8 && a.summaryCount < 8) { a.summaries[a.summaryCount++] = (uint8_t)a.retroCount; a.queue[a.queued++] = kAchSummary; }
        }
    }
    if (a.retroDone && gSwapCount >= a.nextCostumeCheck) {
        a.nextCostumeCheck = gSwapCount + 30;
        // later progress: one pop-up for a single new achievement, one summary for several
        // (e.g. the original's unlock-everything cheat code)
        const uint64_t before = a.bits; achCheckProgress(true);
        const uint64_t added = a.bits & ~before; const int n = __builtin_popcountll(added);
        if (n == 1 && a.queued < 8) a.queue[a.queued++] = (uint8_t)__builtin_ctzll(added);
        else if (n > 1 && a.queued < 8 && a.summaryCount < 8) { a.summaries[a.summaryCount++] = (uint8_t)n; a.queue[a.queued++] = kAchSummary; }
        uint8_t table[66]; uint8_t everything = 0;
        if (probeGuest(0x16A1F8, table, sizeof table) && probeGuest(0x16A253, &everything, 1) && !everything) {
            int total = 0; for (unsigned c = 0; c < 11; ++c) total += std::min<int>(table[c * 6 + 5], 5);
            // #55: the original adds earned costumes (0x2DFA0) when a match is won, after its
            // last round is decided; four or more added within one round's span (the round
            // being played, or the 10 s after it ends while the result is shown) count
            const uint64_t mark = gMatchReady && gAchMatch.live ? (gAchMatch.epoch << 20 | gAchMatch.roundNumber) : ~0ull;
            if (mark != a.roundMark && mark != ~0ull) { a.roundMark = mark; a.roundCostumes = total; }
            if (a.costumeTotal < 0) a.costumeTotal = total;
            if (mark != ~0ull) a.fightFrame = gSwapCount;
            if (total != a.costumeTotal && !(a.fightFrame && gSwapCount - a.fightFrame <= 600)) { a.costumeTotal = total; a.costumeBase = -1; }   // outside a fight (menus, a loaded save): not earned in a round
            if (total != a.costumeTotal) {
                if (a.costumeBase < 0 || gSwapCount - a.costumeSince > 600) { a.costumeBase = a.costumeTotal; a.costumeSince = gSwapCount; }
                std::printf("[achievements] f=%u costumes %d -> %d (window %d since f=%u)\n", gSwapCount, a.costumeTotal, total, a.costumeBase, a.costumeSince);
                a.costumeTotal = total; }
            if ((a.costumeBase >= 0 && gSwapCount - a.costumeSince <= 600 && total - a.costumeBase >= 4) || (mark != ~0ull && a.roundCostumes >= 0 && total - a.roundCostumes >= 4))
                achUnlock(54, "four costumes in one round");
        }
    }
    // pop-up: 5 s each, sliding in from the top
    if (!a.queued) return;
    if (!a.showing) { a.showing = true; a.shownSince = gSwapCount; if (featureScreen() >= 0) tourSound(SfxSelect); }
    const uint32_t t = gSwapCount - a.shownSince;
    if (t >= 300) {
        if (a.queue[0] == kAchSummary && a.summaryCount) { for (unsigned i = 1; i < a.summaryCount; ++i) a.summaries[i - 1] = a.summaries[i]; --a.summaryCount; }
        for (unsigned i = 1; i < a.queued; ++i) a.queue[i - 1] = a.queue[i]; --a.queued; a.showing = false; return; }
    if (gHostMenuOpen && !gTour.overlay) return;   // host menus draw their own frames
    if (!tourEnsureAssets()) return;
    const bool summary = a.queue[0] == kAchSummary;
    const AchDef sum = {"YOUR PROGRESS COUNTS", "", 0, IconMedal, true};
    const unsigned sumN = a.summaryCount ? a.summaries[0] : 0;
    std::string sumText = std::to_string(sumN) + (sumN == 1 ? " ACHIEVEMENT" : " ACHIEVEMENTS") + " RECOGNISED FROM YOUR PROGRESS.";
    const AchDef& d = summary ? sum : kAch[a.queue[0]];
    const float in = std::min(1.f, t / 12.f), out = t > 288 ? (t - 288) / 12.f : 0.f, y = 18 - 130 * (1 - in) - 130 * out;
    tui::Canvas c(&gTour.atlas); c.tick = gSwapCount;
    c.Panel(330, y, 620, 104, 0xE0182A6A, true, 12);
    if (d.icon == IconMedal) c.Sprite((uint16_t)(d.points >= 10 ? tui::SpMedal1 : d.points >= 5 ? tui::SpMedal2 : tui::SpMedal3), 352, y + 12, 40, 80);
    else c.Sprite((uint16_t)(tui::SpPortrait0 + d.icon), 344, y + 12, 80, 80);
    c.Text(summary ? "ACHIEVEMENTS UPDATED" : "ACHIEVEMENT UNLOCKED", 440, y + 12, .42f, tui::kGoldBright, tui::Left);
    c.TextFit(d.title, 440, y + 34, .62f, summary ? 490 : 400, tui::kGold, tui::Left);
    c.TextFit(summary ? sumText : std::string(d.text), 440, y + 70, .36f, 490, tui::kCream, tui::Left);
    if (!summary) c.Text(std::to_string(d.points) + " PTS", 932, y + 12, .42f, tui::kGoldBright, tui::Right);
    tourPresent(c);
}
// The OPTIONS row's text: label in the menu's gold, the count in its value orange
// (the original's colour escape 0x07 '1', back to 0x07 '0').
static uint32_t achOptionsLabel() {
    if (!gAchStrings) return 0;
    const bool profile = gAch.loaded && gProfiles.Active() >= 0 && gProfiles.Active() == gAch.profile;
    std::snprintf(gAch.optionsLabel, sizeof gAch.optionsLabel, "ACHIEVEMENTS:\x07" "1%u/%u\x07" "0", profile ? achUnlockedCount() : 0u, kAchCount);
    return guestWrite(gAchStrings, gAch.optionsLabel, std::strlen(gAch.optionsLabel) + 1) ? gAchStrings : 0;
}
// OPTIONS > ACHIEVEMENTS: the page is drawn over the OPTIONS screen, which keeps running
// underneath without input (gHostMenuOpen) and is shown again on BACK.
static bool achOpenPage() {
    if (gAch.pageOpen || !tourEnsureAssets()) return false;
    gAch.pageOpen = true; gAch.previous = menuButtons(); gAch.motion = {}; gHostMenuOpen = true;
    std::printf("[achievements] f=%u page opened from OPTIONS unlocked=%u/%u\n", gSwapCount, achUnlockedCount(), kAchCount);
    return true;
}
static void achClosePage(const char* why) {
    gAch.pageOpen = false; gHostMenuOpen = false; for (auto& neutral : gAfterPairingNeutral) neutral = true;
    std::printf("[achievements] f=%u page closed (%s)\n", gSwapCount, why);
}
static void achPageFrame() {
    auto& a = gAch;
    if (featureScreen() != 6) { achClosePage("left OPTIONS"); return; }
    const uint32_t zero = 0; guestWrite(0x15C4710, &zero, 4);   // the original menu inactivity timer (attract mode)
    syncMenuTheme();
    const uint64_t b = menuButtons(), d = b & ~a.previous; a.previous = b;
    const uint64_t cancel = gPs2Layout ? HidNpadButton_A : HidNpadButton_B;
    if (d & cancel) { tourSound(SfxBack); achClosePage("back"); return; }
    const unsigned perPage = 6, before = a.selected;
    if (d & HidNpadButton_Up) a.selected = (a.selected + kAchCount - 1) % kAchCount;
    if (d & HidNpadButton_Down) a.selected = (a.selected + 1) % kAchCount;
    if (d & (HidNpadButton_R | HidNpadButton_ZR | HidNpadButton_Right)) a.selected = std::min(kAchCount - 1, (a.selected / perPage + 1) * perPage);
    if (d & (HidNpadButton_L | HidNpadButton_ZL | HidNpadButton_Left)) a.selected = a.selected >= perPage ? (a.selected / perPage - 1) * perPage : 0;
    if (a.selected != before) tourSound(SfxMove);
    tui::Canvas c(&gTour.atlas); c.tick = gSwapCount; c.Backdrop();
    tui::MenuTitle(c, "ACHIEVEMENTS");
    const bool profile = a.loaded && gProfiles.Active() >= 0;
    c.TextFit(profile ? std::to_string(achUnlockedCount()) + " OF " + std::to_string(kAchCount) + " UNLOCKED  -  " + std::to_string(achPoints(true)) + " OF " +
                            std::to_string(achPoints(false)) + " POINTS"
                      : "SELECT A SAVE PROFILE AT THE TITLE TO EARN ACHIEVEMENTS",
              640, 158, .42f, 900, tui::kCream, tui::Center);
    const unsigned page = a.selected / perPage, first = page * perPage;
    for (unsigned r = 0; r < perPage && first + r < kAchCount; ++r) {
        const unsigned id = first + r; const AchDef& d = kAch[id]; const bool got = a.bits >> id & 1;
        const float x = 120, y = 186 + r * 68.f, w = 1040, h = 60;
        if (id == a.selected) c.Focus(x, y, w, h, 10);
        c.Panel(x, y, w, h, got ? 0xF0233A8C : 0xD0141C40, true, 10);
        const uint32_t tint = got ? 0xFFFFFFFF : 0xFF5A5A64;
        if (d.icon == IconMedal) c.Sprite((uint16_t)(d.points >= 10 ? tui::SpMedal1 : d.points >= 5 ? tui::SpMedal2 : tui::SpMedal3), x + 24, y + 5, 25, 50, tint);
        else c.Sprite((uint16_t)(tui::SpPortrait0 + d.icon), x + 8, y + 5, 50, 50, tint);
        c.TextFit(std::to_string(id + 1) + ". " + d.title, x + 74, y + 6, .48f, 800, got ? tui::kGold : tui::kGrey, tui::Left, !got);
        c.TextFit(d.text, x + 74, y + 36, .34f, 830, got ? tui::kCream : tui::kGrey, tui::Left, !got);
        c.Text(std::to_string(d.points) + " PTS", x + w - 18, y + 6, .44f, got ? tui::kGoldBright : tui::kGrey, tui::Right, !got);
        // v0.94: costume rows show how many of the character's costumes the profile owns
        std::string status = got ? ((a.cheatBits >> id & 1) ? "UNLOCKED (CHEAT)" : "UNLOCKED") : d.tracked ? "LOCKED" : "NOT SUPPORTED YET";
        if (!got && id >= 12 && id < 18) { const int n = achCostumesOwned(id - 12); if (n >= 0) status = "LOCKED - " + std::to_string(n) + " OF " + std::to_string(kCostumeTotal[id - 12]) + " COSTUMES"; }
        c.Text(status, x + w - 18, y + 36, .32f, got ? tui::kGreen : tui::kGrey, tui::Right, !got);
    }
    c.Text("PAGE " + std::to_string(page + 1) + " OF " + std::to_string((kAchCount + perPage - 1) / perPage), 1160, 158, .4f, tui::kCream, tui::Right);
    tj::platform::AppendHostMenuHints(c.q, {{gPs2Layout?'A':'B', "BACK", 2}, {0, "L/R PAGE", 0}});
    tourPresent(c);
}
#include "achievements_diag.inc"
