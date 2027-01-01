// Harness-only diagnostics for the achievement research (HARNESS_ITEMLOG=1): every damage
// with its original call site, effect, column and item, held-item / status / flag changes
// per fighter, the arena's object descriptors, and a capture the first time something new
// is seen. Not built into release runtimes.
#if defined(TJ_HARNESS)
extern "C" void harness_request_capture(const char* name);
static bool achItemLog() { static int v = -1; if (v < 0) v = getenv("HARNESS_ITEMLOG") ? 1 : 0; return v == 1; }
struct AchDiag {
    uint64_t epoch = ~0ull; uint8_t held[4]{}; uint32_t flags[4]{}, req[4]{}; uint8_t status[4]{}, action[4]{};
    uint32_t seenHeld[16]{}; uint32_t seenFlag = 0, seenReq = 0, seenStatus = 0; unsigned caps = 0; bool described = false; uint32_t since = 0;
} gAchDiag;
static uint32_t achObjectAt(unsigned slot) { const uint32_t w = featureRead<uint32_t>(featureMaster() + 0x1C8EC); return w && slot < 50 ? w + 0x2068 + slot * 0x1414 : 0; }
static int achObjectKind(uint32_t o) { const uint32_t d = o ? featureRead<uint32_t>(o + 0x13F8) : 0; return d ? featureRead<uint8_t>(d + 0x7D, 255) : -1; }
static void achDiagCapture(const char* what) {
    if (gAchDiag.caps >= 60) return; char n[64]; std::snprintf(n, sizeof n, "d%02u_%s_f%u", gAchDiag.caps++, what, gSwapCount); harness_request_capture(n);
    std::printf("[ach-diag] f=%u capture %s\n", gSwapCount, n);
}
static void achDiagFrame() {
    if (!achItemLog() || !gMatchReady || featureScreen() >= 0) return;
    const uint32_t m = featureMaster(); if (!m) return; auto& d = gAchDiag;
    const uint32_t fe = featureRead<uint32_t>(m + 0x4D4); const unsigned arena = fe ? featureRead<uint8_t>(fe + 0x501, 255) : 255;
    if (d.epoch != gMatchEpoch) { d = AchDiag{}; d.epoch = gMatchEpoch; d.since = gSwapCount; for (auto& h : d.held) h = 0x63; for (auto& s : d.status) s = 0x63; }
    const unsigned count = std::min<unsigned>(featureRead<uint8_t>(m + 0x1C8E4), 4);
    if (!d.described && gSwapCount - d.since > 120) { d.described = true;
        // every object slot: class, lifecycle, kind, descriptor fields
        for (unsigned i = 0; i < 50; ++i) { const uint32_t o = achObjectAt(i); if (!o) break; const uint32_t ds = featureRead<uint32_t>(o + 0x13F8);
            const uint8_t cls = featureRead<uint8_t>(o + 0x1408), life = featureRead<uint8_t>(o + 0x140B, 255); if (!ds && cls == 0) continue;
            uint8_t raw[0x80]{}; probeGuest(ds, raw, sizeof raw); std::string hex; char x[4]; for (uint8_t v : raw) { std::snprintf(x, sizeof x, "%02x", v); hex += x; }
            std::printf("[ach-diag] arena=%u obj=%u class=%u life=%u kind=%d pos=%.0f,%.0f,%.0f desc=%08X %s\n", arena, i, cls, life, ds ? raw[0x7D] : -1,
                        featureRead<float>(o + 0x13D0), featureRead<float>(o + 0x13D4), featureRead<float>(o + 0x13D8), ds, hex.c_str()); } }
    for (unsigned i = 0; i < count; ++i) { const uint32_t a = m + 0x4E0 + i * 0x7080;
        const uint8_t held = featureRead<uint8_t>(a + 0x556F, 0x63), status = featureRead<uint8_t>(a + 0x7008, 0x63), action = featureRead<uint8_t>(a + 0x5510);
        const uint32_t flags = featureRead<uint32_t>(a + 0x7068), req = featureRead<uint32_t>(a + 0x5500);
        if (held != d.held[i]) { const int kind = held != 0x63 ? achObjectKind(achObjectAt(held)) : -1;
            std::printf("[ach-diag] f=%u fighter=%u held %u -> %u kind=%d arena=%u\n", gSwapCount, i, d.held[i], held, kind, arena);
            if (kind >= 0 && kind < 32 && arena < 16 && !(d.seenHeld[arena] >> kind & 1)) { d.seenHeld[arena] |= 1u << kind; char w[32]; std::snprintf(w, sizeof w, "a%u_held_k%d", arena, kind); achDiagCapture(w); } }
        if (status != d.status[i]) { std::printf("[ach-diag] f=%u fighter=%u status %u -> %u time=%.2f\n", gSwapCount, i, d.status[i], status, featureRead<float>(a + 0x7000));
            if (status != 0x63 && status < 32 && !(d.seenStatus >> status & 1)) { d.seenStatus |= 1u << status; char w[32]; std::snprintf(w, sizeof w, "a%u_status%u", arena, status); achDiagCapture(w); } }
        if (flags != d.flags[i]) { const uint32_t added = flags & ~d.flags[i];
            std::printf("[ach-diag] f=%u fighter=%u flags %08X -> %08X action=%u\n", gSwapCount, i, d.flags[i], flags, action);
            for (unsigned b = 0; b < 32; ++b) if ((added >> b & 1) && !(d.seenFlag >> b & 1) && b != 0 && b != 1 && b != 6 && b != 22) { d.seenFlag |= 1u << b; char w[32]; std::snprintf(w, sizeof w, "a%u_flag%u", arena, b); achDiagCapture(w); } }
        if (req != d.req[i] && req) std::printf("[ach-diag] f=%u fighter=%u request %08X action=%u\n", gSwapCount, i, req, action);
        d.held[i] = held; d.status[i] = status; d.flags[i] = flags; d.req[i] = req; d.action[i] = action; }
}
// Every original damage call (H_CombatDamage): the call site, the effect index the caller
// selected (strike: BL; object contact: EBP into the effect table 0x1740A0), the strike's
// column (+0x928) and the item involved.
static void achDiagDamage(const CpuState& s, uint32_t caller, int attacker, int victim, float amount) {
    if (!achItemLog()) return;
    const uint32_t v = s.r[ECX] - 0x5578; int effect = -1, column = -1, kind = -1; uint32_t object = 0;
    if (caller == 0x3ACCA) { effect = s.r[EBX] & 0xFF; column = featureRead<uint8_t>(s.r[ESI] + 0x928, 255);
        const uint32_t striker = featureRead<uint32_t>(s.r[ESI] + 0x834); const uint8_t held = featureRead<uint8_t>(striker + 0x556F, 0x63);
        if (held != 0x63) { object = achObjectAt(held); kind = achObjectKind(object); } }
    else if (caller == 0x3F688 || caller == 0x3F668) { object = featureRead<uint32_t>(s.r[ESP] + 0x24); kind = achObjectKind(object);
        const uint32_t e = s.r[EBP]; effect = e >= 0x1740A0 && e < 0x1740A0 + 18 * 0x1C ? (int)((e - 0x1740A0) / 0x1C) : (e >= 0x1740AC && e < 0x1740AC + 18 * 0x1C ? 100 + (int)((e - 0x1740AC) / 0x1C) : -2); }
    if (caller == 0x39205) { const uint32_t site = featureRead<uint32_t>(s.r[ESP] + 0x1C), o = featureRead<uint32_t>(s.r[ESP] + 0xC);
        std::printf("[ach-blast] f=%u site=%05X obj=%08X kind=%d owner=%d o140E=%u\n", gSwapCount, site, o, (site == 0x350CF || site == 0x354B7 || site == 0x355ED) ? achObjectKind(o) : -9,
                    featureRead<uint8_t>(o + 0x1409, 255), featureRead<uint8_t>(o + 0x140E, 255)); }
    std::printf("[ach-dmg] f=%u caller=%05X attacker=%d victim=%d amount=%.3f hp=%.2f effect=%d column=%d kind=%d obj=%08X o140B=%u o140D=%u o1408=%u vflags=%08X vstatus=%u vaction=%u aaction=%u\n",
                gSwapCount, caller, attacker, victim, amount, featureRead<float>(v + 0x559C), effect, column, kind, object,
                object ? featureRead<uint8_t>(object + 0x140B) : 255, object ? featureRead<uint8_t>(object + 0x140D) : 255, object ? featureRead<uint8_t>(object + 0x1408) : 255,
                featureRead<uint32_t>(v + 0x7068), featureRead<uint8_t>(v + 0x7008), featureRead<uint8_t>(v + 0x5510),
                attacker >= 0 ? featureRead<uint8_t>(featureMaster() + 0x4E0 + attacker * 0x7080 + 0x5510) : 255);
}
static void achDiagStatus(const CpuState& s, uint32_t caller, int victim, int origin) {
    if (!achItemLog()) return;
    const uint32_t object = caller == 0x34E9F ? s.r[ESI] : 0;
    std::printf("[ach-status] f=%u caller=%05X victim=%d origin=%d type=%u time=%.2f kind=%d obj=%08X\n", gSwapCount, caller, victim, origin,
                featureRead<uint8_t>(s.r[ESP] + 8), featureRead<float>(s.r[ESP] + 4), object ? achObjectKind(object) : -1, object);
}
// Test assist (HARNESS_KO_ASSIST): when a damage event matches the spec and hits fighter
// HARNESS_KO_VICTIM (default 1), the victim's health is lowered first so that this real hit
// knocks it out. Spec fields joined by ':': strike | contact | bare | any, item=K, column=C,
// effect=E, caller=HEX, credited (the victim's poison/freeze/bees credited to fighter 0).
// Test scaffolding only: it never decides an achievement, it only decides which real blow ends
// the round.
static void achTestAssist(const AchDmg& d) {
    static const char* spec = getenv("HARNESS_KO_ASSIST"); if (!spec || d.victim < 0) return;
    static const char* victims = getenv("HARNESS_KO_VICTIM") ? getenv("HARNESS_KO_VICTIM") : "1"; if (!std::strchr(victims, '0' + d.victim)) return;
    const auto& t = gAchMatch; if (!t.valid || !t.live || t.decided) return;
    std::string sp(spec); bool ok = true; size_t at = 0;
    while (ok && at <= sp.size()) { size_t e = sp.find(':', at); if (e == std::string::npos) e = sp.size(); const std::string f = sp.substr(at, e - at); at = e + 1;
        if (f.empty() || f == "any") continue;
        if (f == "strike") ok = d.caller == 0x3ACCA && d.kind == HitArmed;
        else if (f == "bare") ok = d.caller == 0x3ACCA && d.kind == HitStrike;
        else if (f == "contact") ok = (d.caller == 0x3F688 || d.caller == 0x3F668);
        else if (f == "credited") ok = t.poisonBy[d.victim] == 0 || (t.frozen[d.victim] && t.freezeBy[d.victim] == 0) || t.beesBy == 0;
        else if (f.rfind("item=", 0) == 0) ok = d.item == atoi(f.c_str() + 5);
        else if (f.rfind("column=", 0) == 0) ok = d.column == atoi(f.c_str() + 7);
        else if (f.rfind("effect=", 0) == 0) ok = d.effect == atoi(f.c_str() + 7);
        else if (f.rfind("caller=", 0) == 0) ok = d.caller == strtoul(f.c_str() + 7, nullptr, 16);
        else if (f.rfind("by=", 0) == 0) ok = d.attacker == atoi(f.c_str() + 3);
        else if (f.rfind("byteam=", 0) == 0) ok = d.attacker >= 0 && d.attacker < 4 && t.f[d.attacker].team == (uint8_t)atoi(f.c_str() + 7);
        else if (f == "berserk") ok = d.attacker >= 0 && featureRead<uint8_t>(featureMaster() + 0x4E0 + (uint32_t)d.attacker * 0x7080 + 0x5594) != 0;
        else if (f.rfind("after=", 0) == 0) ok = t.frames >= (uint32_t)atoi(f.c_str() + 6);
        else if (f.rfind("chain=", 0) == 0) ok = d.attacker >= 0 && d.attacker < 4 && t.chain[d.attacker][d.victim] + 1 >= (unsigned)atoi(f.c_str() + 6);
        else ok = false; }
    if (!ok) return;
    const uint32_t v = featureMaster() + 0x4E0 + (uint32_t)d.victim * 0x7080; const float hp = featureRead<float>(v + 0x559C, 0.f), low = std::max(0.01f, d.amount * 0.5f);
    if (hp > low) { guestWrite(v + 0x559C, &low, 4); std::printf("[ko-assist] f=%u victim=%d caller=%05X item=%d column=%d effect=%d hp %.2f -> %.2f\n", gSwapCount, d.victim, d.caller, d.item, d.column, d.effect, hp, low); }
}
#else
static void achTestAssist(const AchDmg&) {}
static void achDiagStatus(const CpuState&, uint32_t, int, int) {}
static void achDiagFrame() {}
static void achDiagDamage(const CpuState&, uint32_t, int, int, float) {}
#endif
