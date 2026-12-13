# View pane のドラッグ操作を UXP fakedial に合わせる

- 作成: 2026-12-13
- 状態: 未着手
- 関連: [ADR-0025](../migration/adr/ADR-0025-view-panel.md) (View pane の移植判断。実装時に改訂する)

## 1. 背景

「slab を横ドラッグで変えようとすると、一度大きい値になることが多い。CueMol2 の
ホイール表示のときと操作性が違う」という報告があった。UXP の wheel
(`uxp_gui/cuemol2/base/content/wheelbtn-bindings.xml` + `fakedial-panel.js`) と tritium の
`ViewPane` / `DragNumericField` を読み比べた結果、次の差が確定した。

| 項目 | UXP | tritium (現状) |
|---|---|---|
| Zoom / Slab の向き | `zoomView(-del)` / `slabView(-del)`。右ドラッグ = 減少 | 右ドラッグ = 増加 (逆) |
| Dist / Rot / Tra の向き | `+del` | 同じ |
| 移動量 | 1 px = 1 単位 | `pxPerStep={1}` で同じ |
| 値の計算 | イベントごとに「現在の実値 + delta」 | 「ドラッグ開始値 + 累積」の絶対値を送る |
| 上限 | 実値基準なので C++ の clamp に即追従。JS 側でも zoom 0.01-1000、slab 0-1000 | UI 側は `min` のみ。上限超過分が累積に残る |
| 動き始め | 1 px 目から動く | 4 px の遊びの後、その分をまとめて反映 |

上限の例: `View::setSlabDepth` は slab を `0.1 .. distance*2` に clamp する (既定の distance
200 なら 400)。tritium はドラッグ中 refetch を止めているので、表示だけが 400 を超えて
増え続け、戻すときも同じ距離を引き戻すまで実値が動かない。

### 調査で外したもの

pointer lock 取得時に `movementX` が飛ぶ可能性を、macOS + Electron 42.11.16 の単体ページで
計測した (10 回のドラッグ)。lock 取得直後の値は直前のイベントとなだらかにつながり、
40 px を超えた値はすべて速く動かしたときの連続した山の一部で、左右の位置による偏りも
なかった。macOS では原因ではない。**Windows + マウスは未確認** (この plan の対象外、§6)。

## 2. 目的

View pane の Zoom / Slab / Dist のドラッグを、UXP の wheel と同じ向き・量・上限の挙動に
する。Rotation / Translation は既に一致しているので変えない (§3 D の影響だけ受ける)。

## 3. 設計

### A. form-kit: ドラッグ方向の反転 prop

`DragNumericField` に、本体ドラッグの向きだけを反転する prop を足す。矢印ボタン
(`>` = 増加) とテキスト入力は反転しない。

consumer 側で delta の符号を返す方法は取らない: 矢印の押下も同じ `onChange` を通るので、
矢印まで逆向きになる。

### B. worker: 相対加算のサービス

`worker/server/services/view/viewXform.ts` に、zoom / slab / distance の delta を受けて
「現在の実値 + delta」を書き、clamp 後の実値を返すメソッドを足す (`translateView` と同じ形)。

- 範囲は UXP に合わせる: zoom 0.01-1000、slab 0-1000 (さらに C++ が `distance*2` で clamp)、
  distance 0 以上
- `worker/shared/calls/` の `ServiceMap` に 1 行追加
- 既存の `setViewXform` (絶対値) はテキスト確定と他の呼び出し元のために残す

### C. `useViewXform` と `ViewPane` の配線

- `useViewXform` に相対加算の関数を足し、返ってきた実値を state に反映する
  (`translate` と同じく、ドラッグ終了後に届いた応答は捨てる)
- Zoom / Slab / Dist のフィールドは `TranslationField` と同じ作りにする: ドラッグと矢印は
  1 フレームごとの差分を相対加算に流し、テキスト確定は従来どおり絶対値で書く
- Zoom と Slab に A の反転を付ける。Dist は付けない (UXP も `+del`)

これで表示は常に worker の実値になり、上限に張り付いた状態から逆へ動かせば即座に動く。

### D. 遊びを越えた瞬間の飛びを無くす (kit 全体)

`DragNumericField/useDragValue.ts` で、4 px の遊びを越えた時点の累積値を 0 に戻す。値は
越えた位置から滑らかに動き始める。同じ作りの `TimeField/useSegmentDrag.ts` にも入れて
kit 内の挙動を揃える。

遊び自体は残す (クリックで編集に入る操作との区別に要る)。影響は全ての
`DragNumericField` / `TimeField` に及ぶが、変わるのは「最初の数単位ぶんの飛びが無くなる」
ことだけ。

## 4. 変更ファイル

- `tritium/react-gui/src/renderer/h3-kit/form/DragNumericField/` (`types.ts`、`index.tsx`、
  `useDragValue.ts`)
- `tritium/react-gui/src/renderer/h3-kit/form/TimeField/useSegmentDrag.ts`
- `tritium/react-gui/src/renderer/worker/server/services/view/viewXform.ts`
- `tritium/react-gui/src/renderer/worker/shared/calls/` (`ServiceMap` 行)
- `tritium/react-gui/src/renderer/features/molview/useViewXform.ts`
- `tritium/react-gui/src/renderer/features/molview/ViewPane.tsx`
- `tritium/react-gui/src/plugins/catalog/renderer/CatalogPane*.tsx` (反転 prop の見本を 1 つ)
- `docs/migration/adr/ADR-0025-view-panel.md` (「Zoom / Slab / Dist は絶対値」を
  「ドラッグは相対、テキストは絶対」に改訂)

## 5. 手順

1. 別ブランチで着手する (PR は 1 本)
2. A -> B -> C -> D の順に実装
3. `task build_tritium` -> `task run_tritium` で起動確認
4. 目視確認:
   - Slab / Zoom を右に引くと減る、Dist は右で増える
   - 上限に張り付いた状態から逆に引くと即座に動く。速く振っても溜まらない
   - 矢印とテキスト入力は従来どおり
   - View pane 以外の `DragNumericField` (インスペクタの数値行、密度マップなど) と
     タイムラインの `TimeField` でも、動き始めが飛ばない
5. 挙動が確定してからテスト、型チェック、`task lint_tritium_style`

### テスト (最小)

- kit: 反転 prop で本体ドラッグは逆向き、矢印は増加のまま
- kit: 遊びを越えた直後の値が飛ばない
- worker: 相対加算が clamp 後の実値を返す
- `ViewPane`: Slab の右ドラッグが負の delta として worker に届く
- 越えた直後の値や `setSlab` / `setZoom` の絶対値を前提にした既存テスト
  (`DragNumericField.test.tsx`、`timeFieldInteraction.test.tsx` など) は追随修正

## 6. 対象外

- Windows + マウスでの `movementX` スパイクの確認。必要になったら、mousedown -> 4 px 超で
  `requestPointerLock()` -> `movementX` を全イベント記録する単体ページを Windows の
  Chrome / Edge で開き、lock 取得直後に孤立した大きな値が出るかを見る。出た場合は
  lock 取得直後のイベントを捨てるか、1 イベントあたりの `movementX` に上限を設ける
- Shift / Ctrl の修飾キー (UXP に無い追加機能。残す)
- Rotation / Translation の挙動
