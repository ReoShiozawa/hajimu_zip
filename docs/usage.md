# hajimu_zip の仕様と使用例

[READMEに戻る](../README.md)

作成/write_text(path,項目名,本文)、一覧/list(path)、読込/read_text(path,項目名)、圧縮/pack(path,[[項目名,入力パス],...])、展開/extract(path,項目名,出力先ファイル)。packとextractはバイナリ対応。出力先は呼び出し元で指定し、展開時に既存ファイルは置換しません。圧縮時はZIPを置換します。テキスト16MiB、ファイル単位512MiB、1万項目まで。UTF-8を使用してください。

libarchiveが必要です（Homebrew libarchive、Ubuntu libarchive-dev、MSYS2 UCRT64 libarchive）。リポジトリ内の example.jp には input.bin と data.csv が必要です。
