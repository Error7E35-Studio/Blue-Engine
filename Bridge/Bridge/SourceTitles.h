// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "ContentSystem.h"
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueCaptionAPI.h"
#include "tier0/dbg.h"
#include "client_textmessage.h"
#include <charconv>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource
{
    class Titles final
    {
    public:
        struct Definition
        {
            std::string name,text,font,clear;
            BlueCaptionStyle style{};
        };
        explicit Titles(const ContentSystem& content):m_content(content),m_thread(BlueTier0Binding::Get().ThreadId()){}
        Titles(const Titles&)=delete;Titles& operator=(const Titles&)=delete;
        ~Titles()
        {
            if(m_catalog)
            {
                const auto status=API().Destroy(m_catalog);
                if(status!=BlueEntityResult::Ok && status!=BlueEntityResult::InvalidHandle)
                    BlueTier0Binding::Fail("Cannot release caption catalog.");
            }
        }
        static std::vector<Definition> Decode(const std::vector<uint8_t>& bytes)
        {
            Need(bytes.size()<=8u*1024*1024,"Titles file exceeds 8 MiB.");
            for(auto c:bytes)Need(c!=0,"Embedded NUL in titles file.");
            const std::string input(bytes.begin(),bytes.end());
            size_t start=input.compare(0,3,"\xEF\xBB\xBF")==0?3:0;
            Definition defaults;defaults.style.size=sizeof(BlueCaptionStyle);defaults.style.x=defaults.style.y=-1;
            defaults.style.fadeIn=defaults.style.fadeOut=0.5f;defaults.style.hold=3;
            for(int i=0;i<4;++i)defaults.style.primary[i]=defaults.style.secondary[i]=255;
            std::vector<Definition> definitions;Definition pending;bool named=false,body=false;
            while(start<input.size())
            {
                const auto end=input.find_first_of("\r\n",start);
                std::string line=input.substr(start,end==std::string::npos?input.size()-start:end-start);
                start=end==std::string::npos?input.size():end+1;
                if(end!=std::string::npos && input[end]=='\r' && start<input.size() && input[start]=='\n')++start;
                const auto trimmed=Trim(line);
                if(body)
                {
                    if(trimmed=="}")
                    {
                        Need(!pending.text.empty(),"Title has no message text.");
                        definitions.push_back(std::move(pending));Need(definitions.size()<=65536,"Too many title definitions.");
                        pending={};named=body=false;
                    }
                    else
                    {
                        Need(pending.text.size()+line.size()+1<=65535,"Title message exceeds 65535 bytes.");
                        pending.text+=line;pending.text+='\n';
                    }
                    continue;
                }
                if(trimmed.empty() || trimmed.compare(0,2,"//")==0)continue;
                const auto words=Words(trimmed);if(words.empty())continue;
                if(named)
                {Need(words.size()==1 && words[0]=="{","Expected '{' after title name.");body=true;continue;}
                if(words[0].front()=='$'){Directive(words,defaults);continue;}
                Need(words.size()==1 || (words.size()==2 && words[1]=="{"),"Invalid title name/declaration.");
                Name(words[0]);pending=defaults;pending.name=words[0];pending.text.clear();named=true;body=words.size()==2;
            }
            Need(!named && !body,"Unclosed title definition.");return definitions;
        }
        bool Reload(std::string& error)
        {
            try
            {
                Thread();std::vector<uint8_t> bytes;std::string source;
                if(!m_content.ReadFile("scripts/titles.txt",bytes,source,error))return false;
                auto rows=Decode(bytes);std::vector<BlueCaptionDefinition> definitions;definitions.reserve(rows.size());
                for(const auto& row:rows)definitions.push_back({sizeof(BlueCaptionDefinition),row.name.c_str(),row.text.c_str(),row.font.c_str(),row.clear.c_str(),row.style});
                BlueCaptionCatalog pending=0;Check(API().Create(definitions.data(),uint32_t(definitions.size()),&pending),"Import titles");
                if(m_catalog)
                {
                    const auto status=API().Destroy(m_catalog);
                    if(status!=BlueEntityResult::Ok && status!=BlueEntityResult::InvalidHandle)
                    {API().Destroy(pending);Check(status,"Replace titles catalog");}
                }
                m_catalog=pending;m_attempted=true;m_active.clear();error.clear();return true;
            }
            catch(const std::exception& e){error=e.what();}
            catch(...){error="Unexpected titles import failure.";}return false;
        }
        client_textmessage_t* Find(const char* name)
        {
            if(!name || !*name)return nullptr;
            try
            {
                Thread();if(!m_attempted)
                {
                    m_attempted=true;std::string error;
                    if(!Reload(error))BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"TextMessageGet",error.c_str());
                }
                if(!m_catalog)return nullptr;
                uint32_t index=UINT32_MAX;const auto status=API().Find(m_catalog,name,&index);
                if(status==BlueEntityResult::NotReady || status==BlueEntityResult::InvalidArgument)return nullptr;
                Check(status,"Find title");auto active=m_active.find(index);if(active!=m_active.end())return &active->second->sdk;
                auto shadow=std::make_unique<Shadow>();BlueCaptionStyle style{};style.size=sizeof(style);
                Check(API().GetStyle(m_catalog,index,&style),"Read title style");
                shadow->name=String(index,BlueCaptionField::Name);shadow->text=String(index,BlueCaptionField::Text);
                shadow->font=String(index,BlueCaptionField::Font);shadow->clear=String(index,BlueCaptionField::ClearName);
                auto& sdk=shadow->sdk;sdk.effect=int(style.effect);
                sdk.r1=style.primary[0];sdk.g1=style.primary[1];sdk.b1=style.primary[2];sdk.a1=style.primary[3];
                sdk.r2=style.secondary[0];sdk.g2=style.secondary[1];sdk.b2=style.secondary[2];sdk.a2=style.secondary[3];
                sdk.x=style.x;sdk.y=style.y;sdk.fadein=style.fadeIn;sdk.fadeout=style.fadeOut;sdk.holdtime=style.hold;sdk.fxtime=style.highlightDelay;
                sdk.bRoundedRectBackdropBox=style.roundedBackdrop!=0;sdk.flBoxSize=style.backdropScale;
                std::memcpy(sdk.boxcolor,style.backdrop,4);
                sdk.pName=shadow->name.c_str();sdk.pMessage=shadow->text.c_str();
                sdk.pVGuiSchemeFontName=shadow->font.empty()?nullptr:shadow->font.c_str();sdk.pClearMessage=shadow->clear.empty()?nullptr:shadow->clear.c_str();
                Shadow* result=shadow.get();m_shadows.push_back(std::move(shadow));m_active.emplace(index,result);return &result->sdk;
            }
            catch(const std::exception& e){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,"TextMessageGet",e.what());}
            catch(...){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,"TextMessageGet","Unexpected title lookup failure.");}
            return nullptr;
        }
    private:
        struct Shadow{client_textmessage_t sdk{};std::string name,text,font,clear;};
        static const BlueCaptionAPI& API()
        {
            const auto& a=BlueWorldServiceBinding::Acquire<BlueCaptionAPI>("BlueEngine_GetCaptionAPI",1);
            if(!a.Create || !a.Destroy || !a.Find || !a.GetStyle || !a.ReadString)BlueTier0Binding::Fail("Incomplete Engine caption API.");return a;
        }
        static void Need(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
        static void Check(BlueEntityResult status,const char* operation)
        {if(status!=BlueEntityResult::Ok)throw std::runtime_error(std::string(operation)+" Core status="+std::to_string(uint32_t(status)));}
        void Thread()const{Need(BlueTier0Binding::Get().ThreadId()==m_thread,"Titles ABI access requires the Source host thread.");}
        std::string String(uint32_t index,BlueCaptionField field)
        {
            uint32_t count=0;Check(API().ReadString(m_catalog,index,field,nullptr,0,&count),"Read title string size");
            std::vector<char> bytes(count);Check(API().ReadString(m_catalog,index,field,bytes.data(),count,&count),"Read title string");return std::string(bytes.data());
        }
        static std::string Trim(const std::string& line)
        {const auto start=line.find_first_not_of(" \t");if(start==std::string::npos)return {};const auto end=line.find_last_not_of(" \t");return line.substr(start,end-start+1);}
        static std::vector<std::string> Words(const std::string& line)
        {
            std::vector<std::string> words;size_t at=0;
            while(at<line.size())
            {
                while(at<line.size() && (line[at]==' ' || line[at]=='\t'))++at;
                if(at==line.size() || line.compare(at,2,"//")==0)break;
                std::string value;
                if(line[at]=='"')
                {
                    ++at;while(at<line.size() && line[at]!='"')
                    {if(line[at]=='\\' && at+1<line.size() && (line[at+1]=='"' || line[at+1]=='\\'))++at;value+=line[at++];}
                    Need(at<line.size(),"Unclosed quoted titles directive.");++at;
                }
                else while(at<line.size() && line[at]!=' ' && line[at]!='\t')value+=line[at++];
                words.push_back(std::move(value));
            }
            return words;
        }
        template<class T>static T Number(const std::string& text)
        {
            T value{};const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
            Need(result.ec==std::errc{} && result.ptr==text.data()+text.size(),"Invalid number in titles directive.");return value;
        }
        static float Float(const std::string& value,float minimum,float maximum)
        {const auto n=Number<float>(value);Need(std::isfinite(n) && n>=minimum && n<=maximum,"Titles number outside supported range.");return n;}
        static void Name(const std::string& name)
        {Need(!name.empty() && name.size()<=255,"Invalid title name length.");for(unsigned char c:name)Need(c>=33 && c<=126 && c!='{' && c!='}',"Invalid title name.");}
        static void Directive(const std::vector<std::string>& w,Definition& d)
        {
            auto command=w[0];for(auto& c:command)if(c>='A' && c<='Z')c=char(c-'A'+'a');
            auto count=[&](size_t n){Need(w.size()==n+1,"Wrong number of titles directive arguments.");};
            auto scalar=[&](float& out,float maximum){count(1);out=Float(w[1],0,maximum);};
            if(command=="$position"){count(2);d.style.x=Float(w[1],-1,1);d.style.y=Float(w[2],-1,1);}
            else if(command=="$effect"){count(1);const int n=Number<int>(w[1]);Need(n>=0 && n<=2,"Unsupported titles effect.");d.style.effect=BlueCaptionEffect(n);}
            else if(command=="$color" || command=="$color2" || command=="$boxcolor")
            {
                const bool box=command=="$boxcolor";Need((box && w.size()==5) || (!box && (w.size()==4 || w.size()==5)),"Invalid titles color directive.");
                auto* out=box?d.style.backdrop:command=="$color"?d.style.primary:d.style.secondary;
                for(size_t i=1;i<w.size();++i){const int n=Number<int>(w[i]);Need(n>=0 && n<=255,"Titles color must be in 0..255.");out[i-1]=uint8_t(n);}
                if(!box && w.size()==4)out[3]=255;
            }
            else if(command=="$fadein")scalar(d.style.fadeIn,86400);
            else if(command=="$fadeout")scalar(d.style.fadeOut,86400);
            else if(command=="$holdtime")scalar(d.style.hold,86400);
            else if(command=="$fxtime")scalar(d.style.highlightDelay,86400);
            else if(command=="$boxsize"){scalar(d.style.backdropScale,100);d.style.roundedBackdrop=d.style.backdropScale>0?1u:0u;}
            else if(command=="$clearmessage"){count(1);if(w[1]=="0")d.clear.clear();else{Name(w[1]);d.clear=w[1];}}
            else if(command=="$font" || command=="$fontname"){count(1);Need(w[1].size()<=255,"Title font name is too long.");d.font=w[1]=="0"?"":w[1];}
            else throw std::runtime_error("Unsupported titles directive: "+command);
        }
        const ContentSystem& m_content;const uint32_t m_thread;
        BlueCaptionCatalog m_catalog=0;bool m_attempted=false;
        std::map<uint32_t,Shadow*> m_active;
        // SDK 可变影子和字符串保持稳定，重载只替换活动映射，不释放已借出的地址。
        // Mutable SDK shadows remain stable through reload until this service is destroyed.
        std::vector<std::unique_ptr<Shadow>> m_shadows;
    };
}
