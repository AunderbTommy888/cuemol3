# CGAL への依存を外す

状態: **未実装**

## 1. 目的

libcuemol2 は CGAL (現在 6.1) を、ヘッダだけ (`CGAL_HEADER_ONLY=TRUE`、`CGAL_DISABLE_GMP=TRUE`) で使っている。
使っているのは 4 つの機能だけで、どれも自前のコードか小さいライブラリで置き換えられる。依存を外して次を得る。

- ダウンロードして管理する依存が 1 つ減る (deplibs の archive と build scripts の CGAL の設定)。
- CGAL の版上げのたびに出る手当てが無くなる。例: `update aabb tree impl to cgal-6.1` (AABB tree の型の変更)、
  Debug ビルドだけで出た `Kd_tree::build()` の `!is_built()` assertion (#875 で直した)。
- 重いテンプレートが無くなり、コンパイル時間が短くなる見込み (未計測)。`boost::zip_iterator` の利用も無くなる。

## 2. 現状

| # | 場所 | 用途 | 使っている CGAL |
|---|---|---|---|
| 1 | `src/modules/molstr/AtomPosMap2.{hpp,cpp}` | 最も近い原子を引く (k=1、半径の上限なし)。`MapSurfRenderer` (isosurf の分子の色、clip cap の表面の色) と `MolSurfRenderer` (molsurf の分子の色) が、頂点ごとに並列 (`qlib::parallel_for`) で問い合わせる | `Orthogonal_k_neighbor_search` (Kd-tree) |
| 2 | `src/modules/molstr/SelAroundImpl2.cpp` | 選択の `around` / `expand`: 子の選択の原子のうち最も近いものが距離 `dist` の内側か。Kd-tree は `SelCacheData` の ext data に置き、選択の cache と一緒に捨てる (`SelCacheData::clearExtData`) | 同上 |
| 3 | `src/modules/rendering/RendIntData_AABBTree.cpp` | POV-Ray / LuxRender の書き出しで、edge と silhouette の線が見えるか (`isVertVisible` / `isVertSilVisible` / `isVertSilVisible2` / `calcEdgeIntrsec`)。線分・光線と mesh の三角形の交差をすべて列挙する (`all_intersections`)。`PovSilBuilder` と `LuxRendDisplayContext` が `buildAABBTree` を呼ぶ | `AABB_tree`、`AABB_traits_3`、`AABB_triangle_primitive_3` |
| 4 | `src/modules/surface/CutByPlane2Mesh.cpp` | 分子表面を平面で切ったときの切り口の面 (`MolSurfObj::cutByPlane2`、tritium の `cutSurfByPlane` service)。切り口の輪 (穴を含む、`Boundary` の入れ子) を制約付き Delaunay で三角形に分け、`Delaunay_mesher_2` で辺の長さの上限 `m_cdiv` (= 1 / 密度) まで細かくする。内側の三角形は重心の内外判定 (`Boundary::isEnclosing`) で選ぶ | `Constrained_Delaunay_triangulation_2`、`Delaunay_mesher_2`、`Delaunay_mesh_size_criteria_2`、`Exact_predicates_inexact_constructions_kernel` |

- `src/modules/rendering/RendIntData.cpp` にも CGAL の AABB tree のコードがあるが、`#if 0` の中で使われていない
  (3 の旧版)。
- 既存の代わりになりそうなもの:
  - `qlib::BSPTree` (`MolSurfBuilder`、`RendIntData`、`NuclBasePair` が使う): 半径検索 (`findAround`) だけで、
    最も近い点は引けない。検索のたびに内部のバッファ (`m_ibuf`) に書くので、並列の問い合わせには使えない。
  - `SelAroundImpl.cpp` (`chkAroundNode`、今もビルドされている旧版): 外接箱で絞ってから子の選択の原子を順に見る。
    大きい分子では遅いので、戻す先にはしない。
  - `CutByPlane::makeSection` (`cutByPlane`、旧版の自前の切り口): 自分で「tesselation may be incorrect」と
    出す場合があり、品質を確かめていない。
  - Embree は `ENABLE_UMBREON` のときだけの依存なので、rendering module の 3 からは当てにできない。
- ビルドへの組み込み:
  - `build_scripts/deplibs.env` の `CGAL_VER=6.1`。CGAL 自体は deplibs の archive (`deplibs_*.tar.bz2`、この
    リポジトリの外で作る) に入っている。
  - `build_scripts/build_libcuemol2_posix/run.sh` (`-DCGAL_DIR=...`、`-DCGAL_DO_NOT_WARN_ABOUT_CMAKE_BUILD_TYPE`、
    `-DCGAL_DISABLE_GMP`、`-DCGAL_HEADER_ONLY`) と `build_scripts/build_libcuemol2_win.bat` (`-DCGAL_ROOT=...` ほか同じ)。
  - `src/CMakeLists.txt` の `find_package(CGAL REQUIRED)` と最終リンクの `CGAL::CGAL`。
  - `src/modules/molstr/CMakeLists.txt`、`src/modules/rendering/CMakeLists.txt`、
    `src/modules/surface/CMakeLists.txt` の `CGAL::CGAL`。
  - `docs/architecture/cuetty-linux-portable.md` が build scripts 側の依存として CGAL に触れている。

## 3. 方針

4 つを 1 つずつ置き換え、最後に CGAL をビルドから外す。各段階は単独の PR にする (前の段階が merge されてから次を
始める)。置き換えた段階でも CGAL は残っているので、どの段階で止めてもビルドは通る。

### 3.1 最も近い原子の探索 (1・2)

`molstr` に、原子の位置の集合に対する検索構造を 1 つ作り、`AtomPosMap2` と `SelAroundImpl2` の両方で使う。

- 構造: 一様グリッド (セルの幅は固定値か原子数から決める) に原子の index を入れる。CSR 形式
  (`start[c]` / `idx[]`) で、構築後は読み取りだけにして、並列の問い合わせを安全にする
  (`DirectSurfRenderer::CapAtomGrid` と同じ持ち方)。
- 問い合わせ:
  - `nearest(p)`: 最も近い点の id。セルを殻状に広げて調べ、見つかった距離で打ち切る。範囲外の点も引けること
    (isosurf の頂点は原子から離れていることがある)。
  - `anyWithin(p, r)`: 半径 `r` の内側に点があるか (`around` / `expand` 用)。最も近い点を求めずに済む。
- `AtomPosMap2` の公開の API (`generate` / `ensureBuilt` / `searchNearestAtom` / `searchNearestAtoms`) は変えない。
  `ensureBuilt` は構築を `generate` で済ませるので何もしない関数になる (呼び出し側は残してよい)。
- 等距離の原子が複数あるときの選び方は Kd-tree と変わりうる。色の境目の頂点の色が変わりうるが、仕様として
  どちらかに決まっていればよい。

### 3.2 edge / silhouette の見え方 (3)

`rendering` に、三角形の集合に対する BVH (中点か SAH で分割) と、線分・光線と三角形の交差 (Moller-Trumbore) を
自前で書く。

- 今のコードが使うのは「線分・光線と交差する三角形をすべて列挙し、交点と三角形の id を返す」だけ。
  `all_intersections` と同じ結果 (交点、primitive の id) を返す関数を 1 つ用意して、
  `RendIntData_AABBTree.cpp` の 4 つの関数の中身をほぼそのまま移す。
- `RendIntData.cpp` の `#if 0` の旧版はこのとき消す。

### 3.3 切り口の三角形分割 (4)

制約付き Delaunay は小さい外部ライブラリに任せ、辺の長さの上限は事前に足す点で満たす。

- 候補:
  - **artem-ogre/CDT** (ヘッダのみ、MPL-2.0): 制約付き Delaunay、穴 (外側の三角形の除去) に対応。
  - **poly2tri** (BSD-3): 制約付き Delaunay、穴に対応。入力の重なり・重複点に弱い。
  - Shewchuk の Triangle はライセンスが商用利用を除外するので使わない。
- 辺の長さの上限 (`Delaunay_mesher_2` の役割) の代わり:
  1. 輪の辺を、長さ `m_cdiv` 以下になるよう分ける。
  2. 切り口の内側に、間隔 `m_cdiv` 程度の格子点を足す (輪に近すぎる点は捨てる)。
  3. 全体を制約付き Delaunay で分け、内側の三角形を選ぶ。
  Delaunay の細分化 (角度の保証) は無くなるが、切り口は平面で、色を頂点に載せるための細かさが要るだけなので、
  格子点で足りる見込み。
- 今の例外の扱い (制約の挿入の失敗は log に出して切り口を作らない、細分化の失敗は例外) は、ライブラリの
  失敗の出し方に合わせて同じ振る舞いにする。

### 3.4 CGAL をビルドから外す

3.1〜3.3 が済んだら、2 章「ビルドへの組み込み」の項目をすべて消す。deplibs の archive から CGAL を除くのは
archive を作る側の作業で、この段階には含めない (archive に残っていても害はない)。

## 4. 変えないもの

- 機能と API: `AtomPosMap2` の公開の API、選択の文法 (`around` / `expand`)、`MolSurfObj::cutByPlane2` の引数、
  POV-Ray / LuxRender の出力の形式。
- `qlib::BSPTree` を使っている既存のコード (`MolSurfBuilder` など)。今回の置き換えの対象にしない。

## 5. 作業の順序とテスト

テストは各段階の契約を pin する最小のものに絞る (CLAUDE.md の「テスト方針」)。

1. **3.1 (PR 1)**
   - 先に: 既存の `src/tests/modules/xtal/test_atomposmap2.cpp` (最も近い原子、作り直し、原子 0 個) がそのまま
     通ることを確かめる。`around` の振る舞いを pin するテストが無いので、置き換えの前に 1 件足す
     (`around` / `expand` の距離の境界: 内側の原子は入り、外側は入らない、子の選択の原子の扱い)。
   - 新しい検索構造のテストは、Kd-tree との一致 (乱数の点で `nearest` が総当たりと同じ点を返す) の 1 件。
   - アプリでの確認: isosurf / molsurf の分子の色、`around` の選択。
2. **3.2 (PR 2)**
   - 先に: 小さい mesh (2 枚の三角形) で、遮られる線分と遮られない線分の `isVertVisible` の結果を pin する。
   - アプリでの確認: POV-Ray 書き出しの edge と silhouette を、変更の前後で同じ scene について比べる
     (線の本数と見た目)。
3. **3.3 (PR 3)**
   - 先に: 穴のある輪 (正方形の中に正方形の穴) を三角形に分け、「面積の和が輪の面積に等しい」
     「穴の中に三角形が無い」「辺の長さが上限を大きく超えない」を pin する。
   - アプリでの確認: tritium の表面を平面で切る機能 (body / section の組み合わせ) で、切り口が欠けないこと。
   - 外部ライブラリを入れるなら、置き場所 (vendored か deplibs か) とライセンスの表示を決める。
4. **3.4 (PR 4)**: CGAL を外して、macOS / Linux / Windows の CI (`build2.yml`、`Build (Linux)`) が通ること。
   Windows の UXP ビルドは libcuemol2 のヘッダを C++17 なしで include するので、新しいヘッダを公開の
   ヘッダに入れない (実装の `.cpp` に閉じる)。
5. 各段階の仕様 (検索構造、BVH、切り口の分け方) を `docs/architecture/` に書き起こし、済んだ段階をこの plan
   から消す。全部済んだらこの plan を削除し、`_index.md` の行も消す。

## 6. 決めること

- 3.3 の外部ライブラリ (artem-ogre/CDT か poly2tri か) と、その置き場所。
- 3.1 のグリッドのセル幅の決め方 (固定値か、原子数と外接箱から決めるか)。
