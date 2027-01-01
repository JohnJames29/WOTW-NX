// --- original front-end sounds ----------------------------------------------------------
// v0.93: shared by SAVE PROFILES and the tournament screens. They play the original menu sounds with the game's own call
// (0x705E0: thiscall on the front-end sound object at master+0x1C904, argument = the
// sound id the original screens use), issued from the front-end loop like theirs.
enum TourSfx : uint8_t { SfxMove, SfxChange, SfxSelect, SfxBack, SfxError };
static uint8_t gTourSfxQueue[4];static unsigned gTourSfxCount=0;static uint32_t gTourSfxCaller=0;
static void tourSound(TourSfx kind){
    static const uint8_t id[]={5,0x13,0x13,1,1}; // as the original screens: move, change value, select, back, refused
    if(gTourSfxCount<4)gTourSfxQueue[gTourSfxCount++]=id[kind];
}
// Called at the end of H_Swap (D3DDevice_Swap: stdcall, one argument). With a queued
// sound, Swap returns through the original sound call, which then returns to Swap's
// caller (H_TourSoundReturn) - an ordinary call in the game's own main loop.
static bool tourSwapReturn(CpuState&s){
    if(!gTourSfxCount)return false;
    const uint8_t id=gTourSfxQueue[0];for(unsigned i=1;i<gTourSfxCount;++i)gTourSfxQueue[i-1]=gTourSfxQueue[i];--gTourSfxCount;
    const uint32_t sound=featureRead<uint32_t>(featureMaster()+0x1C904),ret=kHookBase|H_TourSoundReturn,arg=id;
    uint32_t caller=0;if(!sound||!guestRead(s.r[ESP],&caller,4)||!caller)return false;
    // Swap's return address and argument slots now hold the sound call's frame.
    if(!guestWrite(s.r[ESP]+4,&arg,4)||!guestWrite(s.r[ESP],&ret,4))return false;
    gTourSfxCaller=caller;s.r[ECX]=sound;s.eip=0x705E0;std::printf("[menu-sfx] f=%u id=%u\n",gSwapCount,id);return true;
}
static bool tourSoundReturn(CpuState&s){s.r[EAX]=0;s.eip=gTourSfxCaller;return s.eip!=0;}
// A modal input layer, not a nested game loop. Retail title/audio work continues
// between these per-swap updates, including while the inline name keyboard runs.
struct ProfileOverlay {
    bool active=false,naming=false,rename=false,keyboardCreated=false,keyboardBroken=false;
    unsigned selected=0,nameSlot=0,owner=0;uint64_t previous=0;
    int decision=0;char name[128]{},notice[192]{};
    tj::platform::MenuMotion motion;   // v0.93: original selection animation
};
static ProfileOverlay gProfileOverlay;
static SwkbdInline gProfileKeyboard{};
static bool gProfileContinue=false;
static unsigned gProfileContinuePort=0;
static void profileNameAccepted(const char* text,SwkbdDecidedEnterArg*){
    std::snprintf(gProfileOverlay.name,sizeof gProfileOverlay.name,"%s",text?text:"");
    gProfileOverlay.decision=1;
}
static void profileNameCanceled(){gProfileOverlay.decision=2;}
// The inline keyboard is a library applet. v0.93: it only runs while a name is being
// entered and is closed (applet exited) as soon as the name is decided, so no
// keyboard applet is alive when another system applet (controller pairing) starts.
// v0.92 kept it running after the first profile was created; the next Quick Game
// then launched the controller applet beside it (hardware: fatal in am 2202-1044).
static bool openProfileKeyboard(const char* owner){
    auto&o=gProfileOverlay;if(o.keyboardBroken)return false;
    if(o.keyboardCreated)return true;
    Result rc=swkbdInlineCreate(&gProfileKeyboard);
    std::printf("[keyboard] create owner=%s rc=%08X\n",owner,rc);if(R_FAILED(rc))return false;
    o.keyboardCreated=true;
    // AppletDisplay is asynchronous and displays the system keyboard itself.
    rc=swkbdInlineLaunchForLibraryApplet(&gProfileKeyboard,SwkbdInlineMode_AppletDisplay,1);
    std::printf("[keyboard] launch owner=%s mode=AppletDisplay rc=%08X\n",owner,rc);
    if(R_FAILED(rc)){closeProfileKeyboard("launch-failed");o.keyboardBroken=true;return false;}
    return true;
}
// v0.94: the inline keyboard (AppletDisplay) draws only its keys; showing the text being
// typed is the application's job. Its ChangedString / MovedCursor replies (delivered by
// swkbdInlineUpdate, including the initial text) keep this copy, which both name prompts
// draw in a box above the keyboard (DrawHostTextEntry) - typing, backspace, cursor moves.
struct KeyboardText{std::string text;int cursor=0;unsigned limit=24,changes=0;};
static KeyboardText gKeyboardText;
static unsigned utf8Chars(const std::string& t){unsigned n=0;for(unsigned char c:t)n+=(c&0xC0)!=0x80;return n;}
static void keyboardSetText(const char* str,int cursor){
    gKeyboardText.text=str?str:"";const int n=(int)utf8Chars(gKeyboardText.text);
    gKeyboardText.cursor=cursor<0||cursor>n?n:cursor;
    if(++gKeyboardText.changes<=64)std::printf("[keyboard] text changed length=%d cursor=%d\n",n,gKeyboardText.cursor);}
static void keyboardChanged(const char* str,SwkbdChangedStringArg* arg){keyboardSetText(str,arg?arg->cursorPos:-1);}
static void keyboardMoved(const char* str,SwkbdMovedCursorArg* arg){keyboardSetText(str,arg?arg->cursorPos:-1);}
static void keyboardPrepare(const char* initial,unsigned limit){
    swkbdInlineSetChangedStringCallback(&gProfileKeyboard,keyboardChanged);
    swkbdInlineSetMovedCursorCallback(&gProfileKeyboard,keyboardMoved);
    gKeyboardText=KeyboardText{};gKeyboardText.limit=limit;
    const std::string t=initial?initial:"";const int n=(int)utf8Chars(t);
    keyboardSetText(t.c_str(),n);
    swkbdInlineSetInputText(&gProfileKeyboard,t.c_str());swkbdInlineSetCursorPos(&gProfileKeyboard,n);
}
// One glyph per character (the menu font: capitals, digits, a little punctuation; any
// other character shows as '?'), so the caret index stays a character index.
static std::string keyboardDisplay(){std::string d;
    for(size_t i=0;i<gKeyboardText.text.size();){const unsigned char c=(unsigned char)gKeyboardText.text[i];
        size_t n=c<0x80?1:(c>>5)==6?2:(c>>4)==14?3:(c>>3)==30?4:1;d+=c<0x80&&c>=0x20?(char)c:'?';i+=n;}
    return d;}
static void drawKeyboardEntry(const std::string& title,const std::string& note,bool backdrop){
    const std::string shown=keyboardDisplay();
    if(gUseDeko){tj::gfx::DkTargetBind(0);tj::platform::DrawHostTextEntry(title,shown,gKeyboardText.cursor,utf8Chars(gKeyboardText.text),gKeyboardText.limit,note,gSwapCount,backdrop);
        if(gActiveTarget)tj::gfx::DkTargetBind(gActiveTarget->fbo);return;}
    GLint framebuffer=0,viewport[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);
    glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);glViewport(0,0,gSceneW,gSceneH);
    tj::platform::DrawHostTextEntry(title,shown,gKeyboardText.cursor,utf8Chars(gKeyboardText.text),gKeyboardText.limit,note,gSwapCount,backdrop);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gDrawState=DrawState{};
}
static bool beginProfileName(unsigned slot,bool rename){
    auto&o=gProfileOverlay;if(!openProfileKeyboard("profiles"))return false;
    swkbdInlineSetDecidedEnterCallback(&gProfileKeyboard,profileNameAccepted);
    swkbdInlineSetDecidedCancelCallback(&gProfileKeyboard,profileNameCanceled);
    o.naming=true;o.rename=rename;o.nameSlot=slot;o.decision=0;o.name[0]=0;
    SwkbdAppearArg arg;swkbdInlineMakeAppearArg(&arg,SwkbdType_QWERTY);
    arg.stringLenMin=1;arg.stringLenMax=24;arg.keySetDisableBitmask=SwkbdKeyDisableBitmask_UserName;
    keyboardPrepare(rename?gProfiles.Get(slot).name.c_str():"",24);
    swkbdInlineAppear(&gProfileKeyboard,&arg);
    std::printf("[profiles-ui] name keyboard shown slot=%u rename=%u\n",slot+1,rename);return true;
}
static void closeProfileKeyboard(const char* reason){
    if(gProfileOverlay.keyboardCreated){
        const uint64_t start=armGetSystemTick();
        const Result rc=swkbdInlineClose(&gProfileKeyboard);
        std::printf("[keyboard] close reason=%s rc=%08X ms=%.1f\n",reason,rc,(armGetSystemTick()-start)*1000.0/armGetSystemTickFreq());
        gProfileOverlay.keyboardCreated=false;
    }
}
static bool profileKeyboardAlive(){return gProfileOverlay.keyboardCreated;}
static bool openProfileOverlay(unsigned owner){
    if(gHostMenuOpen||!gPadReady||!gProfilesReady||featureScreen()!=20)return false;
    if(!configureNativeMenu())return false;
    auto&o=gProfileOverlay;o.active=true;o.naming=false;o.selected=0;o.owner=owner;o.motion={};
    o.previous=menuButtons();o.notice[0]=0;gHostMenuOpen=true;gProfileContinue=false;
    std::printf("[profiles-ui] opened nonblocking scene=%dx%d music=retail-producer-running\n",gSceneW,gSceneH);
    return true;
}
static void finishProfileOverlay(bool selected){
    auto&o=gProfileOverlay;o.active=false;o.naming=false;gHostMenuOpen=false;closeProfileKeyboard("profiles-closed");
    if(selected){gProfileContinue=true;gProfileContinuePort=o.owner;}
    for(auto& neutral:gAfterPairingNeutral)neutral=true;
    std::printf("[profiles-ui] closed continue=%u; music not stopped/restarted\n",selected);
}
static void drawProfileOverlayFrame(){
    auto&o=gProfileOverlay;if(!o.active)return;
    // This is the original input-inactivity timer, reset by original menu input
    // at 2E000. Keep the idle demo from replacing the title behind the selector.
    const uint32_t zero=0;guestWrite(0x15C4710,&zero,4);
    syncMenuTheme();   // v0.93: BG1 / BG2 as the game's own menus
    if(o.keyboardCreated&&!o.keyboardBroken){
        SwkbdState state=SwkbdState_Inactive;const Result rc=swkbdInlineUpdate(&gProfileKeyboard,&state);
        if(R_FAILED(rc)){std::printf("[keyboard] update rc=%08X\n",rc);closeProfileKeyboard("update-failed");o.keyboardBroken=true;o.naming=false;
            std::snprintf(o.notice,sizeof o.notice,"KEYBOARD UNAVAILABLE - EXISTING PROFILES ARE SAFE");}
        else if(o.naming&&o.decision&&state==SwkbdState_Initialized){
            o.naming=false;closeProfileKeyboard(o.decision==1?"profile-name-decided":"profile-name-canceled");
            if(o.decision==1){
                const bool saved=o.rename?gProfiles.Rename(o.nameSlot,o.name):gProfiles.Create(o.nameSlot,o.name);
                if(!saved)std::snprintf(o.notice,sizeof o.notice,"%s",gProfiles.Error().c_str());
                else if(!o.rename){if(activateProfile(o.nameSlot)){finishProfileOverlay(true);return;}
                    std::snprintf(o.notice,sizeof o.notice,"%s",gProfiles.Error().c_str());}
            }
            o.decision=0;o.previous=menuButtons();
        }
    }
    const uint64_t b=menuButtons(),down=b&~o.previous;o.previous=b;
    if(!o.naming){
        // v0.93: the original menu sounds (move 5, select 0x13, back 1) as the original lists
        const uint64_t confirm=gPs2Layout?HidNpadButton_B:HidNpadButton_A,cancel=gPs2Layout?HidNpadButton_A:HidNpadButton_B;
        const unsigned before=o.selected;
        if(down&HidNpadButton_Up)o.selected=(o.selected+4)%5;
        if(down&HidNpadButton_Down)o.selected=(o.selected+1)%5;
        if(o.selected!=before)tourSound(SfxMove);
        if(down&cancel){tourSound(SfxBack);finishProfileOverlay(false);return;}
        if(down&confirm){
            if(o.selected==4){tourSound(SfxBack);finishProfileOverlay(false);return;}
            if(gProfiles.Get(o.selected).present){if(activateProfile(o.selected)){tourSound(SfxSelect);finishProfileOverlay(true);return;}tourSound(SfxError);}
            else if(beginProfileName(o.selected,false))tourSound(SfxSelect);
            else{tourSound(SfxError);std::snprintf(o.notice,sizeof o.notice,"COULD NOT OPEN NAME KEYBOARD");}
        }
        if(o.selected<4&&(down&HidNpadButton_Y)&&gProfiles.Get(o.selected).present){
            if(beginProfileName(o.selected,true))tourSound(SfxSelect);
            else{tourSound(SfxError);std::snprintf(o.notice,sizeof o.notice,"COULD NOT OPEN NAME KEYBOARD");}}
    }
    std::vector<std::string> rows;
    // v0.93: short rows (inside the original margins); what SELECT does is the line under them
    for(unsigned i=0;i<4;++i)rows.push_back(std::string("PROFILE ")+std::to_string(i+1)+"   "+(gProfiles.Get(i).present?gProfiles.Get(i).name:"EMPTY"));
    rows.push_back("RETURN TO TITLE");
    const char* footer=o.notice[0]?o.notice:o.naming?"ENTER A PROFILE NAME":o.selected<4&&!gProfiles.Get(o.selected).present?"SELECT CREATES A NEW PROFILE IN THIS SLOT.":"";
    const std::vector<tj::platform::HostHint> hints={{gPs2Layout?'A':'B',"BACK",2},{'Y',"RENAME",0},{gPs2Layout?'B':'A',"SELECT",1}};
    if(o.naming){   // v0.94: the name typed so far, above the system keyboard
        drawKeyboardEntry(std::string(o.rename?"RENAME PROFILE ":"NEW PROFILE ")+std::to_string(o.nameSlot+1),"ENTER A PROFILE NAME",true);return;}
    if(gUseDeko){
        tj::gfx::DkTargetBind(0);tj::platform::DrawHostMenu("SAVE PROFILES",rows,(int)o.selected,footer,hints,&o.motion,gSwapCount);
        if(gActiveTarget)tj::gfx::DkTargetBind(gActiveTarget->fbo);
        return;
    }
    GLint framebuffer=0,viewport[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);
    glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);glViewport(0,0,gSceneW,gSceneH);
    tj::platform::DrawHostMenu("SAVE PROFILES",rows,(int)o.selected,footer,hints,&o.motion,gSwapCount);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gDrawState=DrawState{};
}
