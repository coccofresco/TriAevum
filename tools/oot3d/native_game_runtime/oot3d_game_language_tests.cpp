// SPDX-License-Identifier: GPL-3.0-or-later
#include "oot3d_game_language.h"
#include <SDL2/SDL_main.h> // the runtime library brings SDL2main on Windows
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace Oot3dNativeGame;
namespace {
void Check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
std::string Read(const std::filesystem::path& p){std::ifstream f(p);return {(std::istreambuf_iterator<char>(f)),{}};}
void Write(const std::filesystem::path& p,const std::string& text){std::ofstream f(p);f<<text;Check(bool(f),"fixture write failed");}
struct Fixture {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("triaevum-language-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture(){std::filesystem::create_directories(path);}
    ~Fixture(){std::error_code e;std::filesystem::remove_all(path,e);}
};
void Word(std::string& o,uint32_t v){for(int i=0;i<4;++i)o.push_back(char(v>>(8*i)));}
void Put(std::string& o,size_t at,uint32_t v){for(int i=0;i<4;++i)o[at+size_t(i)]=char(v>>(8*i));}
// Two messages of a QM: `record` bytes each, with a text in the given slots.
std::string Qm(uint32_t version,size_t record,size_t slots,const std::vector<size_t>& filled){
    std::string qm;for(const uint32_t v:{0x4D51U,version,2U,0U})Word(qm,v);
    qm.resize(16+2*record,'\0');
    for(size_t i=0;i<2;++i){
        const size_t at=16+i*record;
        for(const size_t slot:filled){Put(qm,at+16+slot*8,uint32_t(qm.size()));Put(qm,at+20+slot*8,4U);qm+="text";}
        for(size_t rest=at+16+slots*8;rest<at+record;rest+=4)Put(qm,rest,0xFFFFFFFFU); // not a slot
    }
    return qm;
}
// A level 3 RomFS: menu/<folder>/ with the two layouts of a language, and a QM.
std::string RomFs(const std::vector<std::string>& folders,const std::string& qm){
    std::string dirs,files,data;
    const auto name=[](std::string& o,const std::string& n){Word(o,uint32_t(n.size()*2));for(const char c:n){o.push_back(c);o.push_back('\0');}while(o.size()&3U)o.push_back('\0');};
    const auto dir=[&](uint32_t parent,const std::string& n){const auto at=uint32_t(dirs.size());Word(dirs,parent);for(int i=0;i<4;++i)Word(dirs,0xFFFFFFFFU);name(dirs,n);return at;};
    const auto file=[&](uint32_t parent,const std::string& n,const std::string& content){
        Word(files,parent);Word(files,0xFFFFFFFFU);Word(files,uint32_t(data.size()));Word(files,0);Word(files,uint32_t(content.size()));Word(files,0);Word(files,0xFFFFFFFFU);name(files,n);data+=content;};
    const auto root=dir(0,""),menu=dir(root,"menu"),message=dir(root,"message");
    for(const auto& folder:folders){const auto at=dir(menu,folder);file(at,"hud_all00.ctxb","hud");file(at,"menu_file_select_parts00.ctxb","menu");}
    file(message,"text.qm",qm);
    std::string image;const uint32_t d=40,f=d+uint32_t(dirs.size()),c=f+uint32_t(files.size());
    for(const uint32_t v:{40U,d,0U,d,uint32_t(dirs.size()),f,0U,f,uint32_t(files.size()),c})Word(image,v);
    return image+dirs+files+data;
}
void CheckMessageTables(const std::filesystem::path& folder){
    const auto codes=[&](TitleAdapter title,const std::string& image){
        const auto path=folder/"romfs.bin";{std::ofstream f(path,std::ios::binary);f<<image;}
        std::vector<std::string> result;for(const auto& l:DetectGameLanguages(path,0,0,title))result.push_back(l.Code);
        std::sort(result.begin(),result.end());return result;};
    const std::vector<std::string> eur{"02_EU_ENGLISH","03_EU_GERMAN"},kor{"12_KR_KOREAN"};
    Check(codes(TitleAdapter::Oot3dEur,RomFs(eur,Qm(4,96,9,{2,3})))==std::vector<std::string>{"de","en"},"the messages of a European card are not read");
    Check(codes(TitleAdapter::Oot3dKor,RomFs(kor,Qm(5,120,13,{12})))==std::vector<std::string>{"ko"},"the messages of the Korean card are not read");
    for(const uint32_t version:{4U,5U}){
        auto qm=version==4U?Qm(4,96,9,{2,3}):Qm(5,120,13,{12});qm.pop_back();
        bool refused=false;try{(void)codes(TitleAdapter::Oot3dEur,RomFs(version==4U?eur:kor,qm));}catch(const std::exception&){refused=true;}
        Check(refused,"a message outside its file is accepted");
    }
}
}
int main(int argc,char** argv){try{
    // --kor ROMFS: the Korean card ships Korean alone (QM version 5).
    if(argc==3&&std::string(argv[1])=="--kor"){
        const auto kor=DetectGameLanguages(argv[2],0,0,TitleAdapter::Oot3dKor);
        Check(kor.size()==1&&kor.front().Code=="ko"&&kor.front().SystemId==7,"the Korean RomFS did not expose exactly Korean");
        Check(UiTexturePackLanguageFolders(7)==std::vector<std::string>{"12_KR_KOREAN"},"Korean texture pack folder differs");
        std::cout<<"Korean language: ko, system language 7\n";
        return 0;
    }
    Fixture fixture;
    CheckMessageTables(fixture.path);
    std::vector<GameLanguage> languages={{"en","English",1},{"fr","Francais",2},{"de","Deutsch",3},{"it","Italiano",4},{"es","Espanol",5}};
    if(argc==2){
        languages=DetectGameLanguages(argv[1],0,0,TitleAdapter::Mm3d);
        Check(languages.size()==5,"EUR did not expose exactly five populated languages");
        for(const auto& code:{"en","de","fr","es","it"})
            Check(std::any_of(languages.begin(),languages.end(),[&](const auto& l){return l.Code==code;}),"missing native EUR language");
    }
    for(const auto& language:languages){
        const auto path=fixture.path/(language.Code+".json");
        Write(path,GameLanguageDocument(languages,language.Code).dump());
        GameLanguageSettings settings(path,languages);
        Check(settings.Error().empty()&&settings.Selected()==language.Code&&settings.BootLanguage()==language.Code&&settings.SystemId()==language.SystemId,"native language initialization differs");
        const std::string next=language.Code=="en"?"it":"en";
        Check(settings.Select(next),"pending language selection failed");
        Check(settings.Selected()==next&&settings.BootLanguage()==language.Code&&settings.SystemId()==language.SystemId,"selection mutated the running guest language without restart");
        const auto before=Read(path);Check(!settings.Select("nl")&&Read(path)==before&&settings.Selected()==next,"unsupported language mutated preferences");
        GameLanguageSettings restarted(path,languages);Check(restarted.BootLanguage()==next,"restart did not adopt saved preference");
    }
    const auto malformed=fixture.path/"malformed.json";Write(malformed,"not JSON");
    GameLanguageSettings bad(malformed,languages);Check(!bad.Error().empty()&&Read(malformed)=="not JSON","malformed preferences were silently overwritten");
    Check(bad.Select("fr")&&bad.Error().empty(),"explicit preference repair failed");
    const auto unwritable=fixture.path/"directory-not-a-file";std::filesystem::create_directory(unwritable);
    GameLanguageSettings failed(unwritable,languages);Check(!failed.Select("de")&&!failed.Error().empty()&&std::filesystem::is_directory(unwritable),"save error was hidden or destructively repaired");
    const auto unsupported=fixture.path/"unsupported.json";Write(unsupported,R"({"format":"triaevum_game_language_v1","selected":"nl"})");
    GameLanguageSettings normalized(unsupported,languages);Check(normalized.BootLanguage()==languages.front().Code,"unsupported persisted language did not normalize to a populated language");
    Check(GameLanguageDocument(languages,"nl")["selected"]==languages.front().Code,"unsupported launch selection differs");
    std::cout<<"Five native EUR languages: populated archives, restart-only semantics, unsupported selection, malformed-file preservation, save failure and explicit repair passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
