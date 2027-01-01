// metadata照合と展開に同じ入力fdを使う。公開は全項目のCRCと対象本文のSHA-256を
// 検証した後の1回だけ。エントリー名から出力先パスを組み立てることはしない。
#pragma once
#include <openssl/evp.h>
namespace pinned_extract {
using Md = unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
using Ar = unique_ptr<archive, decltype(&archive_read_free)>;
constexpr int stepBytes = 64 * 1024;
constexpr int maxTotal = 512 * 1024 * 1024;

class Job {
    verification::Input input;
    vector<verification::Meta> items;          // immutable after construction
    map<string,const verification::Meta*> pending;
    string wanted, pin, resultHash;
    Md md{EVP_MD_CTX_new(),EVP_MD_CTX_free};
    Ar reader{archive_read_new(),archive_read_free};
    unique_ptr<Output> output;
    const verification::Meta* cur=nullptr;
    uint64_t budget,readTotal=0,selected=0,inEntry=0;
    uLong crc=0;
    size_t completed=0;
    bool done=false;
public:
    Job(const string& source,const string& entry,const string& destination,
        const string& expected,int bytes,int count,int ratio)
        : input(source),wanted(entry),pin(expected),budget(uint64_t(bytes)) {
        relativeName(wanted);
        check(pin.size()==64 && all_of(pin.begin(),pin.end(),[](char c){
            return (c>='0'&&c<='9') || (c>='a'&&c<='f');
        }),"期待するSHA-256は小文字16進64桁で指定してください");
        items=verification::scan(input,count,budget,ratio);
        for(const auto& e:items) pending.emplace(e.name,&e);
        auto it=pending.find(wanted);
        check(it!=pending.end()&&!it->second->folder,"指定項目がありません");
        check(md && EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)==1,"SHA-256を初期化できません");
        check(reader!=nullptr,"ZIP読込準備失敗");input.seek(0);
        verify(reader.get(),archive_read_support_format_zip_seekable(reader.get()));
        verify(reader.get(),archive_read_open_fd(reader.get(),input.fd,16384));
        auto dest=fs::u8path(destination);
        check(!dest.filename().empty()&&!fs::exists(fs::symlink_status(dest)),"保存先は新規ファイルを指定してください");
        output=make_unique<Output>(destination);
    }
    // 1回の呼び出しで最大64KiB、メンバーをまたいで何千件も同期処理しない。
    Value step() {
        auto* ar=reader.get();
        if(!cur) {
            archive_entry* e=nullptr;
            const auto rc=archive_read_next_header(ar,&e);
            if(rc==ARCHIVE_EOF) {
                check(pending.empty(),"検証できていない項目があります");
                verify(ar,archive_read_close(ar));
                unsigned char digest[EVP_MAX_MD_SIZE];unsigned int n=0;
                check(EVP_DigestFinal_ex(md.get(),digest,&n)==1 && n==32,"SHA-256終端エラー");
                constexpr char hx[]="0123456789abcdef";
                for(unsigned int i=0;i<n;++i){resultHash+=hx[digest[i]>>4];resultHash+=hx[digest[i]&15];}
                check(resultHash==pin,"対象項目のSHA-256が一致しません");
                output->finish(false);done=true;
            } else {
                verify(ar,rc);auto name=archive_entry_pathname_utf8(e);
                check(name!=nullptr,"項目名不正");auto it=pending.find(name);
                check(it!=pending.end(),"未登録又は重複した項目です");cur=it->second;
                check(!archive_entry_is_encrypted(e)&&!archive_entry_symlink(e)&&!archive_entry_hardlink(e)&&
                      archive_entry_filetype(e)==(cur->folder?AE_IFDIR:AE_IFREG),"リンク・特殊項目・暗号は未対応です");
                crc=crc32(0L,Z_NULL,0); inEntry=0;
            }
        }
        if(cur) {
            unsigned char buf[stepBytes];
            const auto n=archive_read_data(ar,buf,sizeof(buf));
            check(n>=0,"ZIPの展開に失敗しました");
            if(n) {
                const uint64_t bytes=uint64_t(n);
                check(bytes<=cur->plain-inEntry && bytes<=budget-readTotal,"ZIPの展開上限です");
                inEntry+=bytes;readTotal+=bytes;crc=crc32(crc,buf,uInt(n));
                if(cur->name==wanted) {
                    check(EVP_DigestUpdate(md.get(),buf,size_t(n))==1,"SHA-256更新エラー");
                    output->append(reinterpret_cast<const char*>(buf),size_t(n));selected+=bytes;
                }
            } else {
                check(inEntry==cur->plain && crc==cur->crc,"項目のCRC/サイズが一致しません");
                pending.erase(cur->name);cur=nullptr;++completed;
            }
        }
        Value r=hajimu_array();hajimu_array_push(&r,hajimu_bool(done));
        hajimu_array_push(&r,hajimu_number(double(completed)));hajimu_array_push(&r,hajimu_number(double(readTotal)));
        hajimu_array_push(&r,hajimu_number(double(selected)));hajimu_array_push(&r,done?textValue(resultHash):hajimu_null());
        return r;
    }
    bool finished() const {return done;}
};
static thread_local Handles<unique_ptr<Job>> active;
static Value begin(int,Args a) {
    ArchiveFilenameLocale locale;
    check(active.objects.size()<8,"同時に開ける検証ジョブは8件です");
    return active.add(make_unique<Job>(str(a[0]),str(a[1]),str(a[2]),str(a[3]),
               integer(a[4],0,maxTotal),integer(a[5],1,10000),integer(a[6],1,1000000)));
}
static Value step(int,Args a){
    ArchiveFilenameLocale locale;
    auto& j=*active.get(a[0]);
    try {auto r=j.step();if(j.finished())active.close(a[0]);return r;}
    catch (...) {active.close(a[0]);throw;}
}
static Value cancel(int,Args a){return active.close(a[0]);}
}
