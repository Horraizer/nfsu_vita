#pragma once
#include <string>
#include <string_view>

inline std::string vita_prompt(std::string_view text,bool literal=false){
    if(literal)return std::string(text);
    if(text=="Press A or + to continue")return "Press \1 or START to continue";
    std::string result;
    auto next=[&](std::size_t i,std::string_view s){return text.substr(i,s.size())==s;};
    for(size_t i=0;i<text.size();i++){
        const char c=text[i];
        if(i==0||text[i-1]==' '||text[i-1]=='/'||text[i-1]=='\n'){
            if(next(i,"ZL/ZR:")){result+="L/R:";i+=5;continue;}
            if(next(i,"L/R: Finish")){result+="Tap top corners:";i+=3;continue;}
            if(next(i,"L/R:")){result+="Left/Right:";i+=3;continue;}
            if(next(i,"ZL:")||next(i,"ZR:")){result+=text[++i];continue;}
            if(next(i,"+:")){result+="START";continue;}
            if(next(i,"-:")){result+="SELECT";continue;}
            if(i+1<text.size()&&(text[i+1]==':'||text[i+1]=='/'||next(i+1," / "))){
                if(c=='A'||c=='B'||c=='X'||c=='Y'){
                    result+=char(c=='A'?1:c=='B'?2:c=='X'?3:4);
                    continue;
                }
            }
        }
        result+=c;
    }
    return result;
}
