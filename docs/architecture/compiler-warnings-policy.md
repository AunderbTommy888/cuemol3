# libcuemol2 のコンパイラ警告の扱い

libcuemol2 の警告をどこで抑制し、どこで直すかの規則。第三者コードの警告は抑制して、自前コードの警告
(本物のバグを含む) が埋もれないようにする。

## 3 つに分ける

- **上流をそのまま取り込んだライブラリ** (`zlib` / `expat` / `pcre` / `libpng`): **ソースを編集しない**。上流から
  再同期するので、手で直すと次の更新で消えるか衝突する。警告は各ターゲット (`qmzlib` / `qmexpat` / `qmpcre` /
  `qmpng`) の CMakeLists.txt でまとめて消す:
  `target_compile_options(<tgt> PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)` (例 `src/zlib/CMakeLists.txt`)。
- **プロジェクトで改変しているフォーク** (`molanl` の `mmdb` / `ssmlib`、`surface` の `BALL`): 既に C++17 対応や
  バグ修正で手が入っており、上流と再同期しない。**本物のバグは直してよい** が、大量のスタイル的な警告は直さず
  抑制する。自前コードと同じライブラリに入っているので、ターゲット全体ではなく **ソース単位** で抑制する:
  `set_source_files_properties(${MOLANL_VENDORED_SRCS} PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")`
  (`src/modules/molanl/CMakeLists.txt`、`surface` は `SURFACE_VENDORED_SRCS`)。header only の US-align も、それを
  include する唯一のファイル `USalignImpl.cpp` だけを同じ方法で抑制する。
- **自前コード**: 抑制せずに直す。

生成コードも抑制する: Bison / Flex が出す parser (`gfx` の color parser、`molstr` の selection parser) は
`set_source_files_properties` で `-w` / `/w` にする。

`minpack/` と `edtsurf/` は第三者由来だが抑制していない (警告はそのまま出る)。`smospl/` は ALGLIB を外した
自前コードになっている。

## 自前コードの慣習

- `qlib::uid_t` (`unsigned long`、LP64 では 64 bit) を printf 系の書式に渡すときは **`(int)` にキャストして `%d`**
  (`MB_DPRINTLN("... %d", (int)m_uid)`)。`%lu` は使わない。`size_t` も同様に `(int)`、`%p` には `(void*)` を渡す。
  書式の文字列と出力内容は変えない。
- 仮想関数の override には `override` を付ける。リポジトリ直下の `.clang-tidy` は `modernize-use-override` だけを
  有効にしており (`clang-tidy -p <build-dir> <file>`、`compile_commands.json` が要る)、上の第三者ディレクトリは
  `ExcludeHeaderFilterRegex` で対象外にしている。C++ の lint task は無い。

## 警告の確認

ローカルの `task build_libcuemol2` は差分ビルドなので、コンパイル済みのファイルの警告は出ない。全体の警告は
CI のログ (全 TU をコンパイルし、sccache が cache hit 時も stderr を再生する) で見る。Windows の CI は
clang-cl でビルドする ([windows-clang-build](windows-clang-build.md))。
