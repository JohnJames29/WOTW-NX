#pragma once
#include "../assets/xmf_texture.h"
#include <cstdint>
#include <string>
#include <vector>
namespace tj::platform {
struct MenuQuad {float x,y,w,h,u0,v0,u1,v1;uint32_t color;unsigned texture;};
using MenuUpload=bool(*)(unsigned,const tj::assets::DecodedTexture&);
using MenuDraw=void(*)(const std::vector<MenuQuad>&);
bool ConfigureHostMenu(const std::string& root,const uint8_t* metrics,size_t size,MenuUpload upload,MenuDraw draw);
tj::assets::DecodedTexture LoadNamedMenuTexture(const std::string& path,const char name[4]);
// Button hint for DrawHostMenu: button 'A','B','X','Y', '+' (D-pad) or 0 (label only);
// side 0 centre, 1 bottom right (select), 2 bottom left (back).
struct HostHint{char button;std::string label;int side;};
// Same footer geometry, texture and baseline as Profiles/Settings. Appends only
// footer quads, so full-screen pages can share it without drawing a second menu.
bool AppendHostMenuHints(std::vector<MenuQuad>& quads,const std::vector<HostHint>& hints);
// With hints: original list style with the hints in the corners and `footer` as a
// notice line above them. Without: `footer` is a plain line at the bottom.
// v0.93: the backdrop follows the game's menu theme (true = red BG2, false = blue BG1).
// Returns whether the red backdrop is in use. HostMenuBackdropSlot: the texture slot.
// v0.94: the selected row's flare as the original menus draw it: SPRK (blue) on the
// blue backdrop, SPR2 (gold) on the red one; menu descriptions end at this y, just above
// the hint bar (centre 644).
constexpr uint32_t kMenuGlowBlue = 0xA040C8FF, kMenuGlowGold = 0xB0FFC850;
constexpr float kDescriptionBottom = 610.f;
bool SetHostMenuTheme(bool red);
unsigned HostMenuBackdropSlot();
struct MenuMotion;
// motion/tick: the original selection animation (menu_motion.h); null draws it settled.
bool DrawHostMenu(const std::string& title,const std::vector<std::string>& rows,int selected,const std::string& footer,const std::vector<HostHint>& hints={},
                  MenuMotion* motion=nullptr,uint32_t tick=0);
bool DrawControllerHint(const std::string& text);
// v0.94: name entry above the inline system keyboard (which draws only its keys): the text
// typed so far in the original menu font, a caret at `cursor` (characters), `count/limit`
// and a note line. backdrop=false dims whatever was drawn this frame instead.
bool DrawHostTextEntry(const std::string& title,const std::string& text,int cursor,unsigned count,unsigned limit,const std::string& note,uint32_t tick,bool backdrop);
// v0.90 tournament board: free-positioned text items (1280x720 space) above a short menu.
struct BoardText {float x,y;std::string text;float scale;uint32_t color;int align;}; // align: 0 left, 1 centre, 2 right
float HostTextWidth(const std::string& text,float scale);
bool DrawHostBoard(const std::string& title,const std::vector<BoardText>& items,const std::vector<std::string>& rows,int selected,float rowsTop,const std::string& footer);
void DestroyHostMenu();
}
