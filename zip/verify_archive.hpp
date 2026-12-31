// ZIP central/local metadataの整合性、全データCRC、展開上限を非展開で検査。
// 分割・暗号・SFX・その他メソッドは対象外。メタデータは決めた上限の範囲でのみ読む。
#pragma once
namespace verification {
constexpr uint64_t maxArchive=8ULL*1024*1024*1024;
static uint16_t u16(const string& s,size_t p){
    check(p<=s.size()&&s.size()-p>=2,"ZIPヘッダが短すぎます");
    return uint8_t(s[p])|(uint16_t(uint8_t(s[p+1]))<<8);
}
static uint32_t u32(const string& s,size_t p){return u16(s,p)|(uint32_t(u16(s,p+2))<<16);}
static uint64_t u64(const string& s,size_t p){return u32(s,p)|(uint64_t(u32(s,p+4))<<32);}
struct Input{
    int fd=-1;uint64_t size=0;
    explicit Input(const string& path){
        check(fs::is_regular_file(fs::symlink_status(fs::u8path(path))),"通常ZIPファイルが必要です");
#ifdef _WIN32
        fd=_wopen(fs::u8path(path).c_str(),_O_RDONLY|_O_BINARY|_O_NOINHERIT);
#else
        fd=::open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
#endif
        check(fd>=0,"ZIPファイルを開けません");
        try {
#ifdef _WIN32
            struct _stat64 st{};
            check(!_fstat64(fd,&st)&&(st.st_mode&_S_IFMT)==_S_IFREG&&st.st_size>=0,"通常ファイルが必要です");
#else
            struct stat st{};
            check(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>=0,"通常ファイルが必要です");
#endif
            size=st.st_size;check(size>=22&&size<=maxArchive,"ZIPファイルサイズが範囲外です");
        }catch(...){::close(fd);fd=-1;throw;}
    }
    ~Input(){if(fd>=0)::close(fd);}
    void seek(uint64_t pos){
        check(pos<=size,"ZIP位置が範囲外です");
#ifdef _WIN32
        check(_lseeki64(fd,pos,SEEK_SET)>=0,"ZIP seek失敗");
#else
        check(lseek(fd,off_t(pos),SEEK_SET)>=0,"ZIP seek失敗");
#endif
    }
    string get(uint64_t pos,size_t count){
        check(pos<=size&&count<=size-pos,"ZIPヘッダが途中で切れています");
        seek(pos);string data(count,0);size_t done=0;
        while(done<count){auto n=::read(fd,data.data()+done,count-done);if(n<0&&errno==EINTR)continue;check(n>0,"ZIPヘッダ読込失敗");done+=n;}
        return data;
    }
};
struct Directory{uint64_t start,length,entries;};
static Directory directory(Input& in,int maxEntries){
    size_t tailSize=min(in.size,uint64_t(65557));uint64_t tailStart=in.size-tailSize;
    string tail=in.get(tailStart,tailSize);size_t index=tail.size();
    for(size_t p=tail.size()-22;;--p){
        if(u32(tail,p)==0x06054b50&&p+22+u16(tail,p+20)==tail.size()){
            check(index==tail.size(),"複数のEOCD候補があります");index=p;
        }
        if(p==0)break;
    }
    check(index<tail.size(),"EOCDがありません");uint64_t end=tailStart+index;
    string e=tail.substr(index,22);
    check(u16(e,4)==0&&u16(e,6)==0&&u16(e,8)==u16(e,10),"分割ZIPには対応しません");
    Directory dir{u32(e,16),u32(e,12),u16(e,10)};
    bool locator=end>=20&&u32(in.get(end-20,4),0)==0x07064b50;
    if(locator||dir.start==0xffffffff||dir.length==0xffffffff||dir.entries==0xffff){
        check(end>=20,"ZIP64 locator不足");auto loc=in.get(end-20,20);
        check(u32(loc,0)==0x07064b50&&u32(loc,4)==0&&u32(loc,16)==1,"ZIP64 locator不正");
        uint64_t zoff=u64(loc,8);check(zoff<=end-20&&end-20-zoff>=56,"ZIP64 EOCD範囲外");
        string z=in.get(zoff,56);
        check(u32(z,0)==0x06064b50&&u64(z,4)==44&&end-20-zoff==56&&u32(z,16)==0&&u32(z,20)==0&&u64(z,24)==u64(z,32),"ZIP64 EOCD不正");
        uint64_t zn=u64(z,32),zl=u64(z,40),zs=u64(z,48);
        check((dir.entries==0xffff||dir.entries==zn)&&(dir.length==0xffffffff||dir.length==zl)&&(dir.start==0xffffffff||dir.start==zs),"EOCD/ZIP64不一致");
        dir={zs,zl,zn};end=zoff;
    }
    check(dir.entries<=uint64_t(maxEntries)&&dir.start<=end&&dir.length==end-dir.start,"central directoryの件数/位置不正");
    return dir;
}
static string zip64Extra(const string& extra){
    string zip64;bool present=false;
    for(size_t p=0;p<extra.size();){
        auto id=u16(extra,p),len=u16(extra,p+2);p+=4;
        check(len<=extra.size()-p,"extra fieldが不正です");
        if(id==1){check(!present,"ZIP64 extra重複");present=true;zip64=extra.substr(p,len);}
        // Unicode Path extraはcentral/headerの生パスと異なる別名を与えうるため拒否。
        check(id!=0x7075,"Unicode Path extraは未対応です");
        p+=len;
    }
    return zip64;
}
struct Meta{string name;uint64_t offset,compressed,plain,end;uint32_t crc;uint16_t flags,method;bool folder;};
static vector<Meta> scan(Input& in,int maxEntries,uint64_t budget,int ratio){
    auto dir=directory(in,maxEntries);uint64_t p=dir.start,total=0;
    vector<Meta> all;set<string> names;
    for(uint64_t i=0;i<dir.entries;++i){
        check(p<=dir.start+dir.length&&dir.start+dir.length-p>=46,"central header不足");
        auto h=in.get(p,46);check(u32(h,0)==0x02014b50,"central header不正");
        uint16_t flags=u16(h,8),method=u16(h,10),namelen=u16(h,28),extlen=u16(h,30),commentlen=u16(h,32);
        check((flags&~uint16_t(0x080e))==0&&(method==0||method==8)&&u16(h,34)==0&&namelen>0&&namelen<=1024,"暗号、未知フラグ、分割、項目名、圧縮方式が未対応");
        uint64_t next=p+46+namelen+extlen+commentlen;check(next<=dir.start+dir.length,"central項目長不正");
        auto name=in.get(p+46,namelen),extra=zip64Extra(in.get(p+46+namelen,extlen));
        check(name.find('\0')==string::npos,"項目名NUL");
        bool folder=name.back()=='/';string normal=folder?name.substr(0,name.size()-1):name;
        relativeName(normal);
        // 大文字小文字衝突を検出。OS固有のUnicode正規化の同一性までは証明しない。
        for(auto& c:normal)if(c>='A'&&c<='Z')c+=32;
        check(names.insert(normal).second,"重複または大文字小文字衝突");
        uint64_t plain=u32(h,24),compressed=u32(h,20),offset=u32(h,42);size_t ep=0;
        auto expand=[&](uint64_t& v){if(v==0xffffffff){v=u64(extra,ep);ep+=8;}};
        expand(plain);expand(compressed);expand(offset);
        check(plain<=budget-total&&compressed<=in.size&&offset<dir.start,"項目サイズ/展開上限");
        check(plain==0||(compressed>0&&plain<=compressed*uint64_t(ratio)),"展開率上限");
        check(!folder||plain==0,"フォルダーにデータがあります");
        total+=plain;
        all.push_back({name,offset,compressed,plain,0,u32(h,16),flags,method,folder});p=next;
    }
    check(p==dir.start+dir.length,"central directory末尾不一致");
    // ファイルと、そのファイルの下の項目が共存する場合を拒否。
    for(auto& e:all)if(!e.folder){
        string prefix=e.name+"/";for(auto& c:prefix)if(c>='A'&&c<='Z')c+=32;
        auto it=names.lower_bound(prefix);check(it==names.end()||it->compare(0,prefix.size(),prefix)!=0,"ファイルとディレクトリの衝突");
    }
    sort(all.begin(),all.end(),[](auto& a,auto& b){return a.offset<b.offset;});
    uint64_t expected=0;
    for(size_t i=0;i<all.size();++i){
        auto& e=all[i];uint64_t bound=i+1==all.size()?dir.start:all[i+1].offset;
        check(e.offset==expected&&bound>=e.offset&&bound-e.offset>=30,"local headerの重複・隠れたデータ");
        auto h=in.get(e.offset,30);check(u32(h,0)==0x04034b50&&u16(h,6)==e.flags&&u16(h,8)==e.method,"central/localヘッダ不一致");
        uint16_t nl=u16(h,26),el=u16(h,28);
        uint64_t start=e.offset+30+nl+el;check(start<=bound&&e.compressed<=bound-start,"localデータ範囲不正");
        check(in.get(e.offset+30,nl)==e.name,"central/local名前不一致");
        auto ext=zip64Extra(in.get(e.offset+30+nl,el));
        uint64_t plain=u32(h,22),comp=u32(h,18);bool z64=plain==0xffffffff||comp==0xffffffff;size_t ep=0;
        if(plain==0xffffffff){plain=u64(ext,ep);ep+=8;}
        if(comp==0xffffffff){comp=u64(ext,ep);}
        uint32_t crc=u32(h,14);uint64_t dataEnd=start+e.compressed;
        if((e.flags&8)==0){
            check(plain==e.plain&&comp==e.compressed&&crc==e.crc&&dataEnd==bound,"localサイズ・CRC・データ終端不一致");
        }else{
            check((!plain||plain==e.plain)&&(!comp||comp==e.compressed)&&(!crc||crc==e.crc),"local暫定サイズ不一致");
            uint64_t trailer=bound-dataEnd;
            // 署名付き/なし、32-bit/ZIP64のdata descriptorを実サイズで区別する。
            bool descriptor64=trailer==20||trailer==24,signature=trailer==16||trailer==24;
            check(trailer==12||trailer==16||trailer==20||trailer==24,"data descriptorのサイズ不正");
            check(!z64||descriptor64,"ZIP64 descriptor不足");
            auto d=in.get(dataEnd,size_t(trailer));size_t dp=0;
            if(signature){check(u32(d,0)==0x08074b50,"data descriptor署名不正");dp=4;}
            check(u32(d,dp)==e.crc,"data descriptor CRC不一致");dp+=4;
            uint64_t dc=descriptor64?u64(d,dp):u32(d,dp);dp+=descriptor64?8:4;
            uint64_t du=descriptor64?u64(d,dp):u32(d,dp);check(dc==e.compressed&&du==e.plain,"data descriptorサイズ不一致");
        }
        expected=bound;e.end=bound;
    }
    check(expected==dir.start,"localデータとcentralの間に余分なデータ");
    return all;
}
static Value validate(int,Args a){
    ArchiveFilenameLocale filenameLocale;Input in(str(a[0]));
    uint64_t budget=integer(a[1]);int maxEntries=integer(a[2],1,10000),ratio=integer(a[3],1,1000000);
    auto metadata=scan(in,maxEntries,budget,ratio);
    map<string,const Meta*> byName;for(auto& item:metadata)byName.emplace(item.name,&item);
    in.seek(0);
    unique_ptr<archive,decltype(&archive_read_free)> reader(archive_read_new(),archive_read_free);
    auto* ar=reader.get();check(ar!=nullptr,"ZIP読込準備失敗");
    verify(ar,archive_read_support_format_zip_seekable(ar));verify(ar,archive_read_open_fd(ar,in.fd,16384));
    archive_entry* e;int rc;uint64_t total=0;size_t seen=0;char buffer[65536];
    while((rc=archive_read_next_header(ar,&e))==ARCHIVE_OK){
        auto name=archive_entry_pathname_utf8(e);check(name,"項目名不正");
        auto it=byName.find(name);check(it!=byName.end(),"libarchiveの項目名がcentralと一致しません");
        auto& item=*it->second;
        check(!archive_entry_is_encrypted(e)&&!archive_entry_symlink(e)&&!archive_entry_hardlink(e)&&archive_entry_filetype(e)==(item.folder?AE_IFDIR:AE_IFREG),"リンク・特殊項目・暗号は未対応");
        uLong crc=crc32(0L,Z_NULL,0);uint64_t count=0;ssize_t n;
        while((n=archive_read_data(ar,buffer,sizeof(buffer)))>0){
            check(uint64_t(n)<=item.plain-count&&uint64_t(n)<=budget-total,"ZIP展開上限");
            crc=crc32(crc,reinterpret_cast<Bytef*>(buffer),uInt(n));count+=n;total+=n;
        }
        check(n==0&&count==item.plain&&crc==item.crc,"全項目のCRC/サイズ検証失敗");
        byName.erase(it);++seen;
    }
    check(rc==ARCHIVE_EOF&&byName.empty(),"central項目の不足");verify(ar,archive_read_close(ar));
    auto result=hajimu_array();hajimu_array_push(&result,hajimu_number(seen));hajimu_array_push(&result,hajimu_number(total));return result;
}
}
