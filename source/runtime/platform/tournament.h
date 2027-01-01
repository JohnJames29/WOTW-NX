#pragma once
// v0.90 tournament formats (host-side logic only; no guest/platform dependency).
// Elimination: 4 or 8 entrants, single-elimination bracket of 1v1 matches.
// Points: 3..6 entrants, round-robin league of 1v1 matches, 3/1/0 points.
// Matches themselves are ordinary original Quick Game melee matches.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>
namespace tj::platform {
enum TourFormat : uint8_t { TourNone=0, TourElimination=1, TourPoints=2 };
enum TourArenaMode : uint8_t { TourArenaRandom=0, TourArenaRotate=1, TourArenaFixed=2 };
enum TourOutcome : uint8_t { TourPending=0, TourPlayed=1, TourSimulated=2, TourDraw=3 };
constexpr unsigned kTourMaxEntrants=8,kTourMaxMatches=16,kTourCharacters=11,kTourArenas=13;
struct TourEntrant { uint8_t character=0; uint8_t player=0; }; // player 0 = CPU, 1..4 = human player
struct TourMatch {
    int8_t a=-1,b=-1;          // entrant indices; -1 = decided by an earlier match
    int8_t winner=-1;          // entrant index, -1 = none yet / draw
    uint8_t outcome=TourPending,round=0;
    int8_t feedA=-1,feedB=-1;  // elimination feeder matches
    uint8_t arena=0xFF,replays=0;
};
struct TourState {
    uint8_t format=TourNone,entrants=0,humans=0,difficulty=1;
    uint8_t arenaMode=TourArenaRandom,arenaFixed=4,cpuWatch=0,complete=0;
    uint32_t seed=1;
    std::array<TourEntrant,kTourMaxEntrants> entrant{};
    std::array<TourMatch,kTourMaxMatches> match{};
    uint8_t matchCount=0,rounds=0,arenaCursor=0;int8_t champion=-1;
};
struct TourBook { uint16_t played[3]{},won[3]{}; }; // per format: completed / won by a human player
struct TourStanding { int8_t entrant=-1;uint8_t points=0,wins=0,draws=0,losses=0,played=0; };

inline uint32_t TourRandom(uint32_t& s){s^=s<<13;s^=s>>17;s^=s<<5;return s?s:(s=0x9E3779B9u);}
inline bool TourValidSize(uint8_t format,unsigned n){
    return format==TourElimination?(n==4||n==8):format==TourPoints?(n>=3&&n<=6):false;}

// characters: humans' picks (index = player-1). unlocked: bit i = character i usable.
inline bool TourCreate(TourState& t,uint8_t format,unsigned entrants,unsigned humans,unsigned difficulty,
                       uint8_t arenaMode,uint8_t arenaFixed,bool cpuWatch,const uint8_t humanChars[4],uint32_t unlocked,uint32_t seed){
    if(!TourValidSize(format,entrants)||humans<1||humans>4||humans>entrants||difficulty>4||arenaMode>TourArenaFixed)return false;
    unlocked&=(1u<<kTourCharacters)-1;if(!unlocked)unlocked=1;
    t=TourState{};t.format=format;t.entrants=(uint8_t)entrants;t.humans=(uint8_t)humans;t.difficulty=(uint8_t)difficulty;
    t.arenaMode=arenaMode;t.arenaFixed=arenaFixed;t.cpuWatch=cpuWatch;t.seed=seed?seed:0x2545F491u;uint32_t r=t.seed;
    // Seed order: human players first (P1..Pn), then CPUs with distinct random
    // characters (preferring characters no human picked, repeating only if needed).
    for(unsigned i=0;i<humans;++i){t.entrant[i].player=(uint8_t)(i+1);
        t.entrant[i].character=(humanChars&&humanChars[i]<kTourCharacters&&(unlocked>>humanChars[i]&1))?humanChars[i]:0;}
    uint32_t used=0;for(unsigned i=0;i<humans;++i)used|=1u<<t.entrant[i].character;
    for(unsigned i=humans;i<entrants;++i){
        uint32_t pool=unlocked&~used;if(!pool)pool=unlocked;
        unsigned count=0;for(unsigned c=0;c<kTourCharacters;++c)count+=pool>>c&1;
        unsigned pick=TourRandom(r)%count;unsigned c=0;
        for(;c<kTourCharacters;++c)if(pool>>c&1){if(!pick)break;--pick;}
        t.entrant[i].character=(uint8_t)c;t.entrant[i].player=0;used|=1u<<c;
        if((used&unlocked)==unlocked)used=0; // every unlocked character in use: allow repeats evenly
    }
    if(format==TourElimination){
        static const uint8_t four[4]={0,3,1,2},eight[8]={0,7,3,4,1,6,2,5};
        const uint8_t* pos=entrants==4?four:eight;const unsigned first=entrants/2;
        for(unsigned m=0;m<first;++m){auto&x=t.match[m];x.a=(int8_t)pos[m*2];x.b=(int8_t)pos[m*2+1];x.round=0;}
        unsigned prev=0,count=first,next=first;uint8_t round=1;
        while(count>1){for(unsigned m=0;m<count/2;++m){auto&x=t.match[next+m];x.feedA=(int8_t)(prev+m*2);x.feedB=(int8_t)(prev+m*2+1);x.round=round;}
            prev=next;next+=count/2;count/=2;++round;}
        t.matchCount=(uint8_t)(entrants-1);t.rounds=round;
    }else{
        // Circle method: every entrant plays once per round where possible.
        const unsigned n=entrants+(entrants&1);std::array<int,8> ring{};for(unsigned i=0;i<n;++i)ring[i]=i<entrants?(int)i:-1;
        unsigned m=0;
        for(unsigned round=0;round+1<n;++round){
            for(unsigned i=0;i<n/2;++i){int a=ring[i],b=ring[n-1-i];if(a<0||b<0)continue;
                if(round&1)std::swap(a,b);auto&x=t.match[m++];x.a=(int8_t)a;x.b=(int8_t)b;x.round=(uint8_t)round;}
            const int last=ring[n-1];for(unsigned i=n-1;i>1;--i)ring[i]=ring[i-1];ring[1]=last;
        }
        t.matchCount=(uint8_t)m;t.rounds=(uint8_t)(n-1);
    }
    return true;
}
inline int TourNextMatch(const TourState& t){
    if(t.complete)return -1;
    for(unsigned m=0;m<t.matchCount;++m){const auto&x=t.match[m];if(x.outcome==TourPending&&x.a>=0&&x.b>=0)return (int)m;}
    return -1;
}
inline bool TourHumanMatch(const TourState& t,int m){
    return m>=0&&m<t.matchCount&&t.match[m].a>=0&&t.match[m].b>=0&&(t.entrant[t.match[m].a].player||t.entrant[t.match[m].b].player);}
inline unsigned TourPlayedCount(const TourState& t){unsigned n=0;for(unsigned m=0;m<t.matchCount;++m)n+=t.match[m].outcome!=TourPending;return n;}
inline std::vector<TourStanding> TourStandings(const TourState& t){
    std::vector<TourStanding> s(t.entrants);for(unsigned i=0;i<t.entrants;++i)s[i].entrant=(int8_t)i;
    for(unsigned m=0;m<t.matchCount;++m){const auto&x=t.match[m];if(x.outcome==TourPending||x.a<0||x.b<0)continue;
        auto&a=s[x.a];auto&b=s[x.b];++a.played;++b.played;
        if(x.outcome==TourDraw||x.winner<0){++a.draws;++b.draws;a.points+=1;b.points+=1;}
        else{auto&w=x.winner==x.a?a:b;auto&l=x.winner==x.a?b:a;++w.wins;w.points+=3;++l.losses;}}
    auto headToHead=[&](int p,int q){int score=0;
        for(unsigned m=0;m<t.matchCount;++m){const auto&x=t.match[m];if(x.outcome==TourPending)continue;
            if((x.a==p&&x.b==q)||(x.a==q&&x.b==p)){if(x.winner==p)++score;else if(x.winner==q)--score;}}return score;};
    std::stable_sort(s.begin(),s.end(),[&](const TourStanding& p,const TourStanding& q){
        if(p.points!=q.points)return p.points>q.points;if(p.wins!=q.wins)return p.wins>q.wins;
        const int h=headToHead(p.entrant,q.entrant);if(h)return h>0;return p.entrant<q.entrant;});
    return s;
}
// winner: entrant index, or -1 for a draw. Returns false if the result was rejected.
// Elimination draws are replayed (the match stays pending).
inline bool TourRecord(TourState& t,int m,int winner,bool simulated){
    if(m<0||m>=t.matchCount||t.complete)return false;auto&x=t.match[m];
    if(x.outcome!=TourPending||x.a<0||x.b<0||(winner>=0&&winner!=x.a&&winner!=x.b))return false;
    if(winner<0){
        if(t.format==TourElimination){if(x.replays<255)++x.replays;return true;}
        x.outcome=TourDraw;x.winner=-1;
    }else{x.outcome=simulated?TourSimulated:TourPlayed;x.winner=(int8_t)winner;}
    if(t.format==TourElimination){
        for(unsigned n=0;n<t.matchCount;++n){auto&y=t.match[n];if(y.feedA==m)y.a=(int8_t)winner;if(y.feedB==m)y.b=(int8_t)winner;}
        if(m==t.matchCount-1){t.champion=(int8_t)winner;t.complete=1;}
    }else if(TourPlayedCount(t)==t.matchCount){t.champion=TourStandings(t)[0].entrant;t.complete=1;}
    return true;
}
inline int TourSimulateWinner(const TourState& t,int m){
    if(m<0||m>=t.matchCount)return -1;const auto&x=t.match[m];
    uint32_t r=t.seed^(0x9E3779B9u*(uint32_t)(m+1))^((uint32_t)x.replays<<24);TourRandom(r);TourRandom(r);
    return (TourRandom(r)>>7)&1?x.a:x.b;
}
// allowed: bit i = arena i selectable. Picks and records the arena for match m.
inline uint8_t TourChooseArena(TourState& t,int m,uint32_t allowed){
    if(m<0||m>=t.matchCount)return 0xFF;allowed&=(1u<<kTourArenas)-1;
    if(!allowed)return 0xFF;
    unsigned count=0;for(unsigned i=0;i<kTourArenas;++i)count+=allowed>>i&1;
    unsigned pick=0;
    if(t.arenaMode==TourArenaFixed&&(allowed>>t.arenaFixed&1))return t.match[m].arena=t.arenaFixed;
    if(t.arenaMode==TourArenaRotate)pick=t.arenaCursor++%count;
    else{uint32_t r=t.seed^(0x85EBCA6Bu*(uint32_t)(m+7))^(0xC2B2AE35u*(uint32_t)(t.match[m].replays+1));TourRandom(r);pick=TourRandom(r)%count;}
    for(unsigned i=0;i<kTourArenas;++i)if(allowed>>i&1){if(!pick)return t.match[m].arena=(uint8_t)i;--pick;}
    return 0xFF;
}

// Checked binary persistence: "TOR1", payload, FNV-1a. Parse validates every field.
constexpr size_t kTourFileBytes=4+2+16+kTourMaxEntrants*2+kTourMaxMatches*9+8+4;
inline uint32_t TourHash(const uint8_t* p,size_t n){uint32_t h=2166136261u;for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
inline size_t TourSerialize(const TourState& t,const TourBook& book,uint8_t* out,size_t size){
    if(size<kTourFileBytes)return 0;uint8_t* p=out;std::memcpy(p,"TOR1",4);p+=4;*p++=1;*p++=0;
    const uint8_t head[16]={t.format,t.entrants,t.humans,t.difficulty,t.arenaMode,t.arenaFixed,t.cpuWatch,t.complete,
        (uint8_t)t.seed,(uint8_t)(t.seed>>8),(uint8_t)(t.seed>>16),(uint8_t)(t.seed>>24),t.matchCount,t.rounds,t.arenaCursor,(uint8_t)t.champion};
    std::memcpy(p,head,16);p+=16;
    for(const auto&e:t.entrant){*p++=e.character;*p++=e.player;}
    for(const auto&m:t.match){const uint8_t b[9]={(uint8_t)m.a,(uint8_t)m.b,(uint8_t)m.winner,m.outcome,m.round,(uint8_t)m.feedA,(uint8_t)m.feedB,m.arena,m.replays};std::memcpy(p,b,9);p+=9;}
    for(unsigned f=1;f<3;++f){*p++=(uint8_t)book.played[f];*p++=(uint8_t)(book.played[f]>>8);}
    for(unsigned f=1;f<3;++f){*p++=(uint8_t)book.won[f];*p++=(uint8_t)(book.won[f]>>8);}
    const uint32_t h=TourHash(out,(size_t)(p-out));std::memcpy(p,&h,4);p+=4;
    return (size_t)(p-out);
}
inline bool TourParse(const uint8_t* in,size_t size,TourState& t,TourBook& book){
    if(size!=kTourFileBytes||std::memcmp(in,"TOR1",4)||in[4]!=1||in[5]!=0)return false;
    uint32_t h;std::memcpy(&h,in+size-4,4);if(h!=TourHash(in,size-4))return false;
    TourState s;TourBook b;const uint8_t* p=in+6;
    s.format=p[0];s.entrants=p[1];s.humans=p[2];s.difficulty=p[3];s.arenaMode=p[4];s.arenaFixed=p[5];s.cpuWatch=p[6]?1:0;s.complete=p[7]?1:0;
    s.seed=p[8]|p[9]<<8|p[10]<<16|(uint32_t)p[11]<<24;s.matchCount=p[12];s.rounds=p[13];s.arenaCursor=p[14];s.champion=(int8_t)p[15];p+=16;
    for(auto&e:s.entrant){e.character=*p++;e.player=*p++;}
    for(auto&m:s.match){m.a=(int8_t)p[0];m.b=(int8_t)p[1];m.winner=(int8_t)p[2];m.outcome=p[3];m.round=p[4];m.feedA=(int8_t)p[5];m.feedB=(int8_t)p[6];m.arena=p[7];m.replays=p[8];p+=9;}
    b.played[1]=(uint16_t)(p[0]|p[1]<<8);b.played[2]=(uint16_t)(p[2]|p[3]<<8);b.won[1]=(uint16_t)(p[4]|p[5]<<8);b.won[2]=(uint16_t)(p[6]|p[7]<<8);
    // Validate: an empty tournament slot (format None) may still carry the record book.
    if(s.format!=TourNone){
        if(!TourValidSize(s.format,s.entrants)||!s.humans||s.humans>4||s.humans>s.entrants||s.difficulty>4||s.arenaMode>TourArenaFixed||s.arenaFixed>=kTourArenas)return false;
        const unsigned expect=s.format==TourElimination?s.entrants-1u:s.entrants*(s.entrants-1u)/2u;
        if(s.matchCount!=expect)return false;
        unsigned humans=0;
        for(unsigned i=0;i<s.entrants;++i){const auto&e=s.entrant[i];if(e.character>=kTourCharacters||e.player>4)return false;
            if(e.player){if(e.player!=i+1)return false;++humans;}}
        if(humans!=s.humans)return false;
        for(unsigned i=0;i<s.matchCount;++i){const auto&m=s.match[i];
            auto ok=[&](int8_t e){return e>=-1&&e<(int)s.entrants;};
            if(!ok(m.a)||!ok(m.b)||!ok(m.winner)||m.outcome>TourDraw||m.feedA>=(int)i||m.feedB>=(int)i||(m.arena!=0xFF&&m.arena>=kTourArenas))return false;
            if(m.outcome!=TourPending&&(m.a<0||m.b<0))return false;
            if((m.outcome==TourPlayed||m.outcome==TourSimulated)&&m.winner!=m.a&&m.winner!=m.b)return false;}
        if(s.champion<-1||s.champion>=(int)s.entrants||(s.complete&&s.champion<0))return false;
    }else s=TourState{};
    t=s;book=b;return true;
}
}
