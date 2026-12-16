# view change の animation (slerp)

GUI でよく使う view の操作は、view をいきなり切り替えずに、現在の view から目標の view へ
滑らかに移す。回転は slerp、center / zoom / slab / camera distance は線形補間で、ease-in-out 付き。
animation は AnimMgr の再生と同じく非同期に進み、操作の呼び出しはすぐ返る。

## 対象

animate するのは GUI からの次の操作だけ。

| 操作 | service | GUI の呼び出し元 |
|---|---|---|
| Camera pane での camera の適用 | `services/camera/cameraOps.ts` の `applyCameraToView` | `features/camera/cameraOps.ts` |
| camera file の読み込みに伴う適用 | `services/camera/cameraFile.ts` の `loadCameraFromFile` | 同上 |
| scene tree の Focus | `services/sceneTree/sceneOps.ts` の `focusOnNodes` / `focusOnNode` | `hooks/sceneTree/useSceneTreeNodeOps.ts` |
| Selection pane の Center | `services/select/focusMolSelection.ts` の `focusMolSelection` | `features/selection/SelectionPane.tsx` |
| 構造ツリーの Center / Zoom | `services/select/applyMolSelString.ts` の `selectAndFocusMol` | `features/selection/MolStructPane.tsx` |
| 3D view の右クリックの center 移動 | `services/navi/naviCtxtMenu.ts` の `naviCenterAt` / `naviCenterAtSymm` | `features/molview/useNaviContextMenu.ts` |
| Sequence panel の残基への center 移動 | `plugins/sequence/worker/seqPanelOps.ts` の `centerOnResidue` | `plugins/sequence/renderer/SequencePanel.tsx` |

(場所は `tritium/react-gui/src/renderer/` 以下。sequence だけ `src/plugins/` 以下)

animate は **opt-in**。上の service の args に `animate?: boolean` (既定 false) があり、GUI の呼び出しだけが
`true` を渡す。op catalog / console の各 dialect / agent / MCP は同じ service を関数として直接呼ぶが
`animate` を渡さないので即時のまま。読み込みや renderer 作成に伴う自動 fit (`focusAllViewsOnNode`)、
map の自動 fit、scene の読み込み、`ViewPane` の dial と数値 drag も即時。

## 長さの設定

`ViewInputConfig` の `view_anim_msec` (real、既定 500)。**0 以下で animation なし**。全 view 共通の
app 設定で、scene には保存しない。Settings > Mouse & Navigation の「View Transition Length」で変え、
`tbrad` / `hitprec` と同じく user style set の `UserViewConf.view_anim_msec` に保存されて次の起動でも残る
(`services/view/viewInputParams.ts`)。`View::setViewCenterAnim` もこの長さを使う。

## libcuemol2 (`src/qsys/View.cpp`、`MomentumScroll.hpp`)

### 補間

`View::setCameraAnim(cam, true)` が `MomentumScroll` の `MMS_SET_CAMERA` を起動し、
`EventManager::setTimerMilliSec(this, view_anim_msec)` で timer を登録してすぐ返る。worker の rAF loop が
毎 frame `performIdleTasks()` で timer を回し (`worker/server/gfx/ViewLoopController.ts`)、`View::onTimer` が
1 step 進む。各 step は `View::setCameraAnimStep` が 5 項目を直接書き込む。最終 step は slerp の結果ではなく
目標の値そのもの (slerp は符号の反転した quaternion で終わりうる)。

- 補間しない属性 (perspective / centerMark / stereoMode / stereoDist) は開始時に setter 経由で切り替える。
  native menu の check は `viewPropChanged` の `perspective` / `centerMark` を見ている。name と `ui_order` も合わせる
- 補間する 5 項目に差が無ければ timer を起動しない (同じ camera の再適用で空の補間を走らせない)
- 長さが 0 以下、または `bAnim == false` なら即時に切り替える (`setCamera` と同じ)
- 新しい `setCameraAnim` / `setCamera` は、進行中の補間を cancel してから始める

### event

補間の途中の frame は **drag 種別** (`VWE_PROPCHG_DRG`) の `"center"` と `"setCamera"` だけを出す。
確定値で動く購読者は、補間の終了処理が出す非 drag の event を 1 回だけ受け取る。

終了処理 (`View::endCameraAnim`) を呼ぶのは 3 箇所:

1. timer の満了 (`onTimer` の `bLast`。最終 step を適用してから)
2. `finishCameraAnim()` (目標の値を適用してから)
3. mouse down / drag start / wheel / gesture (`fireInDevEvent` -> `cancelMomentumScroll`。その時点の値のまま)

中身は `MomentumScroll::cancel()` + `removeTimer(this)`、`m_bCenterSettlePending` と `m_bCenterChanged` を落とし、
center が開始時から動いていれば非 drag の `"center"`、続けて `"setCamera"` を出す。setter を通さずに直接
fire する (setter は同値判定で、終盤にもう目標の近くにいる値を黙って捨てるため)。この組み合わせで、
`MapRenderer` の full mode (`"zoom"` または `"setCamera"`)、box mode と `SymmRenderer` (`"center"`)、
`InspectorProvider` (任意の `viewPropChanged`) のどれも完了時に追従する。

以前は満了しても `MomentumScroll` が active のまま `m_destCam` を持ち続け、後の `finishCameraAnim` が
古い目標へ巻き戻す状態だった。終了処理で必ず解除する。

### 公開 API (`View.qif`)

| API | 用途 |
|---|---|
| `setCameraAnim(cam, bAnim)` | 上の補間の開始 |
| `finishCameraAnim()` | 進行中の補間を目標まで進めて終える (以下 **settle**)。補間が無ければ何もしない |
| `isCameraAnimActive()` | 補間中か |
| `setViewEventsMuted(b)` | view event を一時的に止める (worker の helper の準備用) |

`Scene::saveViewToCam` は camera を読む前に `finishCameraAnim()` を呼ぶ。`__current` への保存
(`syncCurrentCam`: scene の保存、画像 / POV の出力、`capture_view` / `export_image`、view の追加、
`Save Current View`) と名前付き camera の保存は、補間の途中でも目標値で保存される。

## worker (`services/view/viewAnim.ts`)

### `withViewAnim(ctx, view, animate, fn)`

`fn` は今までどおりの即時の計算で、view を目標へ動かす。helper はその結果を animation に置き換える:

1. 表示中の camera (`shown`) を取る
2. view event を止める
3. 進行中の補間を settle し、`fn` を実行し、目標の camera (`target`) を取る
4. view を `shown` に戻し (`fn` が throw しても `finally` で戻す)、event を再開する
5. `setCameraAnim(target, true)`

- 描画は rAF でしか走らないので、同期 call の中の移動と restore は画面に出ない
- **準備の間は view event を止める**。止めないと `fn` の中の `fitToBox` / `setViewCenter` が目標値の
  `"center"` を出し、map の box mode と symmetry が補間の開始前に目標の位置で mesh を作り直す。
  止めている間の event は、開始時の非補間属性の反映と終了処理が出し直す
- `fn` には view を読んで計測するところから書き込むところまでを入れる (focus は bbox の計測から
  `fitToBox` まで)。計測は view の軸で行うので、回転の補間中に focus しても計測と fit が同じ向きになる
- animate しないとき (`animate` が偽、長さが 0 以下、その scene の AnimMgr が再生中) は settle してから
  `fn` を呼ぶだけで、event も今までどおり出る。長さ 0 を C++ 側の即時への fallback に任せないのは、
  event を止める経路に入ると `fn` の `"center"` が出なくなるため
- **入れ子にしない**。内側の `finally` が view を戻すので、外側の取る目標が移動前の値になる。他の
  service に委譲する service は自分では包まず `animate` を渡す (`focusOnNodes` は node が 1 つなら
  `focusOnNode` に委譲、`selectAndFocusMol` は `focusMolSelection` に委譲)

### settle (`settleViewAnim`)

source of truth は animation の目標 camera。補間中に view を読み書きする処理は先に settle する。

| 場所 | 理由 |
|---|---|
| `services/view/viewXform.ts` の `setViewXform` / `nudgeViewXform` / `rotateView` / `translateView` | 即時の書き込みが次の frame の補間に上書きされないように (`ViewPane` の dial / 数値 drag、op の `set_view` / `rotate_view` / `pan_view`) |
| `catalog/ops/viewOps.ts` の `orient_view` | service を通らず `orientView` を直接呼び、view の軸を読む |
| `services/anim/transport.ts` の `play` / `goTime` | 補間の timer と AnimMgr の再生がどちらも camera を動かすため (console の motion もここを通る) |
| C++ `Scene::saveViewToCam` | camera の保存 (上記) |

**`getViewXform` では settle しない**。`ViewPane` が `SEM_VIEW` event の debounce で呼ぶので、入れると
すべての animation が開始直後に打ち切られる。`ViewPane` と inspector は補間中の値をそのまま表示する。

## テスト

- gtest (`src/tests/qsys/test_view.cpp` の `ViewCameraAnimTest`): 満了時に確定の event が 1 回だけ出て
  補間が解除されること (後の settle で巻き戻らない)、開始直後の settle で目標に移り非補間属性と確定の
  event が出ること
- Vitest (`services/view/viewAnim.test.ts`): helper の呼び出し順の契約と、animate しない呼び出しが
  補間を始めないこと。GUI の呼び出しが `animate: true` を渡すことは各 pane のテストの payload で見ている

## スコープ外 (後日の候補)

- **console (native / PyMOL / ChimeraX dialect) からの view 操作の animation**。やるときは op の層で
  `animate` を渡すだけでは足りない: 1 つのコマンドが op を 2 回呼ぶ多段の計算 (PyMOL の `orient` /
  `reset`、ChimeraX の `view`) をコマンド全体で 1 回の補間にまとめる仕組み (helper の入れ子)、console の
  camera の読み出し (`readCamera` / `readCam` / `framingOf`) の settle、script / batch 実行時に止めるかの判断が要る
