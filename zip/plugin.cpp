#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#define PACKAGE_VERSION "0.5.0"
#include "common.hpp"
#include "output.hpp"
#include <set>
#include <random>
#include <cctype>
#ifndef _WIN32
#include <sys/stat.h>
#include <fcntl.h>
#endif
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
static void checkComponent(string part){
    check(!part.empty() && part.back()!='.' && part.back()!=' ' &&
          part.find_first_of("<>\"|?*")==string::npos,"展開できないファイル名です");
    for(auto& c:part){
        check((unsigned char)c>=32,"制御文字は使用できません");
        if(c>='a' && c<='z') c-=32;
    }
    part=part.substr(0,part.find('.'));
    while(!part.empty() && part.back()==' ') part.pop_back();
    check(part!="CON" && part!="NUL" && part!="AUX" && part!="PRN" &&
          part!="CONIN$" && part!="CONOUT$" &&
          !((part.substr(0,3)=="COM" || part.substr(0,3)=="LPT") &&
            ((part.size()==4 && isdigit((unsigned char)part[3])) ||
             part.substr(3)=="¹" || part.substr(3)=="²" || part.substr(3)=="³")),
          "予約されたファイル名です");
}
static fs::path relativeName(const string& name){
    validName(name);
    istringstream parts(name);
    string part;
    int depth=0;
    while(getline(parts,part,'/')){
        check(++depth<=64,"階層が深すぎます");
        checkComponent(part);
    }
    return fs::u8path(name);
}
static void packFolder(archive* ar,const fs::path& root){
    check(fs::is_directory(fs::symlink_status(root)),"通常のフォルダーを指定してください");
    size_t count=0;
    for(const auto& file:fs::recursive_directory_iterator(root)){
        check(++count<=10000,"項目数制限を超えました");
        auto name=file.path().lexically_relative(root).generic_u8string();
        relativeName(name);
        auto status=file.symlink_status();
#ifdef _WIN32
        check(!(GetFileAttributesW(file.path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"リンクは圧縮できません");
#endif
        if(fs::is_directory(status)){
            unique_ptr<archive_entry,decltype(&archive_entry_free)> dir(archive_entry_new(),archive_entry_free);
            archive_entry_set_pathname_utf8(dir.get(),(name+"/").c_str());
            archive_entry_set_filetype(dir.get(),AE_IFDIR);
            archive_entry_set_perm(dir.get(),0755);
            archive_entry_set_size(dir.get(),0);
            verify(ar,archive_write_header(ar,dir.get()));
            verify(ar,archive_write_finish_entry(ar));
        }else{
            check(fs::is_regular_file(status),"通常ファイルとフォルダーのみ対応");
            addEntry(ar,name,file.path().u8string(),true);
        }
    }
}
template<bool folder=false> static Value writeZip(int argc,Args a){
    ArchiveFilenameLocale filenameLocale;
    fs::path root;
    if(folder){
        root=fs::u8path(str(a[1]));
        auto parent=fs::absolute(fs::u8path(str(a[0]))).parent_path();
        for(auto dir=fs::canonical(parent);;dir=dir.parent_path()){
            check(!fs::equivalent(root,dir),"出力先は圧縮対象の外に指定してください");
            if(dir==dir.root_path()) break;
        }
    }
    Output file(str(a[0]));
    unique_ptr<archive,decltype(&archive_write_free)> out(archive_write_new(),archive_write_free);
    auto ar=out.get();
    verify(ar,archive_write_set_format_zip(ar));
    verify(ar,archive_write_set_format_option(ar,"zip","hdrcharset","UTF-8"));
    if(folder) verify(ar,archive_write_set_format_option(ar,"zip","compression-level",to_string(integer(a[2],0,9)).c_str()));
    verify(ar,archive_write_open_fd(ar,file.descriptor()));
    if(folder) packFolder(ar,root);
    else if(argc==3) addEntry(ar,str(a[1]),str(a[2]),false);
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
// 非公開の空ディレクトリに展開し、全項目の検査後に既存パスを置換せず公開する。
struct Staging {
    fs::path dir;
    explicit Staging(const fs::path& dest){
        check(!dest.filename().empty() && !fs::exists(fs::symlink_status(dest)),"展開先は新しいフォルダー名を指定してください");
        dir=dest.parent_path()/(".hjp-unpack-"+to_string(random_device{}())+"-"+to_string(random_device{}()));
#ifdef _WIN32
        check(fs::create_directory(dir),"一時フォルダー作成失敗");
#else
        check(::mkdir(dir.c_str(),0700)==0,"一時フォルダー作成失敗");
#endif
    }
    ~Staging(){
        error_code ec;
        if(!dir.empty()) fs::remove_all(dir,ec);
    }
    void publish(const fs::path& dest){
#ifdef _WIN32
        bool ok=MoveFileW(dir.c_str(),dest.c_str());
#elif defined(__APPLE__)
        bool ok=renamex_np(dir.c_str(),dest.c_str(),RENAME_EXCL)==0;
#elif defined(__linux__)
        bool ok=renameat2(AT_FDCWD,dir.c_str(),AT_FDCWD,dest.c_str(),RENAME_NOREPLACE)==0;
#else
        bool ok=false;
#endif
        check(ok,"展開先を作成できません");
        dir.clear();
    }
};
struct Extraction {
    fs::path dest;
    Staging stage;
    unique_ptr<archive,decltype(&archive_read_free)> in{archive_read_new(),archive_read_free};
    archive* ar=in.get();
    set<string> seen;
    unique_ptr<Output> out;
    int64_t total=0,limit=0,budget;
    int completed=0;

    Extraction(string source,string target,int64_t maxBytes):
        dest(fs::absolute(fs::u8path(target))),stage(dest),budget(maxBytes){
        check(ar,"読み込み準備失敗");
        verify(ar,archive_read_support_format_zip(ar));
#ifdef _WIN32
        verify(ar,archive_read_open_filename_w(ar,fs::u8path(source).c_str(),16384));
#else
        verify(ar,archive_read_open_filename(ar,source.c_str(),16384));
#endif
    }
    void beginEntry(archive_entry* entry){
        auto raw=archive_entry_pathname_utf8(entry);
        check(raw && !archive_entry_hardlink(entry) && !archive_entry_symlink(entry) &&
              !archive_entry_is_encrypted(entry),"項目名・リンク・暗号化を確認してください");
        string name=raw;
        bool folder=archive_entry_filetype(entry)==AE_IFDIR;
        check(folder || archive_entry_filetype(entry)==AE_IFREG,"通常ファイルとフォルダーのみ対応");
        if(folder && !name.empty() && name.back()=='/') name.pop_back();
        check(seen.size()<10000 && seen.insert(name).second,"項目数超過または重複です");
        auto path=stage.dir/relativeName(name);
        if(folder){
            check(archive_entry_size(entry)==0,"フォルダーにデータがあります");
            fs::create_directories(path);
            verify(ar,archive_read_data_skip(ar));
            completed++;
            return;
        }
        fs::create_directories(path.parent_path());
        out=make_unique<Output>(path.u8string());
        limit=536870912;
    }
    // データ量だけでなく空ファイル数でも区切り、呼び出し元へ制御を戻す。
    bool step(){
        char buf[65536];
        for(int i=0;i<16;i++){
            if(!out){
                archive_entry* entry;
                int rc=archive_read_next_header(ar,&entry);
                if(rc==ARCHIVE_EOF){
                    verify(ar,archive_read_close(ar));
                    return true;
                }
                verify(ar,rc);
                beginEntry(entry);
                continue;
            }
            auto n=archive_read_data(ar,buf,sizeof(buf));
            check(n>=0,"ZIP展開失敗");
            if(!n){
                out->finish(false);
                out.reset();
                completed++;
                continue;
            }
            check(n<=limit && n<=budget-total,"展開サイズ制限を超えました");
            limit-=n;
            total+=n;
            out->append(buf,n);
        }
        return false;
    }
};
static thread_local Handles<unique_ptr<Extraction>> jobs;
static Value extractAll(int argc,Args a){
    ArchiveFilenameLocale filenameLocale;
    Extraction job(str(a[0]),str(a[1]),argc==3?integer(a[2]):536870912);
    while(!job.step()){}
    job.stage.publish(job.dest);
    return hajimu_bool(true);
}
// 元のZIPを変更せず、作業用フォルダーで変更して別名で書き出す。
static Value revise(int,Args a){
    ArchiveFilenameLocale filenameLocale;
    string dest=str(a[1]);
    Extraction job(str(a[0]),dest,536870912);
    while(!job.step()){}
    int drops=len(a[3]),adds=len(a[2]);
    check(drops<=10000 && adds<=10000,"変更項目数の上限です");
    for(int i=0;i<drops;i++){
        auto file=job.stage.dir/relativeName(str(at(a[3],i)));
        auto bytes=fs::is_regular_file(file)?fs::file_size(file):0;
        check(fs::is_regular_file(file) && fs::remove(file),"削除対象のファイルがありません");
        job.total-=bytes;
    }
    for(int i=0;i<adds;i++){
        auto& pair=at(a[2],i);
        check(len(pair)==2,"[項目名,入力ファイル]を指定してください");
        auto file=job.stage.dir/relativeName(str(at(pair,0)));
        auto source=fs::u8path(str(at(pair,1)));
        check(fs::is_regular_file(fs::symlink_status(source)) && fs::file_size(source)<=536870912,
              "512MiB以下の通常ファイルを指定してください");
        check(fs::file_size(source)<=uintmax_t(job.budget-job.total),"編集結果は合計512MiBまでです");
        fs::create_directories(file.parent_path());
        check(fs::copy_file(source,file),"追加できません");
        job.total+=fs::file_size(file);
        check(job.total<=job.budget,"編集結果は合計512MiBまでです");
    }
    Output file(dest);
    unique_ptr<archive,decltype(&archive_write_free)> out(archive_write_new(),archive_write_free);
    auto ar=out.get();
    verify(ar,archive_write_set_format_zip(ar));
    verify(ar,archive_write_set_format_option(ar,"zip","hdrcharset","UTF-8"));
    verify(ar,archive_write_open_fd(ar,file.descriptor()));
    packFolder(ar,job.stage.dir);
    verify(ar,archive_write_close(ar));
    return file.finish(false);
}
static Value start(int,Args a){
    ArchiveFilenameLocale filenameLocale;
    check(jobs.objects.size()<32,"実行中の展開が多すぎます");
    return jobs.add(make_unique<Extraction>(str(a[0]),str(a[1]),integer(a[2])));
}
static Value cancel(int,Args a){return jobs.close(a[0]);}
static Value advanceJob(int,Args a){
    ArchiveFilenameLocale filenameLocale;
    auto& job=*jobs.get(a[0]);
    try {
        bool done=job.step();
        if(done) job.stage.publish(job.dest);
        auto result=hajimu_array();
        hajimu_array_push(&result,hajimu_bool(done));
        hajimu_array_push(&result,hajimu_number(job.completed));
        hajimu_array_push(&result,hajimu_number(job.total));
        if(done) jobs.close(a[0]);
        return result;
    }catch(...){
        jobs.close(a[0]);
        throw;
    }
}
#include "binary_entry.hpp"
#include "verify_archive.hpp"
#include "pinned_extract.hpp"
PLUGIN("hajimu_zip",
       API("検証展開開始","pinned_extract_begin",pinned_extract::begin,7),
       API("検証展開続行","pinned_extract_step",pinned_extract::step,1),
       API("検証展開中断","pinned_extract_cancel",pinned_extract::cancel,1),
       API("全体検証","verify_archive",verification::validate,4),
       API("バイト読込開始","binary_open",binary_entry::begin,3),
       API("バイト読込続行","binary_read",binary_entry::step,2),
       API("バイト読込中断","binary_cancel",binary_entry::cancel,1),
       API("バイト書込","write_bytes",binary_entry::write,3),API("作成","write_text",writeZip<false>,3),API("圧縮","pack",writeZip<false>,2),
       API("フォルダー圧縮","pack_dir",writeZip<true>,3),
       API("展開開始","extract_begin",start,3),API("展開続行","extract_step",advanceJob,1),
       API("展開中断","extract_cancel",cancel,1),
       API("編集保存","revise",revise,4),
       API("一括展開","extract_all",extractAll,2),API("制限展開","extract_limited",extractAll,3),
       API("一覧","list",readZip<true>,1),API("読込","read_text",readZip<false>,2),
       API("展開","extract",readZip<false>,3))
