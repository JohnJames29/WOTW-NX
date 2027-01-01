// Host unit tests for the v0.90 tournament logic (pure, no guest dependency).
// g++ -std=c++17 -O1 -fsanitize=address,undefined tests/tournament090_tests.cpp && ./a.out
#include "../source/runtime/platform/tournament.h"
#include <cassert>
#include <cstdio>
#include <set>
using namespace tj::platform;
static void elimination(unsigned n,unsigned humans){
    const uint8_t picks[4]={2,1,0,9};TourState t;
    assert(TourCreate(t,TourElimination,n,humans,3,TourArenaRandom,4,false,picks,0x7FF,1234));
    assert(t.matchCount==n-1);
    for(unsigned i=0;i<humans;++i)assert(t.entrant[i].player==i+1&&t.entrant[i].character==picks[i]);
    // Humans are top seeds: with humans <= n/2 no two humans meet in the first round.
    for(unsigned m=0;m<n/2;++m){const auto&x=t.match[m];if(humans<=n/2)assert(!(t.entrant[x.a].player&&t.entrant[x.b].player));}
    std::set<int> seen;for(unsigned m=0;m<n/2;++m){seen.insert(t.match[m].a);seen.insert(t.match[m].b);}assert(seen.size()==n);
    unsigned played=0;int m;
    while((m=TourNextMatch(t))>=0){
        assert(TourChooseArena(t,m,0x0FFF&~(1u<<10))<13);
        if(played==1){assert(TourRecord(t,m,-1,false));assert(t.match[m].outcome==TourPending&&t.match[m].replays==1);} // draw -> replay
        const int w=TourSimulateWinner(t,m);assert(w==t.match[m].a||w==t.match[m].b);
        assert(!TourRecord(t,m,7==w?6:(w==t.match[m].a?t.match[m].b+100:w+100),false));
        assert(TourRecord(t,m,w,true));++played;
    }
    assert(t.complete&&t.champion>=0&&played==n-1&&t.champion==t.match[n-2].winner);
    uint8_t buf[kTourFileBytes];TourBook book;book.played[1]=3;book.won[2]=9;
    assert(TourSerialize(t,book,buf,sizeof buf)==kTourFileBytes);
    TourState u;TourBook b2;assert(TourParse(buf,sizeof buf,u,b2));assert(b2.played[1]==3&&b2.won[2]==9);
    assert(u.champion==t.champion&&u.complete&&u.matchCount==t.matchCount&&std::memcmp(&u.entrant,&t.entrant,sizeof u.entrant)==0);
    buf[40]^=1;assert(!TourParse(buf,sizeof buf,u,b2));
}
static void points(unsigned n){
    const uint8_t picks[4]={0,1,2,3};TourState t;
    assert(TourCreate(t,TourPoints,n,1,1,TourArenaRotate,0,false,picks,0x3,99));
    assert(t.matchCount==n*(n-1)/2);
    std::set<std::pair<int,int>> pairs;for(unsigned m=0;m<t.matchCount;++m){auto a=t.match[m].a,b=t.match[m].b;assert(a!=b&&a>=0&&b>=0);pairs.insert({std::min(a,b),std::max(a,b)});}
    assert(pairs.size()==t.matchCount);
    // Only two characters unlocked: CPUs reuse them.
    for(unsigned i=0;i<n;++i)assert(t.entrant[i].character<2);
    int m;unsigned k=0;uint8_t last=0xFF;
    while((m=TourNextMatch(t))>=0){const uint8_t arena=TourChooseArena(t,m,0b101);assert(arena==0||arena==2);assert(arena!=last);last=arena;
        assert(TourRecord(t,m,k%4==3?-1:t.match[m].a,false));++k;}
    assert(t.complete&&k==t.matchCount);auto s=TourStandings(t);assert(s[0].entrant==t.champion);
    for(size_t i=1;i<s.size();++i)assert(s[i-1].points>=s[i].points);
    unsigned total=0;for(auto&x:s){assert(x.played==n-1);total+=x.points;}
    unsigned draws=0;for(unsigned i=0;i<t.matchCount;++i)draws+=t.match[i].outcome==TourDraw;
    assert(total==3*(t.matchCount-draws)+2*draws);
}
int main(){
    for(unsigned h=1;h<=4;++h){elimination(4,h);elimination(8,h);}
    for(unsigned n=3;n<=6;++n)points(n);
    TourState t;const uint8_t p[4]{};assert(!TourCreate(t,TourElimination,5,1,1,0,0,false,p,1,1));assert(!TourCreate(t,TourPoints,7,1,1,0,0,false,p,1,1));
    assert(!TourCreate(t,TourPoints,3,4,1,0,0,false,p,1,1));
    std::puts("tournament090: all tests passed");
}
