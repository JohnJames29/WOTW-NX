// Native production allocator used by the owned x86 resource replay.
#include "../source/runtime/platform/range_allocator.h"
#include <iostream>
static tj::platform::RangeAllocator pool(0x08000000,0x0C000000);
int main(){char op;uint32_t a,b,c,d;
    while(std::cin>>op){
        if(op=='A'){std::cin>>a>>b>>c>>d;std::cout<<pool.allocate(a,b,c,d)<<std::endl;}
        else if(op=='F'){std::cin>>a;std::cout<<pool.release(a)<<std::endl;}
        else if(op=='S'){const auto s=pool.StatsNow();std::cout<<s.capacity<<' '<<s.allocated<<' '<<s.peak<<' '<<s.live<<' '<<s.totalFree<<' '<<s.largestFree<<' '<<s.allocations<<' '<<s.frees<<' '<<s.invalidFrees<<std::endl;}
        else return 2;
    }
}
