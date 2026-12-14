# View pane のドラッグ操作の改善と、slab の上限 (distance * 2) の解消

- 作成: 2026-12-13 (2026-12-14 改訂: slab の上限を主題に加え、PyMOL / ChimeraX と同じ方式にした)
- 状態: 未着手
- 関連: [ADR-0025](../migration/adr/ADR-0025-view-panel.md) (View pane の移植判断。実装時に改訂する)

## 1. 背景

「slab を横ドラッグで変えようとすると、一度大きい値になることが多い」という報告があった。
調べた結果、問題は 2 つに分かれる。

### 1.1 slab が `distance * 2` で頭打ちになる (主因)

`View::setSlabDepth` (`src/qsys/View.cpp`) は slab を `0.1 .. distance*2` に切り詰める。
既定の distance は 200 なので、slab は 400 までしか入らない。

- **View pane**: ドラッグ中は refetch を止めて「開始値 + 累積」を表示しているので、表示だけが
  400 を超えて増え、ドラッグを終えた瞬間に 400 へ戻る。報告された「急に変わる」はこれ
- **巨大構造 (電顕の複合体など)**: 奥行きが 400 A を超える構造では、slab を構造全体に
  広げられない。`View::fitToBox` (Fit view) も同じ切り詰めを通るので、fit しても手前と奥が
  切れる。3D ビュー上のマウスによる slab 操作 (`VIEW_SLAB`) も同じ

この制限は「slab の手前側の面 (`distance - slab/2`) がカメラより前にあること」から来ている。
ただし現状でも一貫していない:

- `xtal/DensityMap.cpp` の fit は、slab が足りないとき `setViewDist(sd/2)` で distance を
  先に広げている。分子側の `fitToBox` にはこの処理が無い
- `setViewDist` は slab を見ないので、distance を後から下げれば `slab > distance*2` になる。
  ファイルから読んだカメラ (`setCamera`) も切り詰めを通らない
- 描画側 (`GUIView::computeSlabPlanes`) は near を 0.1 で止めるので、この状態でも壊れない

つまり `distance*2` は描画に必須の制約ではなく、slab を書くときだけ掛かる片側の制限である。

PyMOL と ChimeraX はどちらも、クリップ範囲をカメラ距離で切り詰めない。設定値はそのまま
保存し、描画の直前にだけ安全な値へ直す (PyMOL `UpdateFrontBackSafe`、ChimeraX
`_clamp_near_far`)。そのかわり fit のときに、構造がカメラの前に収まる距離を選ぶ
(PyMOL `SceneWindowSphere`、ChimeraX `view_all`)。CueMol は fit で distance を変えないので、
巨大構造では手前側がカメラ位置 (注視点から 200 A) で切れる。

### 1.2 UXP の wheel との操作の差

UXP (`wheelbtn-bindings.xml` + `fakedial-panel.js`) と tritium の `ViewPane` /
`DragNumericField` を読み比べた差。

| 項目 | UXP | tritium (現状) |
|---|---|---|
| Zoom / Slab の向き | `zoomView(-del)` / `slabView(-del)`。右ドラッグ = 減少 | 右ドラッグ = 増加 (逆) |
| Dist / Rot / Tra の向き | `+del` | 同じ |
| 移動量 | 1 px = 1 単位 | `pxPerStep={1}` で同じ |
| 値の計算 | イベントごとに「現在の実値 + delta」 | 「ドラッグ開始値 + 累積」の絶対値を送る |
| 動き始め | 1 px 目から動く | 4 px の遊びの後、その分をまとめて反映 |

### 調査で外したもの

pointer lock 取得時に `movementX` が飛ぶ可能性。macOS + Electron 42.11.16 の単体ページで
計測し (10 回のドラッグ)、Windows + マウスでは実機の操作で確かめた。どちらもドラッグ中に
値が飛ぶ現象は無い。原因ではないので、この plan では扱わない。

## 2. 目的

1. slab を distance で切り詰めない。巨大構造は Fit view で手前と奥が切れずに収まる
2. View pane の表示を常に実値にして、ドラッグ後に値が変わる動きを無くす
3. View pane の Zoom / Slab の向きと動き始めを UXP の wheel に合わせる

## 3. 設計

### A. libcuemol2: 切り詰めを外し、fit で distance を決める

PyMOL / ChimeraX と同じ方式にする。変更は 4 つ。

**A1. `View::setSlabDepth` の上限を外す。** `distance*2` での切り詰めをやめ、上限は
`Camera` の既存の clamp (10000) だけにする。slab を書いても distance は動かない。
`slab > distance*2` のとき、手前の面は描画側の near (0.1) で止まり、奥側とフォグだけが
広がる。手前も広げたいときは Dist を上げる。

**A2. fit で distance を決める。** fit する箱の奥行きが `distance*2` を超えるときだけ、
distance を `奥行き/2` に広げてから slab を書く。fit の経路は 3 つあり、同じ規則を入れる。

- `View::fitToBox` (GUI の Fit view / Focus)
- `DensityMap::fitView` (`src/modules/xtal/DensityMap.cpp`)。既に同じ規則を持つが、
  「今の slab が奥行きより広ければ何もしない」の早期 return が distance の判定より先に
  ある。A1 の後は `slab > distance*2` の状態 (手で slab だけ広げた場合) が起こるので、
  そのままだと distance が広がらない。**distance の判定を早期 return より先に移す**
- console の fit (ChimeraX `view`、PyMOL `zoom` / `orient`。`reset` は `zoom` と同じ
  `fitTo` を通るので、そこを直せば効く)。`fitToBox` を通らず、同じ算術を
  `worker/server/services/view/framing.ts` の `framingOf` で持ち、`set_view` に
  `distance: null` を渡している。ここは **`set_view` に実際に渡す slab** で判定する:
  - `framing.ts` に、書く slab と今の `view.distance` から必要な distance を返す関数を足す
    (`slab > distance*2` なら `slab/2`、それ以外は null)。`framingOf` の戻り値は変えない
  - 呼び出し側は、自分が `set_view` に渡す slab でこの関数を呼び、結果を `distance` に渡す
  - `framing.slab` で判定してはいけない。PyMOL の `zoom` は `framing.diameter + 2 * buffer`、
    `orient` は `framing.diameter` を slab に書く。`orient` は最も薄い軸を視線に向けるので、
    細長い構造 (例: 600 x 150 x 150 A) では `framing.slab` が 400 以下でも、書く slab は
    400 を超える
  - ChimeraX の `view ... clip false` は slab を書かない (`slab: null`) ので、distance も
    null のままにする
  - `framingOf` の戻り値を変えないので、それを `{ center, zoom, slab }` でモックしている
    既存のテスト (`chimerax-console/worker/commands/viewCommands.test.ts`。`set_view` の
    引数に `undefined` が無いことを見ている) はそのまま通る

- 奥行きが 400 A 以下の構造では distance は 200 のまま変わらない。通常の構造の fit は
  今と同じ結果になる
- distance を広げるだけで、縮めはしない (巨大構造の後に小さい構造へ fit しても戻さない)。
  縮めると、利用者が Dist を手で上げた設定を fit が消してしまう
- distance を広げたときの見た目: 平行投影では変わらない。透視投影では中心の見かけの
  大きさは変わらず (`makePersProjMat` は `distance / width` で決まる)、遠近感が弱くなる

**A3. 投影行列の組み立てを 1 か所に寄せる。** `slab > distance*2` の状態を読む側を調べた
結果 (下の表)、near を止めていない箇所が 2 つあった (`hitTestImpl`、`projToScreen`)。
`computeSlabPlanes` から投影行列を組み立てる `static` な関数を `GUIView` に切り出し、
`setUpProjMat` / `projToScreen` / `hitTestImpl` の 3 つで共用する。この状態は現状でも
Dist を下げれば作れるので、既にある不具合の修正でもある。

`static` にするのはテストのためでもある: `hitTestImpl` は `private` で、Scene が無いと
先頭で戻るので、既存の `test_guiview.cpp` の `hitTest*` のテストは投影の計算を通っていない。
切り出した関数と `projToScreen` なら、GL コンテキストも Scene も無しでテストできる。

**A4. カメラの補間で distance も動かす。** `MomentumScroll.hpp` (`MMS_SET_CAMERA`) と
`CamMotion.cpp` (`onTimer` / `onTimerPost`) は center / rotation / zoom / slab だけを書き、
distance は補間も終了時の代入もしない。A2 の後は distance が 200 でないカメラが保存される
ようになるので、distance 200 のカメラからそこへアニメーションで移ると、slab だけが
広がって手前が切れる。両方で distance を線形補間し、終了時に行き先の値を入れる
(`CamMotion` は `m_bIgnoreSlab` でないとき)。始点と終点の distance が同じカメラ
(既存のシーンのほぼ全て) では、値は変わらない。

#### 回帰の範囲

A1、A2、A4 が挙動を変えるのは、次の 3 つの場合だけである。それ以外は今と同じ値になる。

- slab に `distance*2` を超える値を書いたとき (今は切り詰められ、今後はそのまま入る)
- 奥行きが `distance*2` を超える箱に fit したとき (今は slab が切り詰められ、今後は
  distance が広がる)
- distance が違う 2 つのカメラの間をアニメーションで移るとき (今は始点の distance の
  まま、今後は行き先の distance になる)

`slab > distance*2` の状態を読むコードの調査結果:

| 箇所 | near の扱い | 対応 |
|---|---|---|
| `GUIView::computeSlabPlanes` (表示の投影、フォグ) | 0.1 で止める | 不要 |
| `gfx::AoConstants::fromCamera` (AO、深度の復元) | 0.1 で止める | 不要 |
| `OffScreenView` の深度の可視化 | 0.1 で止める | 不要 |
| `UmbreonDisplayContext` (near の clip、断面の蓋) | `clipNear > 0` のときだけ使う | 不要 |
| `GUIView::hitTestImpl` (ピック) | **止めない**。透視投影で near が負になる | A3 で直す |
| `GUIView::projToScreen` (ラベルなどの画面位置) | **止めない** | A3 で直す |
| `LuxRendDisplayContext` (`hither = distance - slab/2`) | 止めない | 実装時に出力を確認し、負なら止める |
| `PovDisplayContext` / `FileDisplayContext` (`clipZ = slab/2`) | 未確認 | 実装時に出力を確認する |
| `MomentumScroll.hpp` / `CamMotion.cpp` (カメラの補間) | slab だけを補間し、distance を書かない | A4 で直す |
| `ImgSceneExporter.cpp` | distance を 200 に固定して書き出す | 今回は触らない (§6) |

進め方: A3 を先に入れる。切り出した関数のテスト (`slab <= distance*2` では今の
`setUpProjMat` と同じ near / far、`slab > distance*2` では near が 0.1) をこの時点で書き、
`projToScreen` が同じ行列を使うことも確かめてから、A1、A2、A4 を入れる。リファクタリング
前に境界を固定するテストなので、目視確認より先に書く。

### B. worker: 相対加算のサービス

`worker/server/services/view/viewXform.ts` に、zoom / slab / distance の delta を受けて
「現在の実値 + delta」を書き、書いた後の実値を返すメソッドを足す (`translateView` と同じ形)。

- 範囲は C++ に任せる。UXP の JS 側にある上限 (zoom 1000、slab 1000) は**持ち込まない**
  (巨大構造で同じ頭打ちを作るため)。下限だけ worker 側で持つ (zoom 0.01、slab / distance 0)
- `worker/shared/calls/view.ts` の `ServiceMap` と `VIEW_KEYS`、`view.service.ts` の登録に
  それぞれ 1 行追加 (3 つの一致を見るテストがあるので、同時に足す)
- 既存の `setViewXform` (絶対値) はテキスト確定と他の呼び出し元のために残す。中の
  「distance を slab より先に書く」順序は、A1 の後は不要になるが害もないので触らない

### C. `useViewXform` と `ViewPane` の配線

- `useViewXform` に相対加算の関数を足し、返ってきた実値を state に反映する
  (`translate` と同じく、ドラッグ終了後に届いた応答は捨てる)
- Zoom / Slab / Dist のフィールドは `TranslationField` と同じ作りにする: ドラッグと矢印は
  1 フレームごとの差分を相対加算に流し、テキスト確定は従来どおり絶対値で書く

これで表示は常に worker の実値になる。10000 の上限や下限に当たったときも、表示はそこで
止まり、逆へ動かせば即座に動く。

### D. form-kit: ドラッグ方向の反転 prop

`DragNumericField` に、本体ドラッグの向きだけを反転する prop を足し、Zoom と Slab に付ける
(Dist は UXP も `+del` なので付けない)。矢印ボタン (`>` = 増加) とテキスト入力は反転しない。

consumer 側で delta の符号を返す方法は取らない: 矢印の押下も同じ `onChange` を通るので、
矢印まで逆向きになる。

### E. 遊びを越えた瞬間の飛びを無くす (kit 全体)

`DragNumericField/useDragValue.ts` で、遊びの 4 px ぶんを値に入れない。

- 遊びを越えるまでは `accumPx` だけを積み、値の累積 (`accumValue`) は積まない
- 越えたイベントでは、**遊びを引いた超過分**
  (`accumPx - sign(accumPx) * DRAG_THRESHOLD_PX`) だけを値の累積に入れる
- 以降は今までどおり、イベントごとの移動量を積む

1 px ずつ動かせば 5 px 目で 1 px ぶんから動き始め、1 回のイベントで大きく動かしても
超過分は失われない。越えた時点で累積を 0 に戻す方法は取らない: そのイベントの移動量が
丸ごと消え、速く引き始めたときに最初のフレームが動かなくなる。

同じ作りの `TimeField/useSegmentDrag.ts` (`accumMs`) にも入れて kit 内の挙動を揃える。

遊び自体は残す (クリックで編集に入る操作との区別に要る)。影響は全ての
`DragNumericField` / `TimeField` に及ぶが、変わるのは「最初の数単位ぶんの飛びが無くなる」
ことだけ。

## 4. 変更ファイル

libcuemol2:

- `src/qsys/View.cpp` (`setSlabDepth`、`fitToBox`)
- `src/qsys/GUIView.hpp` / `GUIView.cpp` (投影行列を組み立てる関数の切り出し、
  `setUpProjMat` / `hitTestImpl` / `projToScreen` からの利用)
- `src/modules/xtal/DensityMap.cpp` (`fitView` の distance の判定を早期 return の前へ)
- `src/qsys/MomentumScroll.hpp`、`src/modules/anim/CamMotion.cpp` (distance の補間)
- `src/modules/rendering/LuxRendDisplayContext.cpp` (確認の結果、必要な場合だけ)
- `src/tests/qsys/test_view.cpp` (`SlabDepthClampedToMaximum` は `distance*2` を前提に
  しているので、新しい契約に書き換える。`SetCameraAnimInterpolatesOverHalfSecond` に
  distance の確認を足す)
- `src/tests/modules/anim/test_cammotion.cpp` (新規) と `src/tests/CMakeLists.txt` の
  `test_anim` への登録。`CamMotion` は `anim` モジュールにあり、`qsys` だけをリンクする
  `test_qsys` (`test_view.cpp`) からは使えない
- `src/tests/qsys/test_guiview.cpp` (切り出した関数と `projToScreen` のテスト)

tritium:

- `tritium/react-gui/src/renderer/h3-kit/form/DragNumericField/` (`types.ts`、`index.tsx`、
  `useDragValue.ts`)
- `tritium/react-gui/src/renderer/h3-kit/form/TimeField/useSegmentDrag.ts`
- `tritium/react-gui/src/renderer/worker/server/services/view/viewXform.ts`
- `tritium/react-gui/src/renderer/worker/server/services/view/view.service.ts` (登録)
- `tritium/react-gui/src/renderer/worker/shared/calls/view.ts` (`ServiceMap` 行、`VIEW_KEYS`)
- `tritium/react-gui/src/renderer/worker/server/services/view/framing.ts` (書く slab から
  distance を返す関数)
- `tritium/react-gui/src/plugins/chimerax-console/worker/commands/miscCommands.ts`、
  `tritium/react-gui/src/plugins/pymol-console/worker/commands/viewCommands.ts`
  (その関数の結果を `set_view` の `distance` に渡す)
- `tritium/react-gui/src/renderer/features/molview/useViewXform.ts`
- `tritium/react-gui/src/renderer/features/molview/ViewPane.tsx`
- `tritium/react-gui/src/plugins/catalog/renderer/CatalogPane*.tsx` (反転 prop の見本を 1 つ)

文書:

- `docs/migration/adr/ADR-0025-view-panel.md` (「Zoom / Slab / Dist は絶対値」を
  「ドラッグは相対、テキストは絶対」に改訂。UXP の上限 1000 を持ち込まない理由も書く)
- `docs/architecture/view-fit.md` に、slab と distance の関係 (A1-A4 の規則と、上の
  調査結果) を書く

## 5. 手順

1. 別ブランチで着手する (PR は 1 本)
2. A3 (テストも) -> A1 -> A2 -> A4 の順に実装し、それぞれ `task build_libcuemol2` ->
   `task run_gtest`
3. B -> C -> D -> E の順に実装
4. `task build_tritium` -> `task run_tritium` で起動確認
5. 目視確認:
   - slab を 400 より上へ引いても、離したときに値が変わらない。Dist は動かない
   - 奥行きが 400 A を超える構造で Fit view すると、Dist が広がり、手前と奥が切れない。
     console の fit (ChimeraX `view`、PyMOL `zoom`) と、密度マップの fit でも同じ
   - slab だけを手で広げた状態 (`slab > distance*2`) から密度マップへ fit しても、Dist が
     広がる
   - 通常の大きさの構造で Fit view しても、Dist は 200 のまま
   - `slab > distance*2` の状態で、ピック (クリック、ホバー) とラベルの位置が合う
   - 3D ビュー上のマウスの slab 操作でも 400 を超えられる
   - 巨大構造を透視投影で fit したときの見た目 (遠近感が弱くなる) が受け入れられるか
   - 同じ状態で POV-Ray と Umbreon の書き出しが壊れない
   - Slab / Zoom を右に引くと減る、Dist は右で増える。矢印とテキスト入力は従来どおり
   - distance 200 のカメラから、巨大構造に fit して保存したカメラへ、タイムラインの
     カメラモーション (`CamMotion`) で移ると、Dist が行き先の値になり手前が切れない。
     Camera pane からの切り替えはアニメーション無し (`loadViewFromCam`) なので、補間の
     経路の確認にはならない
   - View pane 以外の `DragNumericField` (インスペクタの数値行、密度マップなど) と
     タイムラインの `TimeField` でも、動き始めが飛ばない
6. 挙動が確定してからテスト、型チェック、`task lint_tritium_style`

### テスト (最小)

- C++: `setSlabDepth` が `distance*2` を超える値を受け入れ、distance は変わらない
  (既存の `SlabDepthClampedToMaximum` を置き換える)
- C++: `fitToBox` は奥行きが `distance*2` を超える箱で distance を広げ、収まる箱では
  変えない
- C++: 切り出した投影の関数が、`slab > distance*2` の透視投影で near を 0.1 に止め、
  `projToScreen` が同じ行列で画面位置を返す (A3 の時点で書く)
- C++ (`test_anim`): `CamMotion` が distance の違うカメラの間で distance を補間し、
  終了時に行き先の値になる
- C++ (`test_qsys`): `setCameraAnim` (`MomentumScroll`) の distance の補間は、新しいテストを
  足さず、既存の `SetCameraAnimInterpolatesOverHalfSecond` に distance の確認を足す
- worker: 書く slab から distance を返す関数が、`slab > distance*2` のときだけ値を返す
- PyMOL `orient`: `framing.slab` は 400 以下で `framing.diameter` が 400 を超える箱のとき、
  `set_view` に distance が渡る
- kit: 反転 prop で本体ドラッグは逆向き、矢印は増加のまま
- kit: 遊びを越えた直後の値が飛ばず、1 回のイベントで越えたときは超過分だけ動く
- worker: 相対加算が書いた後の実値を返す
- `ViewPane`: Slab の右ドラッグが負の delta として worker に届く
- 追随修正する既存テスト:
  - 遊びを越えた直後の値を見ているもの: `DragNumericField.test.tsx`、
    `timeFieldInteraction.test.tsx`、`TimeField` を 1 回の `moveBy(20)` で動かしている
    `animationPanel.test.tsx` と `genericObjectEditors.test.tsx`
  - `setViewXform` の絶対値を見ているもの: `ViewPane.test.tsx`

## 6. 対象外

- **巨大な値でのドラッグの速さ**。1 px = 1 単位は UXP と同じだが、slab が 2000 の構造では
  遅い。現状は Ctrl / Cmd (粗いステップ) とテキスト入力で補う。3D ビュー上のマウス操作は
  現在値に比例する (`delta/200 * 値`) ので、View pane も比例にする案はあるが、UXP との
  一致を崩すので今回は入れない。A-E の後で使ってみて決める
- **slab を手で広げたときに distance を自動で広げること**。PyMOL / ChimeraX と同じく、
  値は書かれたとおりに持つ。手前が切れるときは Dist を上げるか Fit view を使う
- **既定の distance (200) の変更**。A2 で fit が必要なだけ広げるので、既定値は変えない
- **`ImgSceneExporter.cpp` が distance を 200 に固定していること**。今回の変更より前からの
  挙動で、fit で distance が広がった場面の書き出しに影響するかは別に調べる
- **透視投影で near に余裕を持たせること**。`distance = 奥行き/2` だと near が 0.1 になり、
  深度の精度が落ちる。現状でも slab 400 / distance 200 で同じ状態になるので、今回の
  変更で悪化はしない
- Shift / Ctrl の修飾キー (UXP に無い追加機能。残す)
- Rotation / Translation の挙動
