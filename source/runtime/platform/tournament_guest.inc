// v0.91 tournament modes (Elimination bracket, League; the original "Classic"
// tournament stays original). Included by main.cpp after feature_guest.inc and
// profile_overlay.inc, inside its anonymous namespace.
//
// Flow: main menu TOURNAMENT -> host overlay (non-blocking: the original front end
// and its music keep running underneath with neutral input) -> CLASSIC / ELIMINATION
// / LEAGUE -> the native Change Grip/Order applet -> player & match setup ->
// tournament settings -> fighters (character, skin, colour/team, name) -> START.
// Every tournament match is an ordinary original Quick Game match: the original
// screen-11 commit routine (0x25EB0) builds the front-end match table from the slot
// setup written here (melee/team/tag, characters, costumes, controller ports), then
// the original transition to screen 22 launches it. Results come from the original
// round-over sites: KO (0x45FED), PURRFECT (0x45F38) and time-up (0x41F55).
namespace tour=tj::platform::tour;namespace tui=tj::platform::tui;
enum TourPage : uint8_t { TP_Mode, TP_Classic, TP_Players, TP_Settings, TP_Roster, TP_Replace, TP_Hub, TP_Menu, TP_Intro, TP_Abandon, TP_Champion };
enum TourPhase : uint8_t { TPh_Idle, TPh_Launching, TPh_Live, TPh_Result };
enum TourAfter : uint8_t { TA_Hub, TA_MainMenu };
static constexpr uint32_t kTourTimes[tour::kTimeLimits]={0xFFFFFFFFu,0xE10,0x1518,0x1C20};
static const char* const kTourTimeNames[tour::kTimeLimits]={"UNLIMITED","60 SECONDS","90 SECONDS","120 SECONDS"}; // "UNLIMITED" as the original FIGHT SETTINGS
// One setup entry (kept while counts change, so lowering and raising a count
// restores earlier choices; CPU random picks are made once and never rerolled).
struct TourEntry {
    uint8_t character=0,costume=0,color=0,team=0;char name[16]{};
    uint8_t randomCharacter=0,randomCostume=0,sameCostume=0xFF,sameFor=0xFF;bool assigned=false,manualSet=false;
};
struct TourSlot { int8_t participant=-1;uint8_t type=2,team=0,controller=0xFF,side=0; };
struct TourRuntime {
    tour::State state;tour::Book book;bool loaded=false;
    // presentation
    tui::Atlas atlas;bool atlasTried=false,atlasOk=false;tui::Names names;bool namesOk=false;
    tj::platform::MenuMotion motion; // original selection animation of the list pages (reset per page)
    // overlay
    bool overlay=false,locked=false;TourPage page=TP_Mode;int selected=0;uint64_t previous=0;
    std::string notice;uint32_t noticeFrame=0;int view=0,standingsPage=0;
    // setup draft
    tour::Settings set;uint8_t humans=1,cpus=7;std::array<TourEntry,32> human{},cpu{};
    uint8_t teamColor[32]{};bool teamsEdited=false;bool draftStarted=false;tour::State draft;
    int card=0,field=0;bool onStart=false;uint8_t classicLevel=1;
    // name keyboard
    bool naming=false;int nameCard=-1;int decision=0;char nameText[64]{};
    // flow
    bool pairing=false;uint8_t pairingMax=4,pairingHumans=0;TourPage afterPairing=TP_Players;
    bool classicPass=false,classicActive=false,skipPairing=false,launch=false,returnHub=false;int launchMatch=-1;
    TourPhase phase=TPh_Idle;int liveMatch=-1;uint64_t liveEpoch=0;uint32_t overFrame=0,launchFrame=0;bool sawRunning=false;
    TourSlot slot[4];int8_t teamSide[4]={-1,-1,-1,-1};uint8_t teams=0;uint8_t controllerOf[32]{};
    // round capture (single-round Quick Game matches)
    int8_t koTeam=-1,perfectTeam=-1,timeTeam=-1;uint8_t timeTie=0;bool timeSeen=false;
    // result screen
    TourAfter after=TA_Hub;bool decided=false,released=false;uint32_t promptFrame=0;std::string resultText;
    bool optionsHeld=false;uint32_t savedTime=0;
    uint8_t lastArena=0xFF; // arena of the last launched match (random arenas never repeat back to back)
    int champView=0;        // League champion page: 0 = victory screen, then standings pages
};
static TourRuntime gTour;
static std::string tourPath(){auto root=gProfiles.SaveDirectory(gProfiles.Active());return root.substr(0,root.size()-7)+"/tournament.dat";}
static std::string tourLogName(const std::string& s){std::string r=s;for(auto&c:r)if(c=='\x01')c='-';return r;}
// --- original data (read from the user's own XBE at run time) ---------------------
static std::string tourGuestString(unsigned index){
    char text[40]{};if(!probeGuest(0x114C20+index*0xFF,text,sizeof text-1))return "?";
    std::string s(text);for(auto&c:s)c=(char)std::toupper((unsigned char)c);return s.empty()?"?":s;
}
static std::string tourCharacterName(unsigned c){return c<tour::kCharacters?(gTour.namesOk?gTour.names.character[c]:tourGuestString(0x07+c)):"?";}
// Original arena titles by arena id, as the original arena screen shows them: the
// title artwork in GFX/FE/LEVEL.xmf (KTtt, HHtt, SCtt, SHtt, CBtt, BQtt, BHtt, SKtt,
// LBtt, WTtt, BXtt, MKtt, HLtt). The game has no text strings for these titles (its
// string table only holds the location descriptions "THE KITCHEN" ...), so they are
// spelled here exactly as drawn. Display labels only: ids and saves are unchanged.
static const char* tourArenaTitle(unsigned a){
    static const char* const title[13]={"A FRIDGE TOO FAR","HAUNTED MOUSE","SCRAP YARD SCRAPE UP","THAT SINKING FELINE","SNOW FIGHT",
        "LUNCHEONS AND DRAGONS","PAWS","TOWERING INFURNO","FRANKENMOUSE","UNFURGIVEN","RAGING MOUSE","CIAO MEOW","SOME LIKE IT HOTTER"};
    return a<13?title[a]:"RANDOM";
}
static std::string tourArenaName(unsigned a){return a<tour::kArenas?(gTour.namesOk?gTour.names.arena[a]:std::string(tourArenaTitle(a))):"RANDOM";}
// Original unlock bytes (progression blob): characters 16A23A.., arenas 16A245..
static uint32_t tourUnlockedCharacters(){uint8_t b[11]{};uint32_t mask=0;if(probeGuest(0x16A23A,b,sizeof b))for(unsigned i=0;i<11;++i)if(b[i])mask|=1u<<i;return mask?mask:1u;}
// Arenas 10 and 12 are reset by the original arena screen whenever a CPU takes part (0x220DD).
static uint32_t tourAllowedArenas(){uint8_t b[13]{};uint32_t mask=0;if(probeGuest(0x16A245,b,sizeof b))for(unsigned i=0;i<13;++i)if(b[i]&&i!=10&&i!=12)mask|=1u<<i;return mask?mask:1u<<4;}
// Original costume unlocks: 16A1F8 + character*6 holds the unlocked costume ids
// (first `count` bytes) and the count at +5 (0x1B1C5/0x1B2D5); id 0 is the default.
static std::vector<uint8_t> tourCostumes(unsigned c){
    std::vector<uint8_t> list{0};uint8_t rec[6]{};if(c>=tour::kCharacters||!probeGuest(0x16A1F8+c*6,rec,6))return list;
    list.clear();const unsigned n=std::min<unsigned>(rec[5],5);
    for(unsigned i=0;i<n;++i)if(rec[i]<tour::kCostumes&&std::find(list.begin(),list.end(),rec[i])==list.end())list.push_back(rec[i]);
    if(std::find(list.begin(),list.end(),0)==list.end())list.insert(list.begin(),0);return list;
}
static bool tourCostumeValid(unsigned c,unsigned costume){const auto l=tourCostumes(c);return std::find(l.begin(),l.end(),costume)!=l.end();}
static void tourLoadNames(){
    auto&n=gTour.names;for(unsigned c=0;c<11;++c)n.character[c]=tourGuestString(0x07+c);
    for(unsigned a=0;a<13;++a)n.arena[a]=tourArenaTitle(a);
    // Costume icon selection (original 0x1B0C0, verified by signature): icon index
    // per character/costume id; everything else shows the "no costume" icon.
    static const uint8_t sig[16]={0x0F,0xB6,0x81,0x21,0x07,0x00,0x00,0x83,0xF8,0x05,0x0F,0x87,0x8A,0x00,0x00,0x00};
    uint8_t code[16]{};const bool known=probeGuest(0x1B0C0,code,16)&&!std::memcmp(code,sig,16);
    static const uint8_t icon[6][5]={{4,7,6,1,0},{4,1,2,6,0},{4,7,3,4,4},{4,5,1,4,4},{4,7,0,4,4},{4,2,7,4,4}};
    for(unsigned c=0;c<11;++c)for(unsigned k=0;k<5;++k)n.costumeIcon[c][k]=known&&c<6?icon[c][k]:tui::kNoCostumeIcon;
    gTour.namesOk=true;
}
// --- persistence -----------------------------------------------------------------------
static bool tourSave(){
    if(gProfiles.Active()<0)return false;const auto bytes=tour::Serialize(gTour.state,gTour.book);
    const bool ok=!bytes.empty()&&tj::platform::AtomicWriteFile(tourPath(),bytes.data(),bytes.size());
    std::printf("[tournament] f=%u saved format=%u type=%u complete=%u played=%u/%u results=%u bytes=%u persisted=%u\n",gSwapCount,gTour.state.set.format,gTour.state.set.type,
        gTour.state.complete,tour::PlayedCount(gTour.state),tour::PlayableCount(gTour.state),gTour.state.results,(unsigned)bytes.size(),ok);return ok;
}
static uint8_t tourCurrentTimeLimit(){const uint32_t v=featureRead<uint32_t>(0x16A264,0x1518);for(unsigned i=0;i<tour::kTimeLimits;++i)if(kTourTimes[i]==v)return (uint8_t)i;return 2;}
static void tourLoadProfile(){
    gTour.state=tour::State{};gTour.book=tour::Book{};gTour.loaded=true;gTour.draftStarted=false;if(gProfiles.Active()<0)return;
    const auto path=tourPath();tj::platform::RecoverAtomicFile(path);bool ok=false,migrated=false;
    for(const auto&p:{path,path+".previous"}){
        std::vector<uint8_t> bytes(64*1024);FILE*f=std::fopen(p.c_str(),"rb");if(!f)continue;
        const size_t n=std::fread(bytes.data(),1,bytes.size(),f);std::fclose(f);bytes.resize(n);
        if(tour::Parse(bytes.data(),bytes.size(),gTour.state,gTour.book)){ok=true;break;}
        tj::platform::TourState v1;tj::platform::TourBook b1; // v0.90 file: migrate once
        if(tj::platform::TourParse(bytes.data(),bytes.size(),v1,b1)&&tour::ConvertV1(v1,b1,gTour.state,gTour.book)){
            gTour.state.set.timeLimit=tourCurrentTimeLimit();ok=migrated=true;break;}
    }
    std::printf("[tournament] f=%u profile=%d checked=%u migratedV090=%u format=%u type=%u participants=%u played=%u/%u results=%u\n",gSwapCount,gProfiles.Active()+1,ok,migrated,
        gTour.state.set.format,gTour.state.set.type,gTour.state.participants,tour::PlayedCount(gTour.state),tour::PlayableCount(gTour.state),gTour.state.results);
    if(migrated)tourSave();
}
static bool tourSavedInProgress(){return gTour.state.set.format!=tour::FormatNone&&!gTour.state.complete;}
// Player-facing format names (v0.93: the full names everywhere); short names in logs.
static const char* tourFormatName(uint8_t f){return f==tour::FormatElimination?"ELIMINATION TOURNAMENT":f==tour::FormatPoints?"LEAGUE TOURNAMENT":"CLASSIC TOURNAMENT";}
static const char* tourFormatLog(uint8_t f){return f==tour::FormatElimination?"ELIMINATION":f==tour::FormatPoints?"LEAGUE":"CLASSIC";}
// One short sentence per format, shown where the original list screens have CONFIRM
// (wording approved by the user for v0.93).
static const char* const kTourFormatLine[3]={"THE ORIGINAL TOURNAMENT: FIRST TO 2, 3, 4, OR 5 WINS.",
    "WIN EACH MATCH AND ADVANCE THROUGH THE BRACKET TO BECOME CHAMPION.",
    "EARN POINTS FROM MATCH RESULTS AND FINISH TOP OF THE STANDINGS."};
static const char* tourTypeName(uint8_t t){return t==tour::TypeTeam?"TEAM":t==tour::TypeTag?"TAG TEAM":"MELEE";}
static std::string tourEntrantName(const tour::State& t,int e){return tourLogName(tui::EntrantName(t,e,gTour.names));}
// --- presentation ----------------------------------------------------------------------
static bool tourEnsureAssets(){
    auto&o=gTour;if(!configureNativeMenu())return false;
    if(!o.namesOk)tourLoadNames();
    if(!o.atlasTried){o.atlasTried=true;const uint64_t start=armGetSystemTick();
        uint8_t metrics[0x26C];
        if(probeGuest(0xF6400,metrics,sizeof metrics)&&tui::BuildAtlas(gAssetRoot,metrics,sizeof metrics,o.atlas)){
            o.atlasOk=uploadMenuTexture(3,o.atlas.Texture());o.atlas.argb.clear();o.atlas.argb.shrink_to_fit();}
        std::printf("[tournament-ui] atlas ready=%u ms=%llu\n",o.atlasOk,(unsigned long long)armTicksToNs(armGetSystemTick()-start)/1000000ull);
    }
    return o.atlasOk;
}
static void tourPresent(tui::Canvas& c){
    if(gUseDeko){tj::gfx::DkTargetBind(0);drawMenuQuads(c.q);if(gActiveTarget)tj::gfx::DkTargetBind(gActiveTarget->fbo);return;}
    GLint framebuffer=0,viewport[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);
    glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);glViewport(0,0,gSceneW,gSceneH);drawMenuQuads(c.q);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gDrawState=DrawState{};
}
static uint16_t tourConfirmIcon(){return gPs2Layout?tui::SpButtonB:tui::SpButtonA;}
static uint16_t tourCancelIcon(){return gPs2Layout?tui::SpButtonA:tui::SpButtonB;}
// --- overlay ---------------------------------------------------------------------------
static void tourSetPage(TourPage p,int selected=0){if(p==TP_Champion&&gTour.page!=TP_Champion)gTour.champView=0;gTour.page=p;gTour.selected=selected;gTour.motion={};std::printf("[tournament-ui] f=%u page=%u\n",gSwapCount,p);}
static bool tourOpen(TourPage page){
    if(!tourEnsureAssets())return false;
    gTour.overlay=true;gTour.locked=false;gTour.champView=0;tourSetPage(page);gTour.previous=menuButtons();gHostMenuOpen=true;
    std::printf("[tournament-ui] f=%u open page=%u\n",gSwapCount,page);return true;
}
static void tourClose(){
    gTour.overlay=false;gTour.locked=false;gTour.naming=false;gHostMenuOpen=false;closeProfileKeyboard("tournament-closed");for(auto& neutral:gAfterPairingNeutral)neutral=true;
    std::printf("[tournament-ui] f=%u closed\n",gSwapCount);
}
// (original front-end sounds: tourSound / tourSwapReturn, in profile_overlay.inc)
static void tourNotice(const std::string& s){gTour.notice=s;gTour.noticeFrame=gSwapCount;if(!s.empty())std::printf("[tournament] f=%u notice %s\n",gSwapCount,tourLogName(s).c_str());}
static void tourRequestPairing(uint8_t maxPlayers,uint8_t humans,TourPage after){
    auto&o=gTour;o.pairing=true;o.locked=true;o.pairingMax=std::clamp<uint8_t>(maxPlayers,1,4);o.pairingHumans=std::min<uint8_t>(humans,4);o.afterPairing=after;
}
static unsigned tourConnectedCount(){connectedControllers();return (unsigned)__builtin_popcount(gConnected&15u);}
// --- setup draft ---------------------------------------------------------------------
// Session RNG: seeded once from the kernel entropy (libnx randomGet64) and the tick
// counter, then a 64-bit splitmix stream (non-linear, unlike the old xorshift seed).
static uint32_t tourRandom(){
    static uint64_t s=0;static bool seeded=false;
    if(!seeded){s=randomGet64()^((uint64_t)armGetSystemTick()*0x9E3779B97F4A7C15ull);seeded=true;}
    uint64_t z=(s+=0x9E3779B97F4A7C15ull);z=(z^(z>>30))*0xBF58476D1CE4E5B9ull;z=(z^(z>>27))*0x94D049BB133111EBull;return (uint32_t)((z^(z>>31))>>16);
}
static uint8_t tourPickCharacter(uint32_t avoid){
    uint32_t pool=tourUnlockedCharacters()&~avoid;if(!pool)pool=tourUnlockedCharacters();
    unsigned n=__builtin_popcount(pool),k=tourRandom()%n;for(unsigned c=0;c<11;++c)if(pool>>c&1){if(!k)return (uint8_t)c;--k;}return 0;
}
static uint8_t tourPickCostume(unsigned c){const auto l=tourCostumes(c);return l[tourRandom()%l.size()];}
static unsigned tourCount(){return gTour.humans+gTour.cpus;}
static bool tourTeamMode(){return tour::TeamMode(gTour.set.type);}
static TourEntry& tourEntry(unsigned p){return p<gTour.humans?gTour.human[p]:gTour.cpu[p-gTour.humans];}
static bool tourIsHuman(unsigned p){return p<gTour.humans;}
// Effective CPU character/costume for the chosen CPU selection mode.
static void tourCpuChoice(const TourEntry& e,uint8_t& character,uint8_t& costume){
    const auto&s=gTour.set;
    if(s.cpuSelect==tour::CpuRandom){character=e.randomCharacter;costume=e.randomCostume;}
    else if(s.cpuSelect==tour::CpuSame){character=s.sameCharacter;costume=s.sameSkinsRandom?(e.sameFor==s.sameCharacter?e.sameCostume:0):(tourCostumeValid(character,e.costume)?e.costume:0);}
    else{character=e.character;costume=tourCostumeValid(character,e.costume)?e.costume:0;}
}
static void tourAssignCpus(){
    auto&o=gTour;uint32_t used=0;for(unsigned i=0;i<o.humans;++i)used|=1u<<o.human[i].character;
    for(unsigned i=0;i<o.cpus;++i){auto&e=o.cpu[i];
        if(!e.assigned){e.randomCharacter=tourPickCharacter(used);e.randomCostume=tourPickCostume(e.randomCharacter);
            if(!e.manualSet){e.character=e.randomCharacter;e.costume=e.randomCostume;e.manualSet=true;}e.assigned=true;
            std::printf("[tournament] f=%u cpu %u random fighter=%s costume=%u (assigned once)\n",gSwapCount,i,tourCharacterName(e.randomCharacter).c_str(),e.randomCostume);}
        used|=1u<<e.randomCharacter;if((used&tourUnlockedCharacters())==tourUnlockedCharacters())used=0;
        if(o.set.cpuSelect==tour::CpuSame&&o.set.sameSkinsRandom&&e.sameFor!=o.set.sameCharacter){e.sameFor=o.set.sameCharacter;e.sameCostume=tourPickCostume(o.set.sameCharacter);}
    }
}
// Unique colours in Melee; team colours (distinct per team) in Team/Tag.
static void tourNormalizeColors(){
    auto&o=gTour;const unsigned n=tourCount();
    if(!tourTeamMode()){uint32_t used=0;
        for(unsigned p=0;p<n;++p){auto&e=tourEntry(p);if(e.color>=32||(used>>e.color&1)){unsigned c=0;while(c<32&&(used>>c&1))++c;e.color=(uint8_t)c;}used|=1u<<e.color;}
        return;}
    uint32_t used=0;bool present[32]{};for(unsigned p=0;p<n;++p)present[tourEntry(p).team%32]=true;
    for(unsigned t=0;t<32;++t){if(!present[t])continue;uint8_t&c=o.teamColor[t];if(c>=32||(used>>c&1)){unsigned k=0;while(k<32&&(used>>k&1))++k;c=(uint8_t)k;}used|=1u<<c;}
}
static void tourDefaultTeams(){auto&o=gTour;for(unsigned p=0;p<tourCount();++p)tourEntry(p).team=(uint8_t)(p/2);
    for(unsigned t=0;t<32;++t)o.teamColor[t]=(uint8_t)t;o.teamsEdited=false;}
static void tourDraftInit(uint8_t format){
    auto&o=gTour;const bool fresh=!o.draftStarted||o.set.format!=format;
    if(!o.draftStarted){
        o.set=tour::Settings{};o.set.difficulty=(uint8_t)std::min(gDifficulty,4u);o.set.timeLimit=tourCurrentTimeLimit();
        o.human={};o.cpu={};for(unsigned i=0;i<32;++i){o.human[i].character=(uint8_t)(i%11);o.human[i].color=(uint8_t)i;o.cpu[i].color=(uint8_t)(i+4);}
        const uint32_t chars=tourUnlockedCharacters();for(auto&h:o.human)if(!(chars>>h.character&1))h.character=0;
        o.humans=(uint8_t)std::max(1u,std::min(4u,tourConnectedCount()));o.draftStarted=true;
    }
    if(fresh){o.set.format=format;o.cpus=(uint8_t)((format==tour::FormatElimination?8:4)-std::min<unsigned>(o.humans,4));
        if(tourCount()<2)o.cpus=(uint8_t)(2-o.humans);tourDefaultTeams();o.card=0;o.field=0;o.onStart=false;}
    tourAssignCpus();tourNormalizeColors();
}
static void tourBuildDraft(){
    auto&o=gTour;auto&d=o.draft;d=tour::State{};d.set=o.set;d.participants=(uint8_t)tourCount();
    for(unsigned p=0;p<d.participants;++p){const auto&e=tourEntry(p);auto&q=d.part[p];q.human=tourIsHuman(p);q.team=e.team;
        if(q.human){q.character=e.character;q.costume=tourCostumeValid(e.character,e.costume)?e.costume:0;}else tourCpuChoice(e,q.character,q.costume);
        q.color=tourTeamMode()?o.teamColor[e.team%32]:e.color;std::memcpy(q.name,e.name,sizeof q.name);}
}
// Validation message for START (empty = ready).
static std::string tourDraftProblem(){
    auto&o=gTour;const unsigned n=tourCount();
    if(n<2)return "AT LEAST TWO FIGHTERS ARE NEEDED";
    if(n>tour::kMaxParticipants)return "AT MOST 32 FIGHTERS";
    if(tourTeamMode()){
        if(n<4||(n&1))return "TEAM MATCHES NEED AN EVEN NUMBER OF FIGHTERS (2 PER TEAM)";
        unsigned count[32]{};for(unsigned p=0;p<n;++p)++count[tourEntry(p).team%32];
        for(unsigned t=0;t<32;++t)if(count[t]&&count[t]!=2)return tour::TeamLabel(t)+" NEEDS EXACTLY TWO FIGHTERS";
    }
    (void)o;return "";
}
// --- controller planning for one match ------------------------------------------------
// Humans in the match (participant order) take the connected controllers in slot
// order. Returns false (with the shortfall) when there are not enough controllers.
static bool tourPlanControllers(int m,unsigned& needed,unsigned& have){
    auto&o=gTour;const auto&t=o.state;needed=0;have=0;if(m<0||m>=(int)t.match.size())return false;
    connectedControllers();std::vector<uint8_t> ports;for(unsigned i=0;i<4;++i)if(gConnected&(1u<<i))ports.push_back((uint8_t)i);have=(unsigned)ports.size();
    std::vector<unsigned> humans;const auto&x=t.match[m];
    for(unsigned s=0;s<tour::SideCount(x);++s){const int e=x.side[s];if(e<0)continue;for(unsigned k=0;k<t.ent[e].members;++k){const unsigned p=t.ent[e].member[k];if(t.part[p].human)humans.push_back(p);}}
    std::sort(humans.begin(),humans.end());needed=(unsigned)humans.size();
    for(auto&c:o.controllerOf)c=0xFF;
    if(needed>have)return false;
    for(size_t i=0;i<humans.size();++i)o.controllerOf[humans[i]]=ports[i];
    return true;
}
// --- match description ---------------------------------------------------------------
static std::string tourMatchTitle(const tour::State& t,int m){
    if(m<0||m>=(int)t.match.size())return "";const auto&x=t.match[m];
    if(x.kind==tour::KindPlayoff){
        if(x.sides>2)return x.group>1?"PLAYOFF REPLAY":"PLAYOFF - FREE-FOR-ALL";
        int first=-1,count=0;for(unsigned k=0;k<t.match.size();++k)if(t.match[k].kind==tour::KindPlayoff&&t.match[k].group==x.group){if(first<0)first=(int)k;++count;}
        return count<=1?"PLAYOFF":(m==first+count-1?"PLAYOFF FINAL":"PLAYOFF SEMI-FINAL");
    }
    if(tour::Elimination(t)){
        const unsigned size=t.bracket?t.bracket:tour::BracketSize(t.entrants);unsigned rounds=0;while((1u<<rounds)<size)++rounds;
        unsigned first=0,count=size/2;for(unsigned r=0;r<x.round;++r){first+=count;count/=2;}
        const unsigned left=rounds-x.round,index=(unsigned)m-first+1;
        if(left==1)return "FINAL";if(left==2)return "SEMI-FINAL "+std::to_string(index);if(left==3)return "QUARTER-FINAL "+std::to_string(index);
        return "ROUND "+std::to_string(x.round+1)+" - MATCH "+std::to_string(index);
    }
    unsigned k=0;for(int i=0;i<=m&&i<t.regular;++i)k+=t.match[i].state!=tour::StateBye;
    return "MATCH "+std::to_string(k)+" OF "+std::to_string(tour::PlayableCount(t));
}
static std::string tourMatchLine(const tour::State& t,int m){
    if(m<0)return "";const auto&x=t.match[m];std::string s;
    for(unsigned k=0;k<tour::SideCount(x);++k){if(k)s+="  VS  ";s+=tui::EntrantName(t,x.side[k],gTour.names);}
    return s;
}
static std::string tourDescribe(const tour::State& before,int m,const tour::Result& r){
    const auto&x=before.match[m];
    if(r.winnerSide<0){
        const bool knockout=x.kind==tour::KindRegular?tour::Elimination(before):(before.playoff==tour::PlayoffBracket);
        if(knockout)return x.series?"DRAW - THE SERIES CONTINUES (UNLIMITED TIME)":"DRAW - TIEBREAK SERIES: FIRST TO 2 WINS, UNLIMITED TIME";
        if(x.kind==tour::KindPlayoff)return "PLAYOFF DRAW - REPLAY AMONG THE TIED FIGHTERS";
        return std::string("DRAW")+(x.sides>2?" - TIED FIGHTERS +1 POINT":" - +1 POINT EACH");
    }
    std::string s=tui::EntrantName(before,x.side[r.winnerSide],gTour.names);
    if(r.end==tour::EndKO)s+=r.perfect?" WINS - PURRFECT KNOCKOUT":" WINS BY KNOCKOUT";else s+=" WINS ON TIME";
    if(!tour::Elimination(before)&&x.kind==tour::KindRegular)s+=r.end==tour::EndKO?(r.perfect?" (+4)":" (+3)"):" (+2)";
    if(r.simulated)s+=" (SIMULATED)";
    return s;
}
static void tourFinishBook(){
    auto&t=gTour.state;if(!t.complete||t.champion<0)return;const unsigned f=t.set.format;
    if(f<3){++gTour.book.played[f];if(tour::HumanEntrant(t,t.champion))++gTour.book.won[f];}
}
static bool tourPrepareNext(){
    auto&t=gTour.state;const int m=tour::NextMatch(t);
    if(m>=0&&t.match[m].arena==tour::kNone){tour::ChooseArena(t,m,tourAllowedArenas(),gTour.lastArena);return true;}
    return false;
}
// Commits one result exactly once (serial = results so far) and saves at once.
static bool tourCommit(int m,const tour::Result& r){
    auto&o=gTour;auto&t=o.state;const tour::State before=t;const uint8_t playoff=t.playoff,group=t.playoffGroup;
    if(!tour::Commit(t,m,r,t.results)){std::printf("[tournament] f=%u WARNING result rejected match=%d serial=%u\n",gSwapCount,m,t.results);return false;}
    std::string text=tourDescribe(before,m,r);
    if(t.playoffGroup!=group&&t.playoff!=tour::PlayoffDone){
        std::string who;const auto&x=t.match.back();
        for(unsigned k=0;k<t.match.size();++k)if(t.match[k].kind==tour::KindPlayoff&&t.match[k].group==t.playoffGroup)
            for(unsigned s=0;s<tour::SideCount(t.match[k]);++s)if(t.match[k].side[s]>=0){if(!who.empty())who+=", ";who+=tui::EntrantName(t,t.match[k].side[s],o.names);}
        text+=playoff==tour::PlayoffNone?"   TIE FOR FIRST - PLAYOFF: ":"   REPLAY: ";text+=who;(void)x;
    }
    if(t.complete){tourFinishBook();text+="   CHAMPION: "+tui::EntrantName(t,t.champion,o.names);}
    tourNotice(text);
    std::printf("[tournament] f=%u result match=%d winnerSide=%d end=%u perfect=%u drawMask=%X simulated=%u results=%u complete=%u champion=%d playoff=%u\n",gSwapCount,m,r.winnerSide,r.end,r.perfect,r.drawMask,r.simulated,
        t.results,t.complete,t.champion,t.playoff);
    tourPrepareNext();tourSave();return true;
}
static void tourSimulate(int m){tourCommit(m,tour::SimulateResult(gTour.state,m));}
// --- name keyboard (shares the inline keyboard with the profile selector) ------------
static void tourNameAccepted(const char* text,SwkbdDecidedEnterArg*){std::snprintf(gTour.nameText,sizeof gTour.nameText,"%s",text?text:"");gTour.decision=1;}
static void tourNameCanceled(){gTour.decision=2;}
static bool tourBeginName(int card){
    if(!openProfileKeyboard("tournament"))return false;   // closed again once the name is decided
    swkbdInlineSetDecidedEnterCallback(&gProfileKeyboard,tourNameAccepted);swkbdInlineSetDecidedCancelCallback(&gProfileKeyboard,tourNameCanceled);
    auto&o=gTour;o.naming=true;o.nameCard=card;o.decision=0;o.nameText[0]=0;
    SwkbdAppearArg arg;swkbdInlineMakeAppearArg(&arg,SwkbdType_QWERTY);arg.stringLenMin=0;arg.stringLenMax=15;arg.keySetDisableBitmask=SwkbdKeyDisableBitmask_UserName;
    keyboardPrepare(tourEntry((unsigned)card).name,15);swkbdInlineAppear(&gProfileKeyboard,&arg);return true;
}
static void tourKeyboardFrame(){
    auto&o=gTour;auto&po=gProfileOverlay;if(!o.naming||!po.keyboardCreated||po.keyboardBroken)return;
    SwkbdState state=SwkbdState_Inactive;const Result rc=swkbdInlineUpdate(&gProfileKeyboard,&state);
    if(R_FAILED(rc)){std::printf("[keyboard] update rc=%08X\n",rc);closeProfileKeyboard("update-failed");po.keyboardBroken=true;o.naming=false;tourNotice("KEYBOARD UNAVAILABLE");return;}
    if(!o.decision||state!=SwkbdState_Initialized)return;
    o.naming=false;closeProfileKeyboard(o.decision==1?"tournament-name-decided":"tournament-name-canceled");
    if(o.decision==1&&o.nameCard>=0&&o.nameCard<(int)tourCount()){
        // The original font has upper-case letters, digits and a little punctuation.
        std::string clean;for(const char* p=o.nameText;*p&&clean.size()<15;++p){char c=(char)std::toupper((unsigned char)*p);
            if((c>='A'&&c<='Z')||(c>='0'&&c<='9')||std::strchr(" -.!?&'",c))clean+=c;}
        while(!clean.empty()&&clean.back()==' ')clean.pop_back();while(!clean.empty()&&clean.front()==' ')clean.erase(clean.begin());
        auto&e=tourEntry((unsigned)o.nameCard);std::memset(e.name,0,sizeof e.name);std::memcpy(e.name,clean.data(),std::min<size_t>(clean.size(),15));
        std::printf("[tournament] f=%u participant %d name=%s\n",gSwapCount,o.nameCard,clean.empty()?"(default)":clean.c_str());
    }
    o.decision=0;o.previous=menuButtons();
}
// --- start ------------------------------------------------------------------------------
static bool tourStart(){
    auto&o=gTour;tourBuildDraft();
    uint32_t seed=tourRandom()^(tourRandom()<<16);if(!seed)seed=0x2545F491u;
    tour::State t;
    if(!tour::Create(t,o.set,o.draft.part.data(),o.draft.participants,seed)){tourNotice("COULD NOT CREATE THE TOURNAMENT");return false;}
    const tour::Book keep=o.book;o.state=std::move(t);o.book=keep;
    std::printf("[tournament] f=%u created format=%s type=%s participants=%u entrants=%u matches=%u bracket=%u difficulty=%s time=%s arenaMode=%u cpuSelect=%u cpuWatch=%u seed=%08X\n",gSwapCount,
        tourFormatLog(o.state.set.format),tourTypeName(o.state.set.type),o.state.participants,o.state.entrants,(unsigned)o.state.match.size(),o.state.bracket,
        tj::platform::DifficultyName(o.state.set.difficulty),kTourTimeNames[o.state.set.timeLimit],o.state.set.arenaMode,o.state.set.cpuSelect,o.state.set.cpuWatch,seed);
    for(unsigned p=0;p<o.state.participants;++p){const auto&q=o.state.part[p];
        std::printf("[tournament] f=%u participant %u %s %s character=%s costume=%u color=%u team=%u\n",gSwapCount,p,tourLogName(tui::ParticipantName(o.state,p,o.names)).c_str(),
            q.human?"human":"cpu",tourCharacterName(q.character).c_str(),q.costume,q.color,q.team);}
    // The random CPU fighters belong to this tournament; the next setup draws new ones
    // (they stay fixed while one setup is being edited).
    for(auto&e:o.cpu){e.assigned=false;e.sameFor=0xFF;}o.lastArena=tour::kNone;
    o.view=0;o.standingsPage=0;tourNotice("");tourPrepareNext();tourSave();return true;
}
// --- input helpers ---------------------------------------------------------------------
struct TourInput {uint64_t down=0;bool ok=false,back=false,up=false,dn=false,l=false,r=false,x=false,y=false,sl=false,sr=false,plus=false;int lr=0;};
static TourInput tourInput(){
    auto&o=gTour;TourInput in;const uint64_t b=menuButtons();in.down=o.locked||o.naming?0:b&~o.previous;o.previous=b;const uint64_t d=in.down;
    const uint64_t confirm=gPs2Layout?HidNpadButton_B:HidNpadButton_A,cancel=gPs2Layout?HidNpadButton_A:HidNpadButton_B;
    in.ok=d&confirm;in.back=d&cancel;in.up=d&HidNpadButton_Up;in.dn=d&HidNpadButton_Down;in.l=d&HidNpadButton_Left;in.r=d&HidNpadButton_Right;
    in.lr=in.l?-1:in.r?1:0;in.x=d&HidNpadButton_X;in.y=d&HidNpadButton_Y;in.sl=d&(HidNpadButton_L|HidNpadButton_ZL);in.sr=d&(HidNpadButton_R|HidNpadButton_ZR);in.plus=d&HidNpadButton_Plus;
    return in;
}
static int tourMove(int sel,int n,const TourInput& in){if(n<=0)return 0;if(in.up)sel=(sel+n-1)%n;if(in.dn)sel=(sel+1)%n;return std::clamp(sel,0,n-1);}
static unsigned tourCycle(unsigned value,unsigned count,int delta){return (unsigned)(((int)value+delta%(int)count+(int)count)%(int)count);}
static uint8_t tourCycleCharacter(unsigned c,int delta){const uint32_t mask=tourUnlockedCharacters();
    for(unsigned i=0;i<tour::kCharacters;++i){c=tourCycle(c,tour::kCharacters,delta);if(mask>>c&1)return (uint8_t)c;}return 0;}
static uint8_t tourCycleCostume(unsigned c,unsigned costume,int delta){const auto l=tourCostumes(c);
    auto it=std::find(l.begin(),l.end(),costume);const unsigned i=it==l.end()?0:(unsigned)(it-l.begin());return l[tourCycle(i,(unsigned)l.size(),delta)];}
static std::vector<tui::Hint> tourHints(std::initializer_list<tui::Hint> extra,const char* okLabel="SELECT",const char* backLabel="BACK"){
    std::vector<tui::Hint> h(extra);if(backLabel)h.push_back({tourCancelIcon(),backLabel,tui::HintLeft});if(okLabel)h.push_back({tourConfirmIcon(),okLabel,tui::HintRight});return h;
}
// --- pages ---------------------------------------------------------------------------------
// v0.93 list pages in the original FIGHT SETTINGS layout: value rows, a blank row, then
// the button row where the original has CONFIRM (CONTINUE, or START ... on the last
// page). No selectable BACK row (BACK is the corner button), no D-pad hints. SELECT on a
// value row changes it as before; LEFT / RIGHT change it both ways. The one-line page
// description sits under the button row, above the hint bar.
static void tourPageMode(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;const bool saved=tourSavedInProgress();
    std::vector<tui::Row> rows={{"CLASSIC TOURNAMENT","","",false,true,true},{"ELIMINATION TOURNAMENT","","",false,true,true},{"LEAGUE TOURNAMENT","","",false,true,true}};
    if(saved)rows.push_back({std::string("RESUME ")+tourFormatName(o.state.set.format),"","",false,true,true});
    o.selected=tourMove(o.selected,(int)rows.size(),in);
    tui::MenuTitle(c,"TOURNAMENT");tui::DrawMenu(c,rows,o.selected,tui::kMenuTop,500,1,&o.motion);
    if(o.selected<3)tui::MenuDescription(c,{kTourFormatLine[o.selected]});
    else if(saved)tui::MenuDescription(c,{std::string(tourTypeName(o.state.set.type))+"  -  "+std::to_string(tour::PlayedCount(o.state))+" OF "+
            std::to_string(tour::PlayableCount(o.state))+" MATCHES PLAYED"});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    if(in.back){tourClose();return;}
    if(!in.ok)return;
    if(o.selected==0){o.classicLevel=(uint8_t)std::min(gDifficulty,4u);tourRequestPairing(4,0,TP_Classic);return;}
    if(o.selected==1||o.selected==2){tourDraftInit(o.selected==1?tour::FormatElimination:tour::FormatPoints);tourRequestPairing(4,0,TP_Players);return;}
    if(saved&&o.selected==3){o.view=0;o.standingsPage=0;if(tourPrepareNext())tourSave();
        unsigned needed=0,have=0;tourPlanControllers(tour::NextMatch(o.state),needed,have);tourRequestPairing(4,(uint8_t)needed,TP_Hub);}
}
static void tourPageClassic(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;std::vector<tui::Row> rows={{"CPU DIFFICULTY",tj::platform::DifficultyName(o.classicLevel),"",true,true,false,tui::DifficultyInk(o.classicLevel)},
        {"START TOURNAMENT","","",false,true,true}};
    o.selected=tourMove(o.selected,2,in);
    tui::MenuTitle(c,"CLASSIC TOURNAMENT");tui::DrawMenu(c,rows,o.selected,tui::kMenuTop,560,1,&o.motion);
    tui::MenuDescription(c,{kTourFormatLine[0]});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    if(o.selected==0&&(in.lr||in.ok)){o.classicLevel=(uint8_t)tourCycle(o.classicLevel,5,in.lr?in.lr:1);return;}
    if(in.back){tourSetPage(TP_Mode,0);return;}
    if(in.ok&&o.selected==1){o.classicPass=true;o.classicActive=true;o.skipPairing=true;tourClose();
        std::printf("[tournament] f=%u classic tournament selected cpuLevel=%s\n",gSwapCount,tj::platform::DifficultyName(o.classicLevel));}
}
static void tourPagePlayers(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;const bool team=tourTeamMode();const unsigned n=tourCount();
    std::vector<tui::Row> rows={{"MATCH TYPE",tourTypeName(o.set.type),"",true},{"HUMAN PLAYERS",std::to_string(o.humans),"",true},{"CPU PLAYERS",std::to_string(o.cpus),"",true},
        {"CONTINUE","","",false,true,true}};
    o.selected=tourMove(o.selected,(int)rows.size(),in);
    tui::MenuTitle(c,tourFormatName(o.set.format));tui::DrawMenu(c,rows,o.selected,tui::kMenuTop,520,1,&o.motion);
    const unsigned entrants=team?n/2:n;
    std::string line1=std::to_string(n)+(n==1?" FIGHTER":" FIGHTERS")+(team?"  -  "+std::to_string(entrants)+" TEAMS OF 2":"");
    if(o.set.format==tour::FormatElimination){const unsigned b=tour::BracketSize(std::max(2u,entrants));line1+="  -  BRACKET OF "+std::to_string(entrants<=2?2:b)+(b>entrants&&entrants>2?" - "+std::to_string(b-entrants)+" BYES":"")+"  -  "+std::to_string(entrants>1?entrants-1:0)+" MATCHES";}
    else line1+="  -  "+std::to_string(entrants*(entrants-1)/2)+" MATCHES";   // League: everyone meets everyone once
    const unsigned pads=tourConnectedCount();
    std::string line2=std::to_string(pads)+(pads==1?" CONTROLLER":" CONTROLLERS")+" CONNECTED"+(o.humans>pads?"  -  PLAYERS SHARE CONTROLLERS BETWEEN MATCHES":"");
    const bool notice=!o.notice.empty()&&gSwapCount-o.noticeFrame<300;
    if(notice)tui::MenuDescription(c,{o.notice},{tui::kMenuValue});
    else if(o.set.type==tour::TypeTag)tui::MenuDescription(c,{line1,"TAG TEAM: ONE FIGHTER OF EACH TEAM IN THE ARENA AT A TIME"});
    else tui::MenuDescription(c,{line1,line2},{tui::kMenuLabel,o.humans>pads?tui::kMenuValue:tui::kMenuLabel});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    const int d=in.lr?in.lr:(in.ok&&o.selected<3?1:0);
    if(d&&o.selected<3){
        if(o.selected==0){o.set.type=(uint8_t)tourCycle(o.set.type,3,d);}
        else if(o.selected==1){int h=(int)o.humans+d;if(h<0)h=std::min(32,32-(int)o.cpus);if(h+(int)o.cpus>32)h=0;o.humans=(uint8_t)h;}
        else{int k=(int)o.cpus+d;if(k<0)k=32-(int)o.humans;if(k+(int)o.humans>32)k=0;o.cpus=(uint8_t)k;}
        tourDefaultTeams();tourAssignCpus();tourNormalizeColors();tourNotice("");return;
    }
    if(in.back){tourSetPage(TP_Mode,o.set.format==tour::FormatElimination?1:2);return;}
    if(in.ok&&o.selected==3){
        if(n<2){tourNotice("AT LEAST TWO FIGHTERS ARE NEEDED");return;}
        if(team&&(n<4||(n&1))){tourNotice("TEAM MATCHES NEED AN EVEN NUMBER OF FIGHTERS (AT LEAST 4)");return;}
        tourNotice("");tourSetPage(TP_Settings,0);
    }
}
static std::vector<uint8_t> tourArenaChoices(){std::vector<uint8_t> v;const uint32_t a=tourAllowedArenas();for(unsigned i=0;i<13;++i)if(a>>i&1)v.push_back((uint8_t)i);return v;}
static void tourPageSettings(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;auto&s=o.set;const auto arenas=tourArenaChoices();
    std::string arena=s.arenaMode==tour::ArenaRandom?"RANDOM":s.arenaMode==tour::ArenaRotate?"ROTATE":tourArenaName(s.arenaFixed);
    static const char* cpuModes[3]={"RANDOM","CHOOSE","SAME CHARACTER"};
    std::vector<tui::Row> rows={{"CPU DIFFICULTY",tj::platform::DifficultyName(s.difficulty),"",true,true,false,tui::DifficultyInk(s.difficulty)},{"TIME LIMIT",kTourTimeNames[s.timeLimit],"",true},
        {"ARENA",arena,"",true},{"CPU VS CPU MATCHES",s.cpuWatch?"WATCH":"SIMULATE","",true},{"CPU FIGHTERS",cpuModes[s.cpuSelect],"",true}};
    const bool same=s.cpuSelect==tour::CpuSame;
    if(same){rows.push_back({"SAME CHARACTER",tourCharacterName(s.sameCharacter),"",true});rows.push_back({"CPU SKINS",s.sameSkinsRandom?"RANDOM":"CHOOSE","",true});}
    rows.push_back({"CONTINUE","","",false,true,true});const int values=(int)rows.size()-1;
    o.selected=tourMove(o.selected,(int)rows.size(),in);
    tui::MenuTitle(c,tourFormatName(s.format));tui::DrawMenu(c,rows,o.selected,same?190:tui::kMenuTop,same?548:540,1,&o.motion);
    static const char* help[]={"CPU STRENGTH IN EVERY TOURNAMENT MATCH.","TIEBREAK GAMES AND PLAYOFFS ARE ALWAYS UNLIMITED.",
        "RANDOM, ROTATE THROUGH YOUR UNLOCKED ARENAS, OR ONE ARENA.","CPU-ONLY MATCHES ARE SIMULATED OR PLAYED OUT TO WATCH.",
        "","EVERY CPU USES THIS CHARACTER.","SKINS FOR THE SAME-CHARACTER CPUS."};
    static const char* cpuHelp[3]={"EACH CPU STARTS WITH A RANDOM FIGHTER AND SKIN.","CHOOSE EACH CPU'S FIGHTER AND SKIN ON ITS CARD.","EVERY CPU USES ONE CHARACTER."};
    if(o.selected<values)tui::MenuDescription(c,{o.selected==4?cpuHelp[std::min<unsigned>(s.cpuSelect,2)]:help[std::min(o.selected,6)]});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    const int d=in.lr?in.lr:(in.ok&&o.selected<values?1:0);
    if(d&&o.selected<values){
        switch(o.selected){
        case 0:s.difficulty=(uint8_t)tourCycle(s.difficulty,5,d);break;
        case 1:s.timeLimit=(uint8_t)tourCycle(s.timeLimit,tour::kTimeLimits,d);break;
        case 2:{const unsigned count=(unsigned)arenas.size()+2;unsigned cur=s.arenaMode==tour::ArenaRandom?0:s.arenaMode==tour::ArenaRotate?1:
                    2+(unsigned)(std::find(arenas.begin(),arenas.end(),s.arenaFixed)-arenas.begin());
                cur=tourCycle(std::min(cur,count-1),count,d);
                if(cur==0)s.arenaMode=tour::ArenaRandom;else if(cur==1)s.arenaMode=tour::ArenaRotate;else{s.arenaMode=tour::ArenaFixed;s.arenaFixed=arenas[cur-2];}break;}
        case 3:s.cpuWatch^=1;break;
        case 4:s.cpuSelect=(uint8_t)tourCycle(s.cpuSelect,3,d);break;
        case 5:s.sameCharacter=tourCycleCharacter(s.sameCharacter,d);break;
        case 6:s.sameSkinsRandom^=1;break;}
        tourAssignCpus();return;
    }
    if(in.back){tourSetPage(TP_Players,3);return;}
    if(in.ok&&o.selected==values){tourAssignCpus();tourNormalizeColors();o.card=0;o.field=0;o.onStart=false;tourSetPage(TP_Roster,0);}
}
// Roster fields per mode.
enum TourField : uint8_t { TF_Fighter, TF_Skin, TF_Color, TF_Team, TF_TeamColor, TF_Name };
static std::vector<TourField> tourFields(){if(tourTeamMode())return {TF_Fighter,TF_Skin,TF_Team,TF_TeamColor,TF_Name};return {TF_Fighter,TF_Skin,TF_Color,TF_Name};}
// v0.92: CPU cards are edited like a player's. RANDOM only sets each CPU's starting
// fighter and skin (once per tournament); SAME CHARACTER keeps the shared fighter.
static bool tourFieldLocked(unsigned p,TourField f){
    if(tourIsHuman(p))return false;
    return f==TF_Fighter&&gTour.set.cpuSelect==tour::CpuSame;
}
// The fighter/skin fields a CPU card edits in the current CPU selection mode.
static void tourCpuFields(TourEntry& e,uint8_t*& character,uint8_t*& costume){
    const auto&s=gTour.set;character=nullptr;
    if(s.cpuSelect==tour::CpuRandom){character=&e.randomCharacter;costume=&e.randomCostume;}
    else if(s.cpuSelect==tour::CpuSame&&s.sameSkinsRandom){if(e.sameFor!=s.sameCharacter){e.sameFor=s.sameCharacter;e.sameCostume=0;}costume=&e.sameCostume;}
    else{if(s.cpuSelect==tour::CpuManual)character=&e.character;costume=&e.costume;}
}
static void tourChangeField(unsigned p,TourField f,int d){
    auto&o=gTour;auto&e=tourEntry(p);const unsigned n=tourCount();
    switch(f){
    case TF_Fighter:{uint8_t*ch=&e.character,*co=&e.costume;if(!tourIsHuman(p))tourCpuFields(e,ch,co);if(!ch)break;
        *ch=tourCycleCharacter(*ch,d);if(!tourCostumeValid(*ch,*co))*co=0;break;}
    case TF_Skin:{uint8_t ch,co;if(tourIsHuman(p)){ch=e.character;co=e.costume;e.costume=tourCycleCostume(ch,co,d);break;}
        tourCpuChoice(e,ch,co);uint8_t*fc=nullptr,*fs=nullptr;tourCpuFields(e,fc,fs);*fs=tourCycleCostume(ch,co,d);break;}
    case TF_Color:{uint32_t used=0;for(unsigned q=0;q<n;++q)if(q!=p)used|=1u<<tourEntry(q).color;
        unsigned c=e.color;for(unsigned i=0;i<32;++i){c=tourCycle(c,32,d);if(!(used>>c&1))break;}e.color=(uint8_t)c;break;}
    case TF_Team:{unsigned count[33]{};for(unsigned q=0;q<n;++q)if(q!=p)++count[tourEntry(q).team%32];
        const unsigned teams=std::min(32u,n/2+1);unsigned t=std::min<unsigned>(e.team,teams-1);
        for(unsigned i=0;i<teams;++i){t=tourCycle(t,teams,d);if(count[t]<2)break;}e.team=(uint8_t)t;o.teamsEdited=true;tourNormalizeColors();break;}
    case TF_TeamColor:{uint32_t used=0;bool present[32]{};for(unsigned q=0;q<n;++q)present[tourEntry(q).team%32]=true;
        for(unsigned t=0;t<32;++t)if(present[t]&&t!=e.team)used|=1u<<o.teamColor[t];
        unsigned c=o.teamColor[e.team%32];for(unsigned i=0;i<32;++i){c=tourCycle(c,32,d);if(!(used>>c&1))break;}o.teamColor[e.team%32]=(uint8_t)c;break;}
    case TF_Name:break;
    }
}
static void tourPageRoster(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;const unsigned n=tourCount();if(!n){tourSetPage(TP_Players,0);return;}
    o.card=std::clamp(o.card,0,(int)n-1);const auto fields=tourFields();o.field=std::clamp(o.field,0,(int)fields.size()-1);
    // navigation
    if(!o.naming){
        if(in.sl&&o.card>0){--o.card;o.onStart=false;}
        if(in.sr&&o.card+1<(int)n){++o.card;o.onStart=false;}
        if(o.onStart){if(in.up)o.onStart=false;}
        else{if(in.up)o.field=std::max(0,o.field-1);if(in.dn){if(o.field+1<(int)fields.size())++o.field;else o.onStart=true;}}
        if(!o.onStart&&in.lr&&!tourFieldLocked(o.card,fields[o.field])&&fields[o.field]!=TF_Name)tourChangeField(o.card,fields[o.field],in.lr);
        if(!o.onStart&&in.ok){const TourField f=fields[o.field];
            if(f==TF_Name||in.y){if(!tourBeginName(o.card))tourNotice("COULD NOT OPEN THE KEYBOARD");}
            else if(!tourFieldLocked(o.card,f))tourChangeField(o.card,f,1);}
        if(in.y&&!o.onStart&&!tourBeginName(o.card))tourNotice("COULD NOT OPEN THE KEYBOARD");
        if(in.x&&!o.onStart&&!tourFieldLocked(o.card,TF_Fighter)){auto&e=tourEntry(o.card);uint8_t*ch=&e.character,*co=&e.costume;if(!tourIsHuman(o.card))tourCpuFields(e,ch,co);
            if(ch){*ch=tourPickCharacter(0);*co=tourPickCostume(*ch);}}
        if(in.back){tourSetPage(TP_Settings,0);return;}
        if((o.onStart&&in.ok)||in.plus){
            const std::string problem=tourDraftProblem();
            if(!problem.empty()){tourNotice(problem);}
            else if(tourSavedInProgress()){tourSetPage(TP_Replace,0);return;}
            else if(tourStart()){unsigned needed=0,have=0;tourPlanControllers(tour::NextMatch(o.state),needed,have);tourSetPage(TP_Hub,0);return;}
        }
    }
    tourBuildDraft();
    const unsigned pages=(n+3)/4,page=(unsigned)o.card/4;
    c.Title("TOURNAMENT","CHOOSE FIGHTERS");
    c.Text("PAGE "+std::to_string(page+1)+" OF "+std::to_string(pages),1236,78,.5f,tui::kCream,tui::Right);
    c.Text(std::to_string(page*4+1)+"-"+std::to_string(std::min(n,page*4+4))+" OF "+std::to_string(n),44,78,.5f,tui::kCream,tui::Left);
    for(unsigned i=0;i<4&&page*4+i<n;++i){const unsigned p=page*4+i;std::vector<tui::CardField> f;
        const auto&q=o.draft.part[p];
        for(auto fld:fields){tui::CardField cf;cf.locked=tourFieldLocked(p,fld);
            switch(fld){
            case TF_Fighter:cf.label="FIGHTER";cf.value=tourCharacterName(q.character);break;
            case TF_Skin:{cf.label="SKIN";const auto l=tourCostumes(q.character);auto it=std::find(l.begin(),l.end(),q.costume);
                cf.value=q.costume==0?"DEFAULT":"SKIN "+std::to_string((it-l.begin())+1);if(l.size()>1&&!cf.locked)cf.value+=" / "+std::to_string(l.size());
                cf.icon=tui::SpCostume0+o.names.costumeIcon[q.character%11][q.costume%5];break;}
            case TF_Color:cf.label="COLOR";cf.value=std::to_string(q.color+1);cf.swatch=tour::PaletteColor(q.color);break;
            case TF_Team:cf.label="TEAM";cf.value=tour::TeamLabel(q.team);break;
            case TF_TeamColor:cf.label="TEAM COLOR";cf.value=std::to_string(q.color+1);cf.swatch=tour::PaletteColor(q.color);break;
            case TF_Name:cf.label="NAME";cf.value=q.name[0]?std::string(q.name,strnlen(q.name,sizeof q.name)):"DEFAULT";cf.cycle=false;break;}
            f.push_back(cf);}
        tui::DrawCard(c,o.draft,p,o.names,30+i*307.f,104,296,478,(int)p==o.card&&!o.onStart,o.field,f);
    }
    tui::DrawMenu(c,{{"START TOURNAMENT","","",false,true,true}},o.onStart?0:-1,604,640,.85f);
    // One centred line under START TOURNAMENT: a notice, otherwise the CPU fighter rule.
    if(!o.notice.empty()&&gSwapCount-o.noticeFrame<300)c.TextFit(o.notice,640,648,.46f,700,tui::kGoldBright,tui::Center);
    else if(o.set.cpuSelect==tour::CpuRandom)c.TextFit("CPU FIGHTERS START RANDOM - ANY CARD CAN BE CHANGED.",640,650,.42f,700,tui::kMenuLabel,tui::Center);
    else if(o.set.cpuSelect==tour::CpuSame)c.TextFit("SAME CHARACTER - CPU SKINS CAN BE CHANGED.",640,650,.42f,700,tui::kMenuLabel,tui::Center);
    std::vector<tui::Hint> h={{tui::SpButtonY,"RENAME"},{tui::SpWhite,"L/R PLAYER"}};
    for(auto&x:tourHints({},o.onStart?"SELECT":"CHANGE"))h.push_back(x);tui::Hints(c,h);
}
static void tourPageReplace(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;o.selected=tourMove(o.selected,2,in);tui::MenuTitle(c,"START A NEW TOURNAMENT?");
    tui::DrawMenu(c,{{"NO - KEEP THE SAVED TOURNAMENT","","",false,true,true},{"YES - START THE NEW ONE","","",false,true,true}},o.selected,216.7f,560,1,&o.motion);
    tui::MenuDescription(c,{std::string(o.state.set.format==tour::FormatElimination?"AN ":"A ")+tourFormatName(o.state.set.format)+" IS IN PROGRESS ("+std::to_string(tour::PlayedCount(o.state))+" OF "+std::to_string(tour::PlayableCount(o.state))+" MATCHES PLAYED).",
        "STARTING THE NEW TOURNAMENT REPLACES IT."});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    if(in.back||(in.ok&&o.selected==0)){tourSetPage(TP_Roster,0);o.onStart=true;return;}
    if(in.ok&&tourStart())tourSetPage(TP_Hub,0);
}
static void tourDrawBoard(tui::Canvas& c,bool champion){
    auto&o=gTour;const auto&t=o.state;const int next=tour::NextMatch(t);
    const bool elim=tour::Elimination(t);const bool playoffBracket=!elim&&(t.playoff==tour::PlayoffBracket||(t.playoff==tour::PlayoffDone&&t.match.size()>t.regular&&t.match.back().sides==2));
    std::string sub=tourFormatName(t.set.format);if(t.set.type!=tour::TypeMelee)sub+=std::string(" - ")+tourTypeName(t.set.type);
    if(!elim&&o.view==1&&playoffBracket)sub="LEAGUE TOURNAMENT - PLAYOFF BRACKET";
    c.Title(champion?"CHAMPION":"TOURNAMENT",sub);
    const float bottom=600;
    if(elim||(o.view==1&&playoffBracket)){
        tui::BracketOptions bo;bo.highlight=champion?-1:next;bo.champion=champion||t.complete;
        if(!elim){bo.kind=tour::KindPlayoff;bo.group=t.playoffGroup;}
        const int views=tui::BracketViewCount(t,bo);if(o.view<0||o.view>=views)o.view=0;bo.view=o.view;
        tui::DrawBracket(c,t,o.names,bo,104,bottom);
        if(views>1)c.TextFit("VIEW: "+tui::BracketViewName(t,bo)+"  ("+std::to_string(o.view+1)+"/"+std::to_string(views)+")",1240,78,.44f,420,tui::kCream,tui::Right);
    }else{
        tui::StandingsOptions so;so.page=o.standingsPage;so.champion=champion||t.complete;so.highlightEntrant=-1;
        tui::DrawStandings(c,t,o.names,so,104,bottom);
    }
    const bool recent=!o.notice.empty()&&gSwapCount-o.noticeFrame<60*12;
    if(champion||t.complete){c.TextFit(tui::EntrantName(t,t.champion,o.names)+" WINS THE "+tourFormatName(t.set.format)+"!",640,606,.66f,1200,tui::kGoldBright,tui::Center);}
    else if(next>=0){
        std::string line=tourMatchTitle(t,next)+":  "+tourMatchLine(t,next);const auto&x=t.match[next];
        if(x.series)line+="  (SERIES "+std::to_string(x.winsA)+"-"+std::to_string(x.winsB)+")";
        c.TextFit((recent?o.notice:"NEXT - "+line),640,606,.52f,1200,recent?tui::kGreen:tui::kGoldBright,tui::Center);
        if(recent)c.TextFit("NEXT - "+line,640,634,.44f,1200,tui::kCream,tui::Center);
    }
}
static void tourPageHub(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;auto&t=o.state;
    if(t.set.format==tour::FormatNone){tourSetPage(TP_Mode,0);return;}
    if(t.complete){tourSetPage(TP_Champion,0);return;}
    const int m=tour::NextMatch(t);if(m<0){tourSetPage(TP_Mode,0);return;}
    const bool elim=tour::Elimination(t);const bool playoffBracket=!elim&&t.playoff==tour::PlayoffBracket;
    // view / page switching
    if(in.sl||in.sr){const int d=in.sr?1:-1;
        if(elim){tui::BracketOptions bo;const int v=tui::BracketViewCount(t,bo);o.view=(int)tourCycle((unsigned)std::max(0,o.view),(unsigned)v,d);}
        else{const int pages=tui::StandingsPages(t)+(playoffBracket?1:0);int cur=o.view==1?pages-1:o.standingsPage;cur=(int)tourCycle((unsigned)cur,(unsigned)pages,d);
            if(playoffBracket&&cur==pages-1){o.view=1;}else{o.view=0;o.standingsPage=cur;}}}
    tourDrawBoard(c,false);
    const bool human=tour::HumanMatch(t,m);
    bool views=false;{tui::BracketOptions bo;if(!elim){bo.kind=tour::KindPlayoff;bo.group=t.playoffGroup;}
        views=elim?tui::BracketViewCount(t,bo)>1:(tui::StandingsPages(t)>1||playoffBracket);}
    std::vector<tui::Hint> extra={{tui::SpButtonX,"MENU"}};if(views)extra.push_back({tui::SpWhite,elim?"L/R VIEW":"L/R PAGE"});
    auto hints=tourHints({},human?"NEXT MATCH":t.set.cpuWatch?"WATCH CPU MATCH":"NEXT MATCH","SAVE AND EXIT");hints.insert(hints.begin(),extra.begin(),extra.end());
    tui::Hints(c,hints);
    if(in.back){tourSave();tourClose();std::printf("[tournament] f=%u saved and returned to the main menu\n",gSwapCount);return;}
    if(in.x){tourSetPage(TP_Menu,0);return;}
    if(in.ok){tourSetPage(TP_Intro,0);}
}
static void tourPageMenu(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;auto&t=o.state;const int m=tour::NextMatch(t);const bool cpuNext=m>=0&&!tour::HumanMatch(t,m);
    std::vector<std::string> ids;std::vector<tui::Row> rows;
    auto add=[&](const char* id,const std::string& label){ids.push_back(id);rows.push_back({label,"","",false,true,true});};
    if(cpuNext)add("sim","SIMULATE THIS CPU MATCH");
    add("simall","SIMULATE ALL CPU MATCHES");add("pads","CONTROLLERS");add("exit","SAVE AND EXIT");add("abandon","ABANDON TOURNAMENT");
    o.selected=tourMove(o.selected,(int)rows.size(),in);
    tui::MenuTitle(c,"TOURNAMENT MENU");tui::DrawMenu(c,rows,o.selected,tui::kMenuTop,560,1,&o.motion);
    tui::MenuDescription(c,{"THE TOURNAMENT IS SAVED AFTER EVERY RESULT."});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    if(in.back){tourSetPage(TP_Hub,0);return;}
    if(!in.ok)return;const std::string id=ids[o.selected];
    if(id=="sim"){tourSimulate(m);tourSetPage(t.complete?TP_Champion:TP_Hub,0);}
    else if(id=="simall"){unsigned n=0;int k;while((k=tour::NextMatch(t))>=0&&!tour::HumanMatch(t,k)&&n<2048){tourSimulate(k);++n;}
        tourNotice(std::to_string(n)+(n==1?" CPU MATCH SIMULATED":" CPU MATCHES SIMULATED"));tourSetPage(t.complete?TP_Champion:TP_Hub,0);}
    else if(id=="pads"){unsigned needed=0,have=0;tourPlanControllers(m,needed,have);tourRequestPairing(4,(uint8_t)needed,TP_Hub);}
    else if(id=="exit"){tourSave();tourClose();}
    else if(id=="abandon")tourSetPage(TP_Abandon,0);
}
static void tourBeginLaunch(int m){
    gTour.launch=true;gTour.launchMatch=m;gTour.locked=true; // board stays up, input ignored, until the front end launches
    std::printf("[tournament] f=%u launch requested match=%d %s\n",gSwapCount,m,tourLogName(tourMatchLine(gTour.state,m)).c_str());
}
static void tourPageIntro(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;auto&t=o.state;const int m=tour::NextMatch(t);if(m<0){tourSetPage(TP_Hub,0);return;}
    const auto&x=t.match[m];const bool human=tour::HumanMatch(t,m);
    unsigned needed=0,have=0;const bool padsOk=tourPlanControllers(m,needed,have);
    tui::MatchIntro mi;
    for(unsigned s=0;s<tour::SideCount(x);++s){std::string who;const int e=x.side[s];
        if(e>=0)for(unsigned k=0;k<t.ent[e].members;++k){const unsigned p=t.ent[e].member[k];if(!t.part[p].human)continue;
            if(!who.empty())who+="  ";const uint8_t ctl=o.controllerOf[p];
            who+=(t.ent[e].members>1?tui::ParticipantTag(t,p)+": ":"")+(ctl<4?"CONTROLLER "+std::to_string(ctl+1):std::string("NO CONTROLLER"));}
        mi.controller.push_back(who.empty()?"CPU":who);}
    mi.arena=x.arena<tour::kArenas?tourArenaName(x.arena):"RANDOM ARENA";
    const bool unlimited=tour::UnlimitedTime(t,m);
    mi.rules=std::string(unlimited||t.set.timeLimit==0?"UNLIMITED TIME":kTourTimeNames[t.set.timeLimit])+"  -  CPU "+tj::platform::DifficultyName(t.set.difficulty)+"  -  ONE ROUND";
    if(x.series)mi.series="TIEBREAK SERIES  "+std::to_string(x.winsA)+" - "+std::to_string(x.winsB)+"  -  FIRST TO 2 WINS";
    else if(x.kind==tour::KindPlayoff)mi.series="PLAYOFF FOR FIRST PLACE - NO STATISTICS";
    c.Title("TOURNAMENT",tourMatchTitle(t,m));tui::DrawMatchIntro(c,t,m,o.names,mi,100);
    if(!padsOk)c.TextFit("THIS MATCH NEEDS "+std::to_string(needed)+" CONTROLLERS - "+std::to_string(have)+" CONNECTED",640,640,.5f,1180,tui::kRed,tui::Center);
    else if(needed>0)c.TextFit("PASS THE CONTROLLERS AS SHOWN, THEN PRESS "+std::string(gPs2Layout?"B":"A")+" TO FIGHT",640,640,.46f,1180,tui::kCream,tui::Center);
    const char* action=!padsOk?"CONTROLLERS":human?"FIGHT":t.set.cpuWatch?"WATCH":"SIMULATE";
    std::vector<tui::Hint> h={{tui::SpButtonX,"CONTROLLERS"}};if(!human&&t.set.cpuWatch)h.push_back({tui::SpButtonY,"SIMULATE"});else if(!human)h.push_back({tui::SpButtonY,"WATCH"});
    for(auto&k:tourHints({},action))h.push_back(k);tui::Hints(c,h);
    if(in.back){tourSetPage(TP_Hub,0);return;}
    if(in.x||(in.ok&&!padsOk)){tourRequestPairing(4,(uint8_t)std::max(needed,1u),TP_Intro);return;}
    if(!human&&in.y){if(t.set.cpuWatch){tourSimulate(m);tourSetPage(t.complete?TP_Champion:TP_Hub,0);}else tourBeginLaunch(m);return;}
    if(in.ok){if(!human&&!t.set.cpuWatch){tourSimulate(m);tourSetPage(t.complete?TP_Champion:TP_Hub,0);}else tourBeginLaunch(m);}
}
static void tourPageAbandon(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;o.selected=tourMove(o.selected,2,in);tui::MenuTitle(c,"ABANDON TOURNAMENT?");
    tui::DrawMenu(c,{{"NO - KEEP PLAYING","","",false,true,true},{"YES - ABANDON IT","","",false,true,true}},o.selected,216.7f,560,1,&o.motion);
    tui::MenuDescription(c,{"THE SAVED BRACKET, STANDINGS AND RESULTS WILL BE DELETED."});
    tui::Hints(c,tourHints({}),tui::kMenuHintY);
    if(in.back||(in.ok&&o.selected==0)){tourSetPage(TP_Hub,0);return;}
    if(in.ok){const tour::Book keep=o.book;o.state=tour::State{};o.book=keep;tourSave();std::printf("[tournament] f=%u abandoned\n",gSwapCount);tourSetPage(TP_Mode,0);}
}
static void tourPageChampion(tui::Canvas& c,const TourInput& in){
    auto&o=gTour;auto&t=o.state;if(!t.complete){tourSetPage(TP_Hub,0);return;}
    const bool elim=tour::Elimination(t);
    if(elim){
        if(in.sl||in.sr){tui::BracketOptions bo;o.view=(int)tourCycle((unsigned)std::max(0,o.view),(unsigned)tui::BracketViewCount(t,bo),in.sr?1:-1);}
        tourDrawBoard(c,true);
    }else{
        // League: the victory screen first, then (L/R) the final standings pages and
        // the playoff bracket when one decided the title.
        const bool pb=t.match.size()>t.regular&&t.match.back().sides==2&&t.playoff==tour::PlayoffDone;
        const int pages=tui::StandingsPages(t),views=1+pages+(pb?1:0);
        if(in.sl||in.sr)o.champView=(int)tourCycle((unsigned)std::clamp(o.champView,0,views-1),(unsigned)views,in.sr?1:-1);
        if(o.champView<=0){
            c.Title("CHAMPION",std::string("LEAGUE TOURNAMENT")+(t.set.type!=tour::TypeMelee?std::string(" - ")+tourTypeName(t.set.type):std::string()));
            tui::DrawLeagueChampion(c,t,o.names,104,600);
            c.TextFit(tui::EntrantName(t,t.champion,o.names)+" WINS THE LEAGUE TOURNAMENT!",640,606,.66f,1200,tui::kGoldBright,tui::Center);
        }else{if(pb&&o.champView==views-1)o.view=1;else{o.view=0;o.standingsPage=o.champView-1;}tourDrawBoard(c,true);}
    }
    {tui::BracketOptions bo;const bool multi=elim?tui::BracketViewCount(t,bo)>1:true;
     auto hints=tourHints({},"FINISH",nullptr);if(multi)hints.insert(hints.begin(),tui::Hint{tui::SpWhite,elim?"L/R VIEW":"L/R STANDINGS"});tui::Hints(c,hints);}
    if(in.ok){std::printf("[tournament] f=%u finished champion=%s\n",gSwapCount,tourEntrantName(t,t.champion).c_str());
        const tour::Book keep=o.book;o.state=tour::State{};o.book=keep;tourSave();tourClose();}
}
// Original menu sounds for the tournament screens, from what a button press changed:
// a new screen (select / back), a moved cursor, a changed value, or a refused action.
struct TourUiState { TourPage page;int selected,card,field,view,standings,champView;bool onStart,overlay,naming,launch,pairing;uint64_t values;std::string notice; };
static uint64_t tourHashBytes(uint64_t h,const void*p,size_t n){const uint8_t*b=(const uint8_t*)p;for(size_t i=0;i<n;++i){h^=b[i];h*=1099511628211ull;}return h;}
static TourUiState tourUiState(){
    const auto&o=gTour;uint64_t h=1469598103934665603ull;
    h=tourHashBytes(h,&o.set,sizeof o.set);h=tourHashBytes(h,&o.humans,1);h=tourHashBytes(h,&o.cpus,1);h=tourHashBytes(h,&o.classicLevel,1);
    h=tourHashBytes(h,o.human.data(),sizeof(TourEntry)*o.human.size());h=tourHashBytes(h,o.cpu.data(),sizeof(TourEntry)*o.cpu.size());h=tourHashBytes(h,o.teamColor,sizeof o.teamColor);
    return {o.page,o.selected,o.card,o.field,o.view,o.standingsPage,o.champView,o.onStart,o.overlay,o.naming,o.launch,o.pairing,h,o.notice};
}
static void tourUiSound(const TourInput& in,const TourUiState& b){
    if(!in.down)return;const TourUiState a=tourUiState();
    if(a.page!=b.page||a.overlay!=b.overlay||a.launch!=b.launch||a.pairing!=b.pairing||(a.naming&&!b.naming)){tourSound(in.back?SfxBack:SfxSelect);return;}
    if(a.selected!=b.selected||a.card!=b.card||a.field!=b.field||a.view!=b.view||a.standings!=b.standings||a.champView!=b.champView||a.onStart!=b.onStart){tourSound(SfxMove);return;}
    if(a.values!=b.values){tourSound(SfxChange);return;}
    if(a.notice!=b.notice&&!a.notice.empty()){tourSound(SfxError);return;}
}
static void tourOverlayFrame(){
    auto&o=gTour;
    if(featureScreen()!=4){tourClose();return;}
    const uint32_t zero=0;guestWrite(0x15C4710,&zero,4); // original menu inactivity timer (attract mode)
    syncMenuTheme();   // v0.93: the home menu's BG1 (blue) / BG2 (red) backdrop
    tourKeyboardFrame();
    TourInput in=tourInput();
    tui::Canvas c(&o.atlas);c.tick=gSwapCount;
    const TourUiState uiBefore=tourUiState();bool uiSounded=false;
    for(int pass=0;pass<3&&o.overlay;++pass){
    const TourPage before=o.page;c.q.clear();c.Backdrop();
    switch(o.page){
    case TP_Mode:tourPageMode(c,in);break;
    case TP_Classic:tourPageClassic(c,in);break;
    case TP_Players:tourPagePlayers(c,in);break;
    case TP_Settings:tourPageSettings(c,in);break;
    case TP_Roster:tourPageRoster(c,in);break;
    case TP_Replace:tourPageReplace(c,in);break;
    case TP_Hub:tourPageHub(c,in);break;
    case TP_Menu:tourPageMenu(c,in);break;
    case TP_Intro:tourPageIntro(c,in);break;
    case TP_Abandon:tourPageAbandon(c,in);break;
    case TP_Champion:tourPageChampion(c,in);break;
    }
    if(!uiSounded){uiSounded=true;tourUiSound(in,uiBefore);}
    if(o.page==before)break;in=TourInput{}; // a page change draws the new page in the same frame
    }
    if(!uiSounded)tourUiSound(in,uiBefore); // the overlay closed (back to the original menus)
    if(o.overlay)tourPresent(c);
    // v0.94: the name typed so far, above the system keyboard
    if(o.overlay&&o.naming)drawKeyboardEntry("PARTICIPANT NAME","EMPTY KEEPS THE DEFAULT NAME",false);
}
// --- original front-end bridge --------------------------------------------------------
static bool tourWriteMatch(uint32_t fe,int m){
    auto&o=gTour;auto&t=o.state;const auto&x=t.match[m];const uint32_t s11=featureRead<uint32_t>(fe+0x30);
    uint8_t sig[8]{};static const uint8_t commit[8]={0x83,0xEC,0x30,0xA1,0x0C,0x47,0x5C,0x01};
    if(!s11||!probeGuest(0x25EB0,sig,8)||std::memcmp(sig,commit,8))return false;
    unsigned needed=0,have=0;if(!tourPlanControllers(m,needed,have))return false;
    const unsigned sides=tour::SideCount(x);const bool tag=t.set.type==tour::TypeTag,teamMode=tour::TeamMode(t.set.type);
    for(auto&sl:o.slot)sl=TourSlot{};
    struct Fighter{unsigned p;unsigned side;};std::vector<Fighter> fighters;
    for(unsigned s=0;s<sides;++s){const int e=x.side[s];if(e<0)return false;for(unsigned k=0;k<t.ent[e].members;++k)fighters.push_back({t.ent[e].member[k],s});}
    if(fighters.size()>4||fighters.size()<2)return false;
    // Melee/Team: a human's controller port is the slot index (0x26221), so humans
    // take the slot of their controller. Tag: port = slot type - 3 (0x26213).
    for(const auto&f:fighters)if(t.part[f.p].human&&!tag){const uint8_t c=o.controllerOf[f.p];if(c>3||o.slot[c].participant>=0)return false;o.slot[c].participant=(int8_t)f.p;o.slot[c].side=(uint8_t)f.side;}
    for(const auto&f:fighters){if(t.part[f.p].human&&!tag)continue;
        unsigned i=0;while(i<4&&o.slot[i].participant>=0)++i;if(i>=4)return false;o.slot[i].participant=(int8_t)f.p;o.slot[i].side=(uint8_t)f.side;}
    bool ok=true;const uint8_t type=t.set.type;ok&=guestWrite(s11+0xA0,&type,1);
    for(auto&v:o.teamSide)v=-1;o.teams=0;
    for(unsigned i=0;i<4;++i){auto&sl=o.slot[i];const int p=sl.participant;
        const auto*q=p>=0?&t.part[p]:nullptr;
        sl.type=!q?2:!q->human?1:tag?(uint8_t)(3+o.controllerOf[p]):0;sl.controller=q&&q->human?o.controllerOf[p]:0xFF;
        const uint8_t teamSetting=teamMode?sl.side:(uint8_t)i,character=q?q->character:0,costume=q&&tourCostumeValid(q->character,q->costume)?q->costume:0,zero=0;
        sl.team=teamSetting;
        ok&=guestWrite(s11+0x2DD8+i*0x84,&sl.type,1)&&guestWrite(s11+0x31E8+i*0x84,&teamSetting,1);
        ok&=guestWrite(fe+0x4AF+i*0x17,&character,1)&&guestWrite(fe+0x4A8+i*0x17,&zero,1)&&guestWrite(fe+0x4AC+i*0x17,&costume,1);
    }
    // The commit numbers the used teams in ascending team-setting order.
    if(teamMode){for(unsigned s=0;s<sides;++s)o.teamSide[o.teams++]=(int8_t)s;}
    else for(unsigned i=0;i<4;++i)if(o.slot[i].participant>=0)o.teamSide[o.teams++]=(int8_t)o.slot[i].side;
    const uint8_t arena=x.arena<tour::kArenas?x.arena:4,noOriginalTournament=0;
    ok&=guestWrite(fe+0x501,&arena,1)&&guestWrite(fe+0x508,&noOriginalTournament,1);
    // Match rules: the tournament's time limit, none for tiebreak games and playoffs.
    if(ok){if(!o.optionsHeld){o.savedTime=featureRead<uint32_t>(0x16A264,0x1518);o.optionsHeld=true;}
        const uint32_t time=tour::UnlimitedTime(t,m)?0xFFFFFFFFu:kTourTimes[t.set.timeLimit];ok&=guestWrite(0x16A264,&time,4);}
    return ok&&o.teams==sides;
}
static void tourRestoreOptions(){
    auto&o=gTour;if(o.optionsHeld){guestWrite(0x16A264,&o.savedTime,4);o.optionsHeld=false;}
    const uint8_t safe=(uint8_t)std::min(gDifficulty,2u);guestWrite(0x16A269,&safe,1);
}
// Called from H_ModeTransition (after every original front-end screen update).
static bool tourModeTransition(CpuState&s,uint32_t fe,uint32_t old){
    auto&o=gTour;const uint32_t next=s.r[EAX];
    if(old!=4)return false;
    if(o.pairing){o.pairing=false;std::printf("[tournament] f=%u controller applet max=%u humans=%u\n",gSwapCount,o.pairingMax,o.pairingHumans);
        showControllerPairing(o.pairingMax,o.pairingHumans);o.locked=false;o.previous=menuButtons();tourSetPage(o.afterPairing,o.afterPairing==TP_Players?3:0);s.r[EAX]=old;return false;}
    if(o.launch){o.launch=false;const int m=o.launchMatch;
        if(m>=0&&m==tour::NextMatch(o.state)&&tourWriteMatch(fe,m)){
            const uint32_t ret=kHookBase|H_TourLaunch;s.r[ESP]-=4;
            if(guestWrite(s.r[ESP],&ret,4)){s.r[ECX]=featureRead<uint32_t>(fe+0x30);s.eip=0x25EB0;o.phase=TPh_Launching;o.liveMatch=m;o.launchFrame=gSwapCount;
                std::printf("[tournament] f=%u commit original slot setup match=%d type=%s slots=%d/%d/%d/%d types=%u/%u/%u/%u teams=%u costumes=%u/%u/%u/%u\n",gSwapCount,m,tourTypeName(o.state.set.type),
                    o.slot[0].participant,o.slot[1].participant,o.slot[2].participant,o.slot[3].participant,o.slot[0].type,o.slot[1].type,o.slot[2].type,o.slot[3].type,o.teams,
                    featureRead<uint8_t>(fe+0x4AC),featureRead<uint8_t>(fe+0x4AC+0x17),featureRead<uint8_t>(fe+0x4AC+0x2E),featureRead<uint8_t>(fe+0x4AC+0x45));return true;}
            s.r[ESP]+=4;
        }
        tourRestoreOptions();
        std::printf("[tournament] f=%u WARNING launch refused match=%d\n",gSwapCount,m);tourNotice("THE MATCH COULD NOT BE STARTED");o.locked=false;s.r[EAX]=old;return false;
    }
    if(o.overlay){s.r[EAX]=old;return false;}
    if(o.returnHub){o.returnHub=false;if(tourPrepareNext())tourSave();o.noticeFrame=gSwapCount;if(tourOpen(o.state.complete?TP_Champion:TP_Hub))s.r[EAX]=old;return false;}
    if(o.classicPass){
        // CLASSIC: resume the main menu's own TOURNAMENT choice (4 -> 11, 508=1).
        o.classicPass=false;const uint8_t one=1;if(guestWrite(fe+0x508,&one,1))s.r[EAX]=11;
        return false;
    }
    if(next==11&&featureRead<uint8_t>(fe+0x508)==1){
        if(!o.loaded)tourLoadProfile();o.classicActive=false;
        if(tourOpen(TP_Mode)){const uint8_t zero=0;guestWrite(fe+0x508,&zero,1);s.r[EAX]=old;
            if(tourSavedInProgress())o.selected=3;} // a saved tournament: RESUME first
        return false;
    }
    return false;
}
// The original pairing at 4 -> 11 is skipped once after the tournament's own applet.
static bool tourSkipModePairing(){if(gTour.skipPairing){gTour.skipPairing=false;return true;}return false;}
static bool tourLaunchContinue(CpuState&s){
    auto&o=gTour;const uint32_t fe=s.r[EBP];const auto&t=o.state;
    bool ok=o.phase==TPh_Launching&&featureRead<uint8_t>(fe+0x500)==o.teams&&featureRead<uint8_t>(fe+0x502)==4&&o.liveMatch>=0;
    // Each original team record must hold exactly the planned fighters: team index
    // = side (Team/Tag) or the rank of the used slot (Melee).
    const bool teamMode=tour::TeamMode(t.set.type);unsigned rank=0;int8_t teamOfSlot[4]={-1,-1,-1,-1};
    for(unsigned i=0;i<4;++i)if(o.slot[i].participant>=0)teamOfSlot[i]=(int8_t)(teamMode?o.slot[i].side:rank++);
    for(unsigned team=0;ok&&team<o.teams;++team){
        unsigned expected=0;const unsigned have=featureRead<uint8_t>(fe+0x4A7+team*0x17);
        for(unsigned i=0;i<4;++i){if(teamOfSlot[i]!=(int)team)continue;++expected;const auto&q=t.part[o.slot[i].participant];bool found=false;
            for(unsigned k=0;k<have&&k<3;++k)if(featureRead<uint8_t>(fe+0x4B5+team*0x17+k)==i)
                found=featureRead<uint8_t>(fe+0x4AF+team*0x17+k)==q.character&&featureRead<uint8_t>(fe+0x4A4+team*0x17+k)==(q.human?0:1);
            ok&=found;}
        ok&=have==expected;
    }
    if(!ok){o.phase=TPh_Idle;o.liveMatch=-1;tourRestoreOptions();tourNotice("THE MATCH COULD NOT BE STARTED");o.locked=false;
        std::printf("[tournament] f=%u WARNING original commit produced an unexpected table; launch cancelled fe=%08X teams=%u/%u family=%u records=",gSwapCount,fe,
            featureRead<uint8_t>(fe+0x500),o.teams,featureRead<uint8_t>(fe+0x502));
        for(unsigned team=0;team<4;++team){std::printf("%u:",featureRead<uint8_t>(fe+0x4A7+team*0x17));
            for(unsigned k=0;k<3;++k)std::printf("%u/%u/%u%s",featureRead<uint8_t>(fe+0x4B5+team*0x17+k),featureRead<uint8_t>(fe+0x4AF+team*0x17+k),featureRead<uint8_t>(fe+0x4A4+team*0x17+k),k<2?",":" ");}
        std::printf("\n");s.r[EAX]=4;}
    else{s.r[EAX]=0x16;gHostMenuOpen=false;o.overlay=false;o.locked=false;for(auto& neutral:gAfterPairingNeutral)neutral=true;
        o.koTeam=o.perfectTeam=o.timeTeam=-1;o.timeTie=0;o.timeSeen=false;o.decided=false;o.after=TA_Hub;o.resultText.clear();
        const auto&x=t.match[o.liveMatch];o.lastArena=x.arena;
        // fighter team setting -> the colour its entrant has on the bracket / table
        int8_t colorOfTeam[4]={-1,-1,-1,-1};
        for(unsigned i=0;i<4;++i){const auto&sl=o.slot[i];if(sl.participant<0||sl.team>=4||sl.side>=tour::kMaxSides)continue;const int e=x.side[sl.side];
            if(e>=0&&e<t.entrants)colorOfTeam[sl.team]=(int8_t)(t.ent[e].color%tour::kPaletteSize);}
        playerColorsBegin(colorOfTeam);
        std::printf("[tournament] f=%u launching match=%d arena=%u (%s) time=%08X %s\n",gSwapCount,o.liveMatch,x.arena,tourArenaName(x.arena).c_str(),featureRead<uint32_t>(0x16A264),
            tourLogName(tourMatchLine(t,o.liveMatch)).c_str());}
    s.eip=gFeatureTrampoline[H_ModeTransition-80];return s.eip!=0;
}
// Called from H_DifficultyMatchSync while the original match is being built.
static unsigned tourMatchDifficulty(unsigned level){
    auto&o=gTour;
    if(o.phase!=TPh_Launching){
        if(o.classicActive){const uint32_t fe=featureRead<uint32_t>(featureMaster()+0x4D4);if(fe&&featureRead<uint8_t>(fe+0x508)==1)return o.classicLevel;}
        return level;
    }
    o.phase=TPh_Live;o.liveEpoch=gMatchEpoch+1;o.sawRunning=false;
    std::printf("[tournament] f=%u match built match=%d cpuLevel=%s\n",gSwapCount,o.liveMatch,tj::platform::DifficultyName(o.state.set.difficulty));
    return o.state.set.difficulty;
}
// Round-over hooks (only meaningful while a tournament match is live).
static void tourRoundKO(unsigned team){if(gTour.phase==TPh_Live&&gTour.koTeam<0){gTour.koTeam=(int8_t)team;std::printf("[tournament] f=%u knockout team=%u\n",gSwapCount,team);}}
static void tourRoundPerfect(unsigned team){if(gTour.phase==TPh_Live){gTour.perfectTeam=(int8_t)team;std::printf("[tournament] f=%u purrfect team=%u\n",gSwapCount,team);}}
static void tourRoundTimeUp(unsigned winner){
    auto&o=gTour;if(o.phase!=TPh_Live||o.timeSeen)return;o.timeSeen=true;o.timeTeam=winner<4?(int8_t)winner:-1;o.timeTie=0;
    // Tie mask: teams sharing the highest average health (the original's own
    // comparison at 0x41F17 decides winner vs. draw; this only names the tied teams).
    const uint32_t master=featureMaster();const unsigned teams=std::min<unsigned>(featureRead<uint8_t>(master+0x1C8E5),4);float avg[4]{};float best=-1e30f;
    for(unsigned t=0;t<teams;++t){const uint32_t rec=master+0x1C6E0+t*0x2C;const unsigned n=std::min<unsigned>(featureRead<uint8_t>(rec+1),3);float sum=0;
        for(unsigned k=0;k<n;++k)sum+=featureRead<float>(featureRead<uint32_t>(rec+8+k*4)+0x559C);avg[t]=n?sum/n:0;best=std::max(best,avg[t]);}
    for(unsigned t=0;t<teams;++t)if(std::fabs(avg[t]-best)<=std::max(1e-4f,std::fabs(best)*1e-5f))o.timeTie|=(uint8_t)(1u<<t);
    std::printf("[tournament] f=%u time up winner=%u tie=%X health=%.2f/%.2f/%.2f/%.2f\n",gSwapCount,winner,o.timeTie,avg[0],avg[1],avg[2],avg[3]);
}
// In the original Quick Game a drawn round (time up, equal health) is simply played
// again. Tournament rules score draws (league point, knockout tiebreak series,
// playoff replay), so a drawn round ends a tournament match: the original match-over
// flag (master+27D, as set at 0x172EC for decided rounds) is raised here.
static void tourRoundEnd(){
    auto&o=gTour;if(o.phase!=TPh_Live)return;
    const uint32_t draw=featureRead<uint32_t>(0x184668,0);if(!draw)return;
    const uint32_t master=featureMaster();const uint8_t one=1;
    if(master&&guestWrite(master+0x27D,&one,1))std::printf("[tournament] f=%u drawn round ends the tournament match (tie=%X)\n",gSwapCount,o.timeTie);
}
static void tourFinishMatch(){
    auto&o=gTour;auto&t=o.state;const int m=o.liveMatch;if(m<0||m>=(int)t.match.size())return;
    const uint32_t draw=featureRead<uint32_t>(0x184668,1),team=featureRead<uint32_t>(0x18466C,99);
    tour::Result r;const auto sideOf=[&](int tm)->int{return tm>=0&&tm<o.teams?o.teamSide[tm]:-1;};
    if(o.koTeam>=0&&!draw){r.winnerSide=(int8_t)sideOf(o.koTeam);r.end=tour::EndKO;r.perfect=o.perfectTeam==o.koTeam;}
    else if(o.timeSeen&&!draw&&o.timeTeam>=0){r.winnerSide=(int8_t)sideOf(o.timeTeam);r.end=tour::EndTime;}
    else if(!draw&&team<4){r.winnerSide=(int8_t)sideOf((int)team);r.end=o.timeSeen?tour::EndTime:tour::EndKO;}
    else{r.winnerSide=-1;r.end=tour::EndDraw;uint8_t mask=0;
        if(o.timeSeen&&o.timeTie)for(unsigned tm=0;tm<o.teams;++tm)if(o.timeTie>>tm&1){const int sd=sideOf((int)tm);if(sd>=0)mask|=(uint8_t)(1u<<sd);}
        r.drawMask=__builtin_popcount(mask)>=2?mask:0;}
    if(r.winnerSide<0&&r.end!=tour::EndDraw){r.end=tour::EndDraw;}
    std::printf("[tournament] f=%u match over match=%d originalDraw=%u originalTeam=%u ko=%d perfect=%d time=%d timeTeam=%d -> side=%d end=%u\n",gSwapCount,m,draw,team,o.koTeam,o.perfectTeam,
        o.timeSeen,o.timeTeam,r.winnerSide,r.end);
    const tour::State before=t;
    if(tourCommit(m,r))o.resultText=tourDescribe(before,m,r);
}
// Per presented frame (H_Swap).
static void tournamentFrame(){
    auto&o=gTour;
    if(o.phase==TPh_Launching&&featureScreen()==4&&gSwapCount-o.launchFrame>600){o.phase=TPh_Idle;o.liveMatch=-1;o.returnHub=true;tourRestoreOptions();playerColorsRestore("launch timeout");
        std::printf("[tournament] f=%u WARNING launch did not start a match; returning to the hub\n",gSwapCount);}
    if(o.phase==TPh_Live||o.phase==TPh_Result){
        const int screen=featureScreen();
        if(screen>=0){ // back in the original front end
            if(o.phase==TPh_Live){tourNotice("MATCH ABANDONED - IT CAN BE PLAYED AGAIN NOW");std::printf("[tournament] f=%u match %d abandoned before a result\n",gSwapCount,o.liveMatch);o.returnHub=true;}
            else o.returnHub=o.after==TA_Hub;
            std::printf("[tournament] f=%u back in the front end screen=%d after=%s\n",gSwapCount,screen,o.returnHub?"tournament":"main menu");
            o.phase=TPh_Idle;o.liveMatch=-1;tourRestoreOptions();playerColorsRestore("front end");
        }else if(o.phase==TPh_Live&&gMatchEpoch>=o.liveEpoch){
            playerColorsFrame();
            const uint32_t master=featureMaster();const uint8_t over=master?featureRead<uint8_t>(master+0x27D,0):0;
            if(!over)o.sawRunning=true;
            else if(o.sawRunning){tourFinishMatch();o.phase=TPh_Result;o.overFrame=gSwapCount;o.released=false;o.promptFrame=0;tourRestoreOptions();}
        }else if(o.phase==TPh_Result){
            // Custom result prompt: the original prompt (HUD master+1C8FC) shows the
            // tournament strings (QUIT & SAVE / CONTINUE, H_FeatureText). Its countdown
            // (+9A0, 600 frames from message 0x105; +998 single-player variant) is held
            // until the player chooses; the choice expires it, which takes the original
            // QUIT path back to the front end. No input reaches the original prompt.
            const uint32_t hud=featureRead<uint32_t>(featureMaster()+0x1C8FC);
            bool prompt=false;
            if(hud&&!featureRead<uint8_t>(hud+0x9A4,1))for(uint32_t off:{0x9A0u,0x998u}){
                const uint32_t left=featureRead<uint32_t>(hud+off,0);
                if(left>0&&left<=0x2D0){prompt=true;const uint32_t hold=o.decided?1u:0x258u;if(left!=hold)guestWrite(hud+off,&hold,4);}}
            if(prompt&&!o.promptFrame){o.promptFrame=gSwapCount;std::printf("[tournament] f=%u result prompt shown (held until input)\n",gSwapCount);}
            if(prompt&&!o.decided){
                const uint64_t b=menuButtons();if(!b)o.released=true;
                const uint64_t confirm=gPs2Layout?HidNpadButton_B:HidNpadButton_A,cancel=gPs2Layout?HidNpadButton_A:HidNpadButton_B;
                if(o.released&&gSwapCount-o.promptFrame>=30&&(b&(confirm|cancel))){
                    o.decided=true;o.after=(b&confirm)?TA_Hub:TA_MainMenu;if(o.after==TA_MainMenu)tourSave();
                    std::printf("[tournament] f=%u result choice=%s\n",gSwapCount,o.after==TA_Hub?"continue":"quit-and-save");}
            }
        }
    }
    // v0.93: after a match the bracket / league table comes back on the first front-end
    // frame (the original main menu used to fade in for ~16 frames before the next
    // mode transition opened it).
    if(o.returnHub&&!o.overlay&&!gProfileOverlay.active&&featureScreen()==4){
        o.returnHub=false;if(tourPrepareNext())tourSave();o.noticeFrame=gSwapCount;
        const bool opened=tourOpen(o.state.complete?TP_Champion:TP_Hub);
        std::printf("[tournament] f=%u returned straight to the %s (opened=%u)\n",gSwapCount,o.state.complete?"champion screen":tour::Elimination(o.state)?"bracket":"league table",opened);
    }
    if(o.overlay&&!gProfileOverlay.active)tourOverlayFrame();
}
// fillXInput filter: while the tournament result prompt is up, the original prompt
// receives no input at all (the host decides, see tournamentFrame).
static void tourFilterInput(unsigned port,uint8_t st[24]){
    (void)port;auto&o=gTour;if(o.phase!=TPh_Result||featureScreen()>=0)return;
    // Safety: if the original prompt never appears (20 s), the original keeps control.
    if(!o.promptFrame&&gSwapCount-o.overFrame>1200){static uint32_t warned=0;if(warned!=o.overFrame){warned=o.overFrame;
        std::printf("[tournament] f=%u WARNING result prompt not detected; original input restored\n",gSwapCount);}return;}
    std::memset(st+4,0,20);
}
// Tournament strings for the original prompt and the in-match names (H_FeatureText).
// The original names a fighter "PLAYER n" by its slot (fighter+7021 = slot, 0x40900)
// and "TEAM A".. by its team setting (fighter+7022, 0x40950): during a tournament
// match those become the participants' and teams' tournament names.
static std::string tourGameText(std::string s){for(auto&c:s){if(c=='\x01')c='-';c=(char)std::toupper((unsigned char)c);}return s.substr(0,31);}
static bool tourOverrideString(unsigned index,uint32_t& out){
    auto&o=gTour;if(!gTourStrings||(o.phase!=TPh_Live&&o.phase!=TPh_Result))return false;
    const auto&t=o.state;std::string text;unsigned at=0;
    auto slotName=[&](unsigned i)->std::string{const int p=o.slot[i].participant;return p>=0&&p<t.participants?tourGameText(tui::ParticipantName(t,(unsigned)p,o.names)):"";};
    auto sideName=[&](unsigned side)->std::string{if(o.liveMatch<0)return "";const auto&x=t.match[o.liveMatch];
        return side<tour::SideCount(x)&&x.side[side]>=0?tourGameText(tui::EntrantName(t,x.side[side],o.names)):"";};
    switch(index){
    case 0x7F:case 0xDE:text="\x08O QUIT & SAVE";at=0;break;
    case 0x81:text="\x08X CONTINUE";at=32;break;
    case 0x12:text=slotName(0);at=64;break;
    case 0x13:text=slotName(1);at=96;break;
    case 0xA1:text=slotName(2);at=128;break;
    case 0xA2:text=slotName(3);at=160;break;
    case 0xBA:case 0xAE:if(tour::TeamMode(t.set.type))text=sideName(0);at=192;break;
    case 0xBB:case 0xAF:if(tour::TeamMode(t.set.type))text=sideName(1);at=224;break;
    case 0x32:if(tour::TeamMode(t.set.type))text=sideName(0);at=256;break;
    case 0x33:if(tour::TeamMode(t.set.type))text=sideName(1);at=288;break;
    default:return false;
    }
    if(text.empty())return false;
    char buf[32]{};std::snprintf(buf,sizeof buf,"%s",text.c_str());if(!guestWrite(gTourStrings+at,buf,sizeof buf))return false;
    out=gTourStrings+at;return true;
}
