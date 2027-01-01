# hajimu_zip

ZIP archive tools for Hajimu · [v0.5.0](https://github.com/ReoShiozawa/hajimu_zip/releases/tag/v0.5.0) · [API](#api) · [技術資料](docs/usage.md) · [変更履歴](CHANGELOG.md)

文字列やファイルをZIPにまとめ、項目の一覧取得や指定項目だけの展開ができます。

## 導入

[はじむ](https://github.com/ReoShiozawa/hajimu) v1.5.2 と最新の署名付き公式レジストリで確認しています。対象は macOS arm64、Ubuntu 24.04 x64、Windows x64 です。

```sh
# 新しいディレクトリでのみ初期化
hajimu pkg init
hajimu pkg add hajimu_zip
hajimu pkg audit
```

既存プロジェクトは初期化せず、更新時は `hajimu pkg update hajimu_zip` を実行します。名前が見つからない場合は[公式一覧の更新と実行環境の準備](https://github.com/ReoShiozawa/hajimu/blob/main/docs/PACKAGE_MANAGEMENT_V2.md)を確認してください。

| macOS | Ubuntu 24.04 | Windows・MSYS2 UCRT64 |
|---|---|---|
| `brew install libarchive` | `apt install libarchive-dev` | `pacman -S --needed mingw-w64-ucrt-x86_64-libarchive` |

ソースビルド用の開発ファイルも含みます。WindowsではUCRT64のbinをPATHに含めてください。

## 最初のプログラム

項目名には相対パスを指定します。バイナリは read_text でなく extract で新規の保存先に展開します。

[examples/quickstart.jp](examples/quickstart.jp) をプロジェクト直下で `hajimu quickstart.jp` として実行します。

```jp
取り込む "hajimu_zip" として P
P["作成"]("notes.zip","資料/メモ.txt","はじむ")
表示(P["読込"]("notes.zip","資料/メモ.txt"))
```

出力例：

```text
はじむ
```

## API

日本語名と英語名は同じ関数です。引数の順序も共通です。

| 日本語 | 英語と引数 |
|---|---|
| `作成` | `write_text(path, name, text)` |
| `圧縮` | `pack(path, entries)` |
| `一覧` | `list(path)` |
| `読込` | `read_text(path, name)` |
| `展開` | `extract(path, name, dest)` |
| `フォルダー圧縮` | `pack_dir(path, sourceDirectory, level)` |
| `一括展開` | `extract_all(path, newDirectory)` |
| `制限展開` | `extract_limited(path, newDirectory, maxBytes)` |
| `編集保存` | `revise(path, newZip, additions, removals)` |
| `展開開始` | `extract_begin(path, newDirectory, maxBytes)` |
| `展開続行` | `extract_step(handle)` |
| `展開中断` | `extract_cancel(handle)` |
| `エラー` | `last_error()` |

失敗時は次の操作の前に `P["エラー"]()` を確認してください。通常の戻り値が偽、空配列、0の場合と区別できます。制限とデータ形式は[技術資料](docs/usage.md)を参照してください。

## 開発とテスト

C++17、make、Python 3を使います。リポジトリ直下で実行してください。

```sh
make
python3 stress.py zip /path/to/nihongo
python3 tests/regression.py /path/to/nihongo
```

修正PRには、変更前に失敗して変更後に成功する最小の例を添えてください。[不具合報告](https://github.com/ReoShiozawa/hajimu_zip/issues/new)にはOS、はじむとパッケージの版、期待結果、実際の出力を記載し、認証情報や個人データは除いてください。

## ライセンス
[MIT License](LICENSE) © 2026 Reo Shiozawa。
[第三者の権利表示と再配布条件](THIRD_PARTY_NOTICES.txt)も参照してください。

バイナリ項目の上限付き分割読込・CRC32確認・新規ZIPへのバイト書込は [使用例](docs/usage.md#バイナリの項目を少しずつ読む) を参照してください。

SHA-256を別経路で確認できる項目を段階的に新規保存するには [検証してから展開](docs/usage.md#期待ハッシュが分かっている1項目だけを検証後に保存する) を使えます。
