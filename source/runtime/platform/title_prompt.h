#pragma once
#include <cstring>
#include <string>
namespace tj::platform {
inline constexpr char kTitlePrompt[]="PRESS + / A";
inline bool TitleTextOverride(unsigned language,unsigned index){return language<6&&(index==0x2E||index==0x9C);}
inline bool InitializeTitleTextSlots(char* strings,size_t capacity){
    if(!strings||capacity<64)return false;
    std::memset(strings,0,64);std::memcpy(strings,kTitlePrompt,sizeof kTitlePrompt);std::memcpy(strings+32,kTitlePrompt,sizeof kTitlePrompt);return true;
}
// Original localized title and attract/demo records (0 and 110). Only known
// complete text is edited; an unexpected record is left intact and reported.
inline bool SetTitlePrompt(char* record,size_t capacity,unsigned language,bool demo){
    static const char* originals[]={"PRESS START BUTTON","APPUYEZ SUR LA\nTOUCHE START","START DR\xDC" "CKEN","PULSA EL BOT\xD3" "N START","PREMI START","DRUK OP START"};
    if(!record||!capacity||language>=6||!std::memchr(record,0,capacity))return false;
    std::string original=originals[language];if(language==1&&demo)original="APPUYEZ SUR LA TOUCHE START";
    const auto pos=original.find("START");if(pos==std::string::npos)return false;
    const std::string current(record);bool known=false;
    for(const char* token:{"START","A","+","+ OR A","+ / A"}){auto s=original;s.replace(pos,5,token);known|=current==s;}
    if(language==0&&(current=="PRESS + OR A"||current==kTitlePrompt))known=true;
    if(!known)return false;
    auto result=original;result.replace(pos,5,"+ / A");if(language==0)result=kTitlePrompt;
    if(result.size()>=capacity)return false;
    std::memset(record,0,capacity);std::memcpy(record,result.data(),result.size());return true;
}
}
