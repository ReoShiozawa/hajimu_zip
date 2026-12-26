#define PACKAGE_VERSION "0.3.0"
#include "common.hpp"
#include "output.hpp"
#include <set>
#include <archive.h>
#include <archive_entry.h>
#include "filename_locale.hpp"
static void verify(archive* ar,int rc){
    if(rc!=ARCHIVE_OK) throw runtime_error(archive_error_string(ar)?archive_error_string(ar):"ZIP処理失敗");
}
static void validName(const string& name){
    check(!name.empty() && name.size()<=1024 && name.find_first_of("\\:")==string::npos &&
          name.back()!='/',"ZIP項目名が不正です");
    istringstream parts(name);
    string part;
    while(getline(parts,part,'/'))
        check(!part.empty() && part!="." && part!="..","相対パスの指定が不正です");
}
static void addEntry(archive* ar,string name,string data,bool fromDisk){
    validName(name);
    ifstream input;
    int64_t size=data.size();
    if(fromDisk){
        input.open(fs::u8path(data),ios::binary|ios::ate);
        size=input.tellg();
        check(size>=0 && size<=536870912,"入力ファイルが不正か512MiBを超えています");
        input.seekg(0);
    }
    unique_ptr<archive_entry,decltype(&archive_entry_free)> entry(archive_entry_new(),archive_entry_free);
    archive_entry_set_pathname_utf8(entry.get(),name.c_str());
    archive_entry_set_filetype(entry.get(),AE_IFREG);
    archive_entry_set_perm(entry.get(),0644);
    archive_entry_set_size(entry.get(),size);
    verify(ar,archive_write_header(ar,entry.get()));
    char buffer[65536];
    for(int64_t offset=0;offset<size;){
        size_t chunk=min<int64_t>(sizeof(buffer),size-offset);
        if(fromDisk) check(bool(input.read(buffer,chunk)),"入力の読み込み失敗");
        check(archive_write_data(ar,fromDisk?buffer:data.data()+offset,chunk)==ssize_t(chunk),"圧縮失敗");
        offset+=chunk;
    }
    verify(ar,archive_write_finish_entry(ar));
}
static Value writeZip(int argc,Args a){
    ArchiveFilenameLocale filenameLocale;
    Output file(str(a[0]));
    unique_ptr<archive,decltype(&archive_write_free)> out(archive_write_new(),archive_write_free);
    auto ar=out.get();
    verify(ar,archive_write_set_format_zip(ar));
    verify(ar,archive_write_set_format_option(ar,"zip","hdrcharset","UTF-8"));
    verify(ar,archive_write_open_fd(ar,file.descriptor()));
    if(argc==3) addEntry(ar,str(a[1]),str(a[2]),false);
    else {
        set<string> seen;
        int n=len(a[1]);
        check(n>0 && n<=10000,"1〜10000ファイルを指定してください");
        for(int i=0;i<n;i++){
            auto& pair=at(a[1],i);
            check(len(pair)==2,"[項目名,ファイルパス]が必要です");
            string name=str(at(pair,0));
            check(seen.insert(name).second,"項目名が重複しています");
            addEntry(ar,name,str(at(pair,1)),true);
        }
    }
    verify(ar,archive_write_close(ar));
    return file.finish();
}
// 保存先は呼び出し元が指定した単一ファイル。アーカイブの項目名をパスにしない。
template<bool list> static Value readZip(int argc,Args a){
    ArchiveFilenameLocale filenameLocale;
    unique_ptr<archive,decltype(&archive_read_free)> in(archive_read_new(),archive_read_free);
    auto ar=in.get();
    verify(ar,archive_read_support_format_zip(ar));
#ifdef _WIN32
    verify(ar,archive_read_open_filename_w(ar,fs::u8path(str(a[0])).c_str(),16384));
#else
    verify(ar,archive_read_open_filename(ar,str(a[0]).c_str(),16384));
#endif
    archive_entry* entry;
    vector<string> names;
    int rc;
    while((rc=archive_read_next_header(ar,&entry))==ARCHIVE_OK){
        auto name=archive_entry_pathname_utf8(entry);
        check(name && strlen(name)<=1024 && names.size()<10000,"項目名または件数が不正です");
        names.emplace_back(name);
        if(!list && names.back()==str(a[1])){
            check(archive_entry_filetype(entry)==AE_IFREG && !archive_entry_hardlink(entry),"通常ファイルのみ対応");
            unique_ptr<Output> output;
            if(argc==3) output=make_unique<Output>(str(a[2]));
            string text;
            char buf[65536];
            ssize_t n;
            size_t total=0;
            while((n=archive_read_data(ar,buf,sizeof(buf)))>0){
                total+=n;
                check(total<=(output?536870912:16777216),"展開サイズ制限を超えました");
                if(output) output->append(buf,n);
                else text.append(buf,n);
            }
            check(n==0,"ZIP展開失敗");
            return output?output->finish(false):textValue(text);
        }
        verify(ar,archive_read_data_skip(ar));
    }
    check(rc==ARCHIVE_EOF && list,"ZIP項目が見つかりません");
    auto result=hajimu_array();
    for(auto& s:names) hajimu_array_push(&result,textValue(s));
    return result;
}
PLUGIN("hajimu_zip",API("作成","write_text",writeZip,3),API("圧縮","pack",writeZip,2),
       API("一覧","list",readZip<true>,1),API("読込","read_text",readZip<false>,2),
       API("展開","extract",readZip<false>,3))
