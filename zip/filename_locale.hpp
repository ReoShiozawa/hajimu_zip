#pragma once
#include <clocale>
#ifndef _WIN32
#include <locale.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif
#endif

// libarchive converts filenames through LC_CTYPE, even for its UTF-8 API.
// Scope the conversion to this thread; the host application's locale is not ours.
class ArchiveFilenameLocale {
public:
    ArchiveFilenameLocale(const ArchiveFilenameLocale&)=delete;
#ifdef _WIN32
    ArchiveFilenameLocale() {
        const char* current=std::setlocale(LC_CTYPE,nullptr);
        if(!current) throw runtime_error("現在の文字コードを取得できません");
        previous=current;
        mode=_configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        if(mode==-1) throw runtime_error("スレッドの文字コードを設定できません");
        if(!std::setlocale(LC_CTYPE,".UTF8")){
            _configthreadlocale(mode);
            throw runtime_error("UTF-8ロケールを利用できません");
        }
    }
    ~ArchiveFilenameLocale(){
        std::setlocale(LC_CTYPE,previous.c_str());
        _configthreadlocale(mode);
    }
private:
    string previous;
    int mode=-1;
#else
    ArchiveFilenameLocale(){
        for(auto name:{"C.UTF-8","en_US.UTF-8","UTF-8"}){
            locale=newlocale(LC_CTYPE_MASK,name,(locale_t)0);
            if(locale) break;
        }
        if(!locale) throw runtime_error("UTF-8ロケールを利用できません");
        previous=uselocale(locale);
        if(!previous){
            freelocale(locale);
            throw runtime_error("スレッドの文字コードを設定できません");
        }
    }
    ~ArchiveFilenameLocale(){ uselocale(previous); freelocale(locale); }
private:
    locale_t locale{},previous{};
#endif
};
