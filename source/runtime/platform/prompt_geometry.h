#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
namespace tj::platform {
// Screen-space visible ink height, not texture/atlas/quad size. 720p layout.
constexpr float kPromptInkHeight=41.f;
struct PromptShape {int w=0,h=0;float x0=0,y0=0,x1=0,y1=0;bool Valid()const{return w>0&&h>0&&x1>x0&&y1>y0;}};
inline PromptShape MeasurePrompt(const uint32_t* pixels,int w,int h){
    PromptShape s{w,h,float(w),float(h),0,0};if(!pixels||w<=0||h<=0)return {};
    auto a=[&](int x,int y)->float{return x<0||y<0||x>=w||y>=h?0.f:float(pixels[(size_t)y*w+x]>>24);};
    // Texture filtering interpolates between pixel centres. Integer PNG boxes
    // alone miss that fringe, especially when 32px art is upscaled to 1080p.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){const float c=a(x,y);if(c<16)continue;
        const float l=a(x-1,y),r=a(x+1,y),t=a(x,y-1),b=a(x,y+1);
        if(l<16)s.x0=std::min(s.x0,x-.5f+(16-l)/(c-l));
        if(r<16)s.x1=std::max(s.x1,x+.5f+(c-16)/(c-r));
        if(t<16)s.y0=std::min(s.y0,y-.5f+(16-t)/(c-t));
        if(b<16)s.y1=std::max(s.y1,y+.5f+(c-16)/(c-b));
    }
    return s;
}
struct PromptRect {float x,y,w,h;};
inline PromptRect FitPrompt(float cx,float cy,const PromptShape&s,float height=kPromptInkHeight){
    if(!s.Valid())return {cx,cy,0,0};
    const float scale=height/(s.y1-s.y0);
    return {cx-(s.x0+s.x1)*.5f*scale,cy-(s.y0+s.y1)*.5f*scale,s.w*scale,s.h*scale};
}
// The original game's 640x480 UI is stretched to 16:9. Repair only verified
// full button quads after that transform, never arbitrary textures or 3D draws.
template<class V> unsigned NormalizePromptVertices(V*v,size_t count,unsigned prim,const PromptShape&s){
    if(!v||!s.Valid())return 0;
    const size_t group=prim==5?6:4;
    if((prim!=5&&prim!=8&&count!=4)||count%group)return 0;
    unsigned fixed=0;
    for(size_t at=0;at<count;at+=group){
        float x0=v[at].x,x1=x0,y0=v[at].y,y1=y0,u0=v[at].u,u1=u0,t0=v[at].v,t1=t0;
        bool valid=true;
        for(size_t i=at;i<at+group;++i){const auto&p=v[i];valid&=std::isfinite(p.x)&&std::isfinite(p.y)&&p.w==1;
            x0=std::min(x0,p.x);x1=std::max(x1,p.x);y0=std::min(y0,p.y);y1=std::max(y1,p.y);
            u0=std::min(u0,p.u);u1=std::max(u1,p.u);t0=std::min(t0,p.v);t1=std::max(t1,p.v);}
        if(!valid||x1<=x0||y1<=y0||std::fabs(u0)>.04f||std::fabs(u1-1)>.04f||std::fabs(t0)>.04f||std::fabs(t1-1)>.04f)continue;
        const auto r=FitPrompt((x0+x1)*320+640,360-(y0+y1)*180,s);
        for(size_t i=at;i<at+group;++i){auto&p=v[i];const float fx=(p.x-x0)/(x1-x0),fy=(y1-p.y)/(y1-y0);
            p.x=(r.x+fx*r.w)/640-1;p.y=1-(r.y+fy*r.h)/360;}
        ++fixed;
    }return fixed;
}
}
