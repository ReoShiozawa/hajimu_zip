// ZIP内の単一項目を、文字列や一時ファイルに変換せずに扱う。
// libarchiveが終端を検証してからだけ、全体のCRCと完了を返す。
#pragma once
#include <zlib.h>

namespace binary_entry {
constexpr int chunkLimit = 8192;            // Hajimuの数値配列は1バイトより大きい
constexpr int entryLimit = 512 * 1024 * 1024;
constexpr int writeLimit = 1024 * 1024;

struct Reader {
    unique_ptr<archive, decltype(&archive_read_free)> input{archive_read_new(), archive_read_free};
    string wanted;
    int limit, entries = 0;
    int64_t declared = -1, consumed = 0;
    uLong crc = crc32(0L, Z_NULL, 0);

    Reader(const string& source, const string& name, int maxBytes): wanted(name), limit(maxBytes) {
        relativeName(name);
        auto* ar = input.get();
        check(ar != nullptr, "ZIP読込の準備ができません");
        verify(ar, archive_read_support_format_zip_seekable(ar));
#ifdef _WIN32
        verify(ar, archive_read_open_filename_w(ar, fs::u8path(source).c_str(), 16384));
#else
        verify(ar, archive_read_open_filename(ar, source.c_str(), 16384));
#endif
        auto* target = nextMatch();
        check(target != nullptr, "ZIP項目が見つかりません");
        check(archive_entry_filetype(target) == AE_IFREG && !archive_entry_hardlink(target) &&
              !archive_entry_symlink(target) && !archive_entry_is_encrypted(target), "通常の非暗号化項目が必要です");
        if (archive_entry_size_is_set(target)) {
            declared = archive_entry_size(target);
            check(declared >= 0 && declared <= limit, "項目サイズが上限を超えています");
        }
    }

    archive_entry* nextMatch() {
        auto* ar = input.get();
        archive_entry* item = nullptr;
        for (;;) {
            int status = archive_read_next_header(ar, &item);
            if (status == ARCHIVE_EOF) return nullptr;
            verify(ar, status);
            auto* raw = archive_entry_pathname_utf8(item);
            check(++entries <= 10000 && raw && strlen(raw) <= 1024, "項目数または名前の上限です");
            if (wanted == raw) return item;
            verify(ar, archive_read_data_skip(ar));
        }
    }

    Value read(int count, bool& done) {
        unsigned char bytes[chunkLimit];
        auto* ar = input.get();
        auto n = archive_read_data(ar, bytes, size_t(count));
        check(n >= 0, "ZIP項目の展開または整合性確認に失敗しました");
        check(n <= limit - consumed, "展開サイズが上限を超えました");
        consumed += n;
        if (n > 0) crc = crc32(crc, bytes, static_cast<uInt>(n));
        else {
            check(declared < 0 || consumed == declared, "展開サイズが宣言と一致しません");
            check(nextMatch() == nullptr, "同名のZIP項目が重複しています");
            verify(ar, archive_read_close(ar));
            done = true;
        }
        auto chunk = hajimu_array();
        for (int i = 0; i < n; ++i) hajimu_array_push(&chunk, hajimu_number(bytes[i]));
        auto result = hajimu_array();
        hajimu_array_push(&result, hajimu_bool(done));
        hajimu_array_push(&result, chunk);
        hajimu_array_push(&result, done ? hajimu_number(crc) : hajimu_null());
        return result;
    }
};
static thread_local Handles<unique_ptr<Reader>> active;

static Value begin(int, Args a) {
    ArchiveFilenameLocale locale;
    check(active.objects.size() < 32, "同時に開く項目は32個までです");
    return active.add(make_unique<Reader>(str(a[0]), str(a[1]), integer(a[2], 0, entryLimit)));
}
static Value step(int, Args a) {
    ArchiveFilenameLocale locale;
    auto& reader = *active.get(a[0]);
    try {
        bool done = false;
        Value result = reader.read(integer(a[1], 1, chunkLimit), done);
        if (done) active.close(a[0]);
        return result;
    } catch (...) {
        active.close(a[0]);
        throw;
    }
}
static Value cancel(int, Args a) { return active.close(a[0]); }

// 小さなバイナリを新規ZIPの単一項目として書き出す。既存ファイルは上書きしない。
static Value write(int, Args a) {
    ArchiveFilenameLocale locale;
    auto name = str(a[1]);
    relativeName(name);
    int count = len(a[2]);
    check(count <= writeLimit, "一括書込は1MiBまでです");
    string bytes;
    bytes.reserve(count);
    for (int i = 0; i < count; ++i) bytes.push_back(static_cast<char>(integer(at(a[2], i), 0, 255)));
    Output output(str(a[0]));
    unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    auto* ar = writer.get();
    check(ar != nullptr, "ZIP書込の準備ができません");
    verify(ar, archive_write_set_format_zip(ar));
    verify(ar, archive_write_set_format_option(ar, "zip", "hdrcharset", "UTF-8"));
    verify(ar, archive_write_open_fd(ar, output.descriptor()));
    addEntry(ar, name, std::move(bytes), false);
    verify(ar, archive_write_close(ar));
    return output.finish(false);
}
}
