#include "host_menu.h"
#include "menu_motion.h"
#include "prompt_geometry.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cmath>

namespace tj::platform {
namespace {
struct Glyph {uint8_t code,x0,y0,x1,y1;};
std::array<Glyph,124> glyphs{};
MenuDraw drawMenu=nullptr;
int atlasW=0,atlasH=0;uint64_t animation=0;
// v0.93: menu backdrop texture slot - 1 = BG1 (blue), 4 = BG2 (red), as the game's theme
unsigned backdropSlot=1;bool redBackdrop=false;
// Slot 2 holds the font (top left 256x256) with the SPRK burst and the button icons
// beside it, so the host menus can use the original list style (see DrawHostMenu).
struct Piece{float x0=0,y0=0,x1=0,y1=0;bool ok=false;PromptShape prompt{};};
Piece burst,burstGold,icons[5]; // A B X Y D-pad; burstGold: SPR2, the red theme's flare
uint32_t read32(const uint8_t* p){uint32_t n;std::memcpy(&n,p,4);return n;}
const Glyph* glyph(unsigned char c){
    // The original font indexes its capital-looking letters by lowercase ASCII.
    c=(unsigned char)std::tolower(c);
    for(auto&g:glyphs)if(g.code==c&&g.x1>g.x0&&g.y1>g.y0)return &g;
    if(c!='?')return glyph('?');return nullptr;
}
float width(const std::string& s,float scale){float x=0;
    for(unsigned char c:s){const auto*g=glyph(c);x+=(c==' '?10.f:g?float(g->x1-g->x0)*.8f+1.f:10.f)*scale;}return x;}
void text(std::vector<MenuQuad>& q,const std::string& s,float x,float y,float scale,uint32_t tint){
    for(unsigned char c:s){const auto*g=glyph(c);if(c!=' '&&g){
        const float w=float(g->x1-g->x0)*.8f*scale,h=float(g->y1-g->y0)*scale;
        q.push_back({x,y,w,h,float(g->x0)/atlasW,float(g->y0)/atlasH,float(g->x1)/atlasW,float(g->y1)/atlasH,tint,2});
    }x+=(c==' '?10.f:g?float(g->x1-g->x0)*.8f+1.f:10.f)*scale;}
}
inline float y2(float y){return y+2;}
// Original menu text metrics (tui::kMenuAdvance / kMenuHeight, measured from the
// original FIGHT SETTINGS screen): advance = glyph cell width x 1.36, height x 0.96.
constexpr float kAdvance=1.36f,kHeight=.96f;
float menuWidth(const std::string& s,float k){float x=0;
    for(unsigned char c:s){const auto*g=glyph(c);x+=(c==' '?15.f:g?float(g->x1-g->x0):15.f)*kAdvance*k;}return x;}
float menuText(std::vector<MenuQuad>& q,const std::string& s,float x,float y,float k,uint32_t tint){
    for(unsigned char c:s){const auto*g=glyph(c);if(c!=' '&&g){
        const float w=float(g->x1-g->x0)*kAdvance*k,h=float(g->y1-g->y0)*kHeight*k;
        q.push_back({x,y,w,h,float(g->x0)/atlasW,float(g->y0)/atlasH,float(g->x1)/atlasW,float(g->y1)/atlasH,tint,2});
    }x+=(c==' '?15.f:g?float(g->x1-g->x0):15.f)*kAdvance*k;}return x;
}
// Centred on 640; shrinks to maxWidth keeping the vertical centre.
void menuCentered(std::vector<MenuQuad>& q,const std::string& s,float y,float k,uint32_t tint,float maxWidth=1100){
    const float w=menuWidth(s,k);if(w>maxWidth&&w>0){const float f=maxWidth/w;y+=30*kHeight*k*(1-f)*.5f;k*=f;}
    menuText(q,s,640-menuWidth(s,k)*.5f,y,k,tint);
}
void piece(std::vector<MenuQuad>& q,const Piece& p,float x,float y,float w,float h,uint32_t tint){
    if(p.ok)q.push_back({x,y,w,h,p.x0/atlasW,p.y0/atlasH,p.x1/atlasW,p.y1/atlasH,tint,2});}
void centered(std::vector<MenuQuad>& q,const std::string& s,float y,float scale,uint32_t tint,float maxWidth=1100){
    const float actual=width(s,scale);if(actual>maxWidth)scale*=maxWidth/actual;
    const float x=640-width(s,scale)*.5f;
    text(q,s,x+3,y+4,scale,0xB0001638);text(q,s,x,y,scale,tint);
}
}
// Named resources are resolved from the user's installed XMF. No copyrighted
// pixels or glyph tables are embedded in the homebrew source or executable.
tj::assets::DecodedTexture LoadNamedMenuTexture(const std::string& path,const char name[4]){
    tj::assets::DecodedTexture bad;FILE* f=std::fopen(path.c_str(),"rb");if(!f)return bad;
    if(std::fseek(f,0,SEEK_END)!=0){std::fclose(f);return bad;}long length=std::ftell(f);
    if(length<56||length>16*1024*1024){std::fclose(f);return bad;}std::rewind(f);
    std::vector<uint8_t> bytes((size_t)length);const size_t got=std::fread(bytes.data(),1,bytes.size(),f);std::fclose(f);if(got!=bytes.size())return bad;
    auto span=[&](uint64_t at,uint64_t n){return at<=bytes.size()&&n<=bytes.size()-at;};
    const auto*p=bytes.data();if(std::memcmp(p,"XMF1",4))return bad;
    const uint32_t count=read32(p+12);const uint64_t tx=56ull+read32(p+36),ids=tx+read32(p+40),pixels=ids+4ull+count*8ull;
    if(!count||count>4096||!span(tx,4ull+count*16ull)||!span(ids,4ull+count*8ull)||!span(pixels,0)||std::memcmp(p+tx,"TXMF",4)||std::memcmp(p+ids,"IDSF",4))return bad;
    for(unsigned i=0;i<count;++i){const uint64_t entry=tx+4+i*16ull;if(std::memcmp(p+entry+12,name,4))continue;
        const uint64_t header=tx+read32(p+entry+4);if(!span(header,20))return bad;
        const uint64_t data=pixels+read32(p+header+4);if(!span(data,0))return bad;
        const uint32_t fmt=read32(p+header+12);const int w=1<<((fmt>>20)&15),h=1<<((fmt>>24)&15),code=(fmt>>8)&255;
        if(w>2048||h>2048||!w||!h||(code!=0xC&&code!=0xE&&code!=0xF))return bad;
        return tj::assets::DecodeDxtPixels(p+data,bytes.size()-(size_t)data,code,w,h);
    }return bad;
}
bool ConfigureHostMenu(const std::string& root,const uint8_t* metrics,size_t size,MenuUpload upload,MenuDraw draw){
    if(drawMenu)return true;if(!metrics||size!=sizeof glyphs||!upload||!draw)return false;
    auto background=LoadNamedMenuTexture(root+"/GFX/FE/BG1.xmf","BG10");
    auto font=LoadNamedMenuTexture(root+"/GFX/SFX/FONT.xmf","FONT");
    if(!background.ok||!font.ok||font.width>256||font.height>256)return false;
    std::array<Glyph,124> checked;std::memcpy(checked.data(),metrics,size);
    for(auto&g:checked)if(g.x0>g.x1||g.y0>g.y1||g.x1>font.width||g.y1>font.height)return false;
    tj::assets::DecodedTexture sheet;sheet.width=512;sheet.height=256;sheet.rgba.assign(512*256,0);sheet.ok=true;sheet.hasAlpha=true;sheet.format="RGBA";
    auto blit=[&](const tj::assets::DecodedTexture& t,int x,int y,Piece* out){
        if(!t.ok||x+t.width>sheet.width||y+t.height>sheet.height)return;
        for(int r=0;r<t.height;++r)std::memcpy(&sheet.rgba[(size_t)(y+r)*sheet.width+x],&t.rgba[(size_t)r*t.width],(size_t)t.width*4);
        if(out)*out={x+.5f,y+.5f,x+t.width-.5f,y+t.height-.5f,true,MeasurePrompt(t.rgba.data(),t.width,t.height)};};
    blit(font,0,0,nullptr);
    burst=Piece{};burstGold=Piece{};for(auto&i:icons)i=Piece{};
    blit(LoadNamedMenuTexture(root+"/GFX/FE/FE.xmf","SPRK"),258,0,&burst);  // optional art: missing pieces are skipped
    blit(LoadNamedMenuTexture(root+"/GFX/FE/FE.xmf","SPR2"),258,128,&burstGold);
    static const char* names[5]={"BUTX","BUTC","BUTS","BUTT","DPAD"};
    for(unsigned i=0;i<5;++i)blit(LoadNamedMenuTexture(root+"/GFX/SFX/FONT.xmf",names[i]),388+(int)(i%3)*36,(int)(i/3)*36,&icons[i]);
    if(!upload(1,background)||!upload(2,sheet))return false;
    // The original menus draw BG1 or BG2 by the progression theme flag (0x1F9C0); a
    // missing BG2 keeps the blue backdrop.
    auto red=LoadNamedMenuTexture(root+"/GFX/FE/BG2.xmf","BG20");redBackdrop=red.ok&&upload(4,red);backdropSlot=1;
    glyphs=checked;atlasW=sheet.width;atlasH=sheet.height;drawMenu=draw;return true;
}
// The original list style (as the tournament menus, tui::DrawMenu): centred title at
// y 109, rows 50.25 apart from y 216.7 with the last one (RETURN / BACK) after a blank
// row, the selected row 15 % larger on the blue burst, "LABEL   VALUE" rows shown as
// LABEL:VALUE with the value in orange, button hints in the bottom corners.
bool DrawHostMenu(const std::string& title,const std::vector<std::string>& rows,int selected,const std::string& footer,const std::vector<HostHint>& hints,
                  MenuMotion* motion,uint32_t tick){
    if(!drawMenu||rows.empty()||rows.size()>8)return false;
    std::vector<MenuQuad> q;q.reserve(1500);q.push_back({0,0,1280,720,0,0,1,1,0xFFFFFFFF,backdropSlot});
    constexpr uint32_t label=0xFFFFFFFF,value=0xFFFFC808;
    menuCentered(q,title,109,1.36f,label);
    const size_t n=rows.size();const bool gap=n>=3;const float inkH=30*kHeight,top=216.7f;
    const float slots=float(n+(gap?1:0));
    float pitch=50.25f;if(slots>1)pitch=std::min(pitch,(560-top-inkH)/(slots-1));
    const float k=std::min(1.f,pitch/50.25f*1.04f);
    if(motion)MenuMotionUpdate(*motion,selected>=0&&selected<(int)n?selected:-1,tick);
    for(size_t i=0;i<n;++i){const bool active=int(i)==selected;
        const float slot=float(i+(gap&&i==n-1?1:0)),cy=top+slot*pitch+inkH*k*.5f;
        std::string a=rows[i],b;const size_t split=a.find("   ");
        if(split!=std::string::npos){b=a.substr(split);a=a.substr(0,split)+":";b.erase(0,b.find_first_not_of(' '));}
        // v0.93: the original selection motion (menu_motion.h) when the caller keeps one
        const float grow=motion?MenuRowScale(*motion,int(i),tick):active?1.15f:1.f;
        float kk=k*grow;float w=menuWidth(a+b,kk),wFull=menuWidth(a+b,k*1.15f);if(wFull>1100){kk*=1100/wFull;w*=1100/wFull;wFull=1100;}
        if(active){const float pulse=motion?MenuBurstScale(*motion,tick):1.f,bw=std::min((wFull+360*k)*pulse,1240.f),bh=88*k*pulse;const bool gold=backdropSlot==4&&burstGold.ok;piece(q,gold?burstGold:burst,640-bw*.5f,cy-bh*.5f,bw,bh,gold?kMenuGlowGold:kMenuGlowBlue);}
        const float x=menuText(q,a,640-w*.5f,cy-inkH*kk*.5f,kk,label);
        if(!b.empty())menuText(q,b,x,cy-inkH*kk*.5f,kk,value);
    }
    if(hints.empty()){if(!footer.empty())menuCentered(q,footer,630,.62f,label);drawMenu(q);return true;}
    // v0.94: the description line sits just above the hint bar (as tui::MenuDescription),
    // below the last row in any case
    if(!footer.empty()){const float lastBottom=top+float(n-1+(gap?1:0))*pitch+inkH*k*1.1f,lh=30*kHeight*.56f;
        menuCentered(q,footer,std::max(kDescriptionBottom-lh,lastBottom+8),.56f,label);}
    AppendHostMenuHints(q,hints);drawMenu(q);return true;
}
bool AppendHostMenuHints(std::vector<MenuQuad>& q,const std::vector<HostHint>& hints){
    if(!drawMenu)return false;
    constexpr uint32_t label=0xFFFFFFFF;constexpr float inkH=30*kHeight;
    // One footer renderer for Profiles, Settings and the Achievements page.
    // Circle layout cell 45, baseline 644; identical actual visible-ink fitting.
    const float size=45,kh=.75f,gapIcon=31,spacing=46,cy=644;
    auto iconOf=[&](char b)->const Piece*{switch(b){case 'A':return &icons[0];case 'B':return &icons[1];case 'X':return &icons[2];case 'Y':return &icons[3];case '+':return &icons[4];default:return nullptr;}};
    auto width=[&](const HostHint& h){const Piece* p=iconOf(h.button);return (p&&p->ok?size+gapIcon:0.f)+menuWidth(h.label,kh);};
    auto group=[&](int side){float w=0;int c=0;for(const auto&h:hints)if(h.side==side){w+=width(h);++c;}return c?w+spacing*(c-1):0.f;};
    auto draw=[&](const HostHint& h,float x){const Piece* p=iconOf(h.button);
        if(p&&p->ok){const auto r=FitPrompt(x+size*.5f,cy,p->prompt);Piece full=*p;full.x0-=.5f;full.y0-=.5f;full.x1+=.5f;full.y1+=.5f;piece(q,full,r.x,r.y,r.w,r.h,0xFFFFFFFF);x+=size+gapIcon;}menuText(q,h.label,x,cy-inkH*kh*.5f,kh,label);};
    float x=91;for(const auto&h:hints)if(h.side==2){draw(h,x);x+=width(h)+spacing;}
    x=1176-group(1);for(const auto&h:hints)if(h.side==1){draw(h,x);x+=width(h)+spacing;}
    x=640-group(0)*.5f;for(const auto&h:hints)if(h.side==0){draw(h,x);x+=width(h)+spacing;}
    return true;
}
bool DrawControllerHint(const std::string& label){if(!drawMenu)return false;std::vector<MenuQuad> q;
    centered(q,label,664,.9f,0xFFFFD457,1180);drawMenu(q);return true;}
bool DrawHostTextEntry(const std::string& title,const std::string& typed,int cursor,unsigned count,unsigned limit,const std::string& note,uint32_t tick,bool backdrop){
    if(!drawMenu)return false;
    std::vector<MenuQuad> q;q.reserve(400);
    if(backdrop)q.push_back({0,0,1280,720,0,0,1,1,0xFFFFFFFF,backdropSlot});
    else q.push_back({0,0,1280,720,0,0,1,1,0xC0000814,backdropSlot});   // dim the page behind
    constexpr uint32_t label=0xFFFFFFFF,gold=0xFFFFC808;
    menuCentered(q,title,109,1.2f,label);
    // solid colours: one texel inside the font's 'I' stroke, stretched
    const Glyph* solidGlyph=glyph('i');const float su=solidGlyph?(solidGlyph->x0+solidGlyph->x1)*.5f/atlasW:0,sv=solidGlyph?(solidGlyph->y0+solidGlyph->y1)*.5f/atlasH:0;
    auto solid=[&](float x,float y,float w,float h,uint32_t c){if(solidGlyph)q.push_back({x,y,w,h,su,sv,su,sv,c,2});};
    // the box sits in the upper half: the system keyboard covers the lower half
    const float bx=170,by=176,bw=940,bh=92;
    solid(bx-3,by-3,bw+6,bh+6,0xC0FFC808);solid(bx,by,bw,bh,0xF0000A28);
    float k=1.f;const float maxW=bw-60;const float w=menuWidth(typed,k);if(w>maxW&&w>0)k*=maxW/w;
    const float inkH=30*kHeight*k,ty=by+bh*.5f-inkH*.5f,tx=640-menuWidth(typed,k)*.5f;
    menuText(q,typed,tx,ty,k,gold);
    // caret (blinks once a second)
    if((tick/30)%2==0){const int at=std::max(0,std::min(cursor,(int)typed.size()));
        const float cx=tx+menuWidth(typed.substr(0,(size_t)at),k)+(at?2.f:0.f);solid(cx-2,ty-4,4,inkH+8,label);}
    menuText(q,std::to_string(count)+"/"+std::to_string(limit),bx+bw-menuWidth(std::to_string(count)+"/"+std::to_string(limit),.5f)-14,by+bh+12,.5f,label);
    if(!note.empty())menuText(q,note,bx+14,by+bh+12,.5f,label);
    drawMenu(q);return true;
}
float HostTextWidth(const std::string& s,float scale){return width(s,scale);}
bool DrawHostBoard(const std::string& title,const std::vector<BoardText>& items,const std::vector<std::string>& rows,int selected,float rowsTop,const std::string& footer){
    if(!drawMenu||rows.size()>8||items.size()>96)return false;
    std::vector<MenuQuad> q;q.reserve(4000);q.push_back({0,0,1280,720,0,0,1,1,0xFFFFFFFF,backdropSlot});
    // Dim panel behind the board keeps small text legible over the original backdrop.
    q.push_back({70,108,1140,rowsTop-118,0,0,1,1,0x8C000A20,1});
    centered(q,title,30,1.40f,0xFFFFD457);
    for(const auto&t:items){float x=t.x;if(t.align){const float w=width(t.text,t.scale);x-=t.align==1?w*.5f:w;}
        text(q,t.text,x+2,y2(t.y),t.scale,0xA0001638);text(q,t.text,x,t.y,t.scale,t.color);}
    const float pulse=1.04f+.03f*std::sin(float(animation++%180)*.07f);
    const float step=rows.size()>4?40.f:46.f;
    for(size_t i=0;i<rows.size();++i){const bool active=int(i)==selected;const float y=rowsTop+step*i;
        if(active){text(q,">",150,y+1,1.15f,0xFFFFD457);text(q,"<",1104,y+1,1.15f,0xFFFFD457);}
        centered(q,rows[i],y,active?.98f*pulse:.86f,active?0xFFFFF0A0:0xFFFFCF48,880);
    }
    centered(q,footer,662,.78f,0xFFFFE5A2,1160);drawMenu(q);return true;
}
void DestroyHostMenu(){drawMenu=nullptr;atlasW=atlasH=0;animation=0;backdropSlot=1;redBackdrop=false;}
bool SetHostMenuTheme(bool red){backdropSlot=red&&redBackdrop?4:1;return backdropSlot==4;}
unsigned HostMenuBackdropSlot(){return backdropSlot;}
}
