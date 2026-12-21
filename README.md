# hajimu_zip 0.3.0

はじむ v1.5.2向け。単一スレッドで使用し、失敗時は直後に「エラー」または last_error() を呼びます。

作成/write_text(path,項目名,本文)、一覧/list(path)、読込/read_text(path,項目名)、圧縮/pack(path,[[項目名,入力パス],...])、展開/extract(path,項目名,出力先ファイル)。packとextractはバイナリ対応。出力先は呼び出し元で指定し、展開時に既存ファイルは置換しません。圧縮時はZIPを置換します。テキスト16MiB、ファイル単位512MiB、1万項目まで。UTF-8を使用してください。

libarchiveが必要です（Homebrew libarchive、Ubuntu libarchive-dev、MSYS2 UCRT64 libarchive）。例にはinput.binとdata.csvを用意してください。

## 検証

C++17とmakeでビルド。WindowsはMSYS2 UCRT64。はじむ本体を指定して次のコマンドを実行します。

```sh
make
python3 stress.py zip /path/to/nihongo
```

[はじむの実行例](example.jp) はローカルの .hjp を読み込みます。公式パッケージ導入後は取り込み先を "hajimu_zip" に変更してください。
