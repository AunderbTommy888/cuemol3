# headless 環境で console を使う (`tritium_cli --headless`)

Status: **未実装 (調査済み、着手前)**。2026-12-11 にコードを読んで作った計画で、動かして確かめた
ものは無い。「未確認の点」を最初の spike で確かめてから先へ進む。

ディスプレイも GPU も無い計算ノード (HPC) で、GUI の console と同じコマンド (native / PyMOL /
ChimeraX dialect) を使えるようにする。Electron を使わず、worker の service 群を Node で直接動かす
「headless host」を作る。

関連: [local API server と `tritium_cli`](../architecture/local-api-server.md) §5、
[op catalog と console](../architecture/op-catalog.md)、
[cuetty の Linux 持ち運び版](../architecture/cuetty-linux-portable.md) (配り方の前例)、
[X11 sysdep](../architecture/x11-sysdep-build.md) (Linux の libcuemol2 が GL sysdep なしで tritium を支える理由)。

## 1. 今の構造と、headless で動かない理由

- `tritium_cli` は HTTP の thin client。実行は main (`main/localApi/`) -> renderer (console plugin の
  Root、`useConsoleEndpoint`) -> Web Worker (`plugin.console.runCommand`) と中継される。window が
  無いと endpoint が開かない。
- コマンドの実体 (console の runtime、dialect、op catalog) は worker 側にあり、Node の `fs` / `path` を
  直接使う。ブラウザ専用 API に触るのは描画系 (`gfx_manager.ts`、`gfx/`、`textRender.ts`) にほぼ限られる。
- view は GL なしで作れる: `createNewSceneAndView` に `bindView: false` がある。`tritium/core` の Jest も
  Node 上で view を作っている。
- window への依存は薄い: `plugins/console/renderer/runSubmission.ts` は依存 (`cm`、`ensureActiveScene`、
  `tabs`、`openScene`) を引数で受け取り、window に直接触るのは `quit` の `window.electronAPI` 1 か所。

## 2. 方式

| 方式 | 内容 | 判断 |
|---|---|---|
| A. Electron を仮想ディスプレイで動かす (`xvfb-run` など) | コード変更ほぼなし。GL キャプチャも動く見込み | 採らない。計算ノードに Xvfb と GTK / NSS 等の共有ライブラリが要る。deb は root が要り、AppImage は CLI 非対応。未検証 |
| **B. Node の headless host** | Electron なしで worker の service 群を Node で動かす | **採る**。cuetty の持ち運び版と同じ配り方ができる。GL 依存の機能は使えない |
| C. cuetty (C++) に console を載せる | | 採らない。console は TS 実装なので作り直しになる |

## 3. 設計

### 3.1 プロセスモデル: 1 プロセス完結

- `tritium_cli --headless` (名前は仮) が、同じプロセス内で engine を起動して実行する。`-c`、script
  ファイル、stdin、対話は今の CLI と同じ引数にする。
- daemon + HTTP にはしない。接続情報ファイル `~/.cuemol/local-api.json` は NFS の `$HOME` で全ノード
  共有になり、ジョブ同士が衝突する。token・port・編集ロックも要らなくなる。
- 状態はプロセス終了で消える。結果は `save_scene` / `render` / `write` で残す。

### 3.2 CLI の送り先を差し替える (server-client にしない)

今の `tritium_cli` は HTTP の client として書かれている: `ensureApp` で app を起動して待ち、
`post('/console/info' | '/console/run' | '/console/complete' | '/console/lock')` と `quitApp` で話す
(`cli/src/connection.ts`。呼ぶのは `tritium_cli.ts` と `runs.ts`)。headless ではこの送り先を、
プロセス内の host の直接呼び出しに替える。HTTP server も socket も立てない。

- CLI が話す相手を 1 つの interface にまとめる: `info()` / `run()` / `complete()` / `quit()` と、
  実行中の中断。実装は 2 つ: 今の HTTP (`connection.ts` の `post`) と、headless host の直接呼び出し。
  wire の型 (console-kit の `/console/*` の body と応答) は interface の引数と戻り値にそのまま使う。
- 使い回すもの: 引数の解釈 (`args.ts`)、ファイル引数の振り分け (`inputs.ts`)、dialect の表の扱い
  (`dialects.ts`)、対話 (readline、履歴、補完のメニュー、spinner)、出力の整形 (`markdownAnsi.ts`)。
- headless では要らないもの: app の探索と起動 (`appLocator.ts`、`ensureApp`)、接続情報ファイル、
  token、`CONSOLE_PROTOCOL` の版の照合 (client と engine が同じ bundle)、編集ロック (`runs.ts` の
  `sendRuns` は lock 無しの経路を通す。client が自分 1 つなので排他が要らない)。
- Ctrl-C は、HTTP の切断の代わりに host の `cancelRun` を直接呼ぶ。
- `tritium_cli.ts` (908 行) が `post` を直接呼んでいる箇所を interface 越しに直すのが、CLI 側の
  変更の中心になる。npm 版の bundle (`dist/tritium_cli.mjs`) に headless host と addon を入れるかは
  §3.6 の配布で決める (入れないなら、headless は別の entry にして CLI の部品を共有する)。

### 3.3 headless worker host

- `WorkerService` を、`self.postMessage` の代わりに Node 側の callback を渡して生成し、
  `registerAllServices` を通す。`GfxManager` は作らず、`bindCanvas` は呼ばない。
- worker からの push (event、log、progress) は callback に届くので、log と progress を stderr に出す。
- `performIdleTasks()` は今 rAF ループ (`gfx/ViewLoopController.ts`) が回している。Node では timer で回す
  (アニメーション、非同期タスク)。
- service の登録は `import.meta.glob` (vite 専用、`services/index.ts`) なので、headless 用の bundle は
  vite の Node 向け build で作るか、登録の一覧を生成する。今の CLI の esbuild bundle
  (`cli/scripts/build.mjs`) にはそのまま載らない。

### 3.4 window の代役 (Node 実装)

- scene タブに当たる一覧とアクティブ scene の管理 (`list_scenes` / `create_scene` / `switch_scene` /
  `close_scene`)。plugin API の `SceneTabs` と同じ形にする。
- `ensureActiveScene` (scene が無ければ `bindView: false` で作る)、`.qsc` を開く経路 (`loadScene`)、
  `WINDOW_REQUEST_CHANNEL` の応答 (`catalog/windowHost.ts`)、`quit` (プロセス終了。保存確認は出さない)。
- `runSubmission.ts` と `sceneRequest.ts` は GUI と共有する。worker の呼び出しと `quit` を注入できる形に
  切り出し、renderer の型 (`@renderer/plugin-host/api`) に依らない場所へ移す。
- dialect の一覧は今 renderer の plugin manifest (`contributes.extensions['console.dialect']`) から来る。
  headless では全 dialect 有効の静的な一覧にする (worker は登録された dialect を全部持っている)。
- 起動 script (`~/.cuemol/` の dotfile、[user-dotfiles.md](../architecture/user-dotfiles.md)) を GUI と
  同じに読むかは実装時に決める。

### 3.5 GL に依存する機能

- `export_image` / `capture_view` / picking 系は「headless では使えない。`render` を使う」と明示の
  エラーにする。黙って空の画像を書かない。
- view のサイズは canvas が無いので、`--size 1280x720` のような仮想サイズを view に与える
  (zoom / fit の縦横比に効く)。
- label は `textRender.ts` が OffscreenCanvas 2D で描くので当面対象外 (cuetty と同じ制限)。

### 3.6 配布

- manylinux_2_28 で node binding 付きの libcuemol2 をビルドする (今の持ち運び版は
  `CUEMOL2_CLI_ONLY=ON` で binding を作らない)。
- `cuemol_internal.node` + JS bundle + Node 本体を tarball にし、cuetty と同じく展開するだけで動く
  形にする。cuetty の tarball に同梱するか別にするかは packaging の段階で決める。

## 4. 進め方

1. **spike**: Node 単体で `WorkerService` 起動 -> `load` -> `save_scene` -> `render` が通るかを確かめる
   (下の未確認の点を潰す)。だめな所が大きければ、この計画を書き直す。
2. host と window の代役を実装し、`-c` と script を通す。
3. 対話 (readline) と Tab 補完を載せる。バッチ用途だけなら後回しにできる。
4. Linux の packaging と CI (cuetty の `cuetty_portable_check` と同じ形: 素の rockylinux:8 と
   ubuntu:22.04 で展開して script を流す)。
5. 同じ host に stdio の MCP を載せる (`tritium_cli mcp` の headless 版)。

## 5. 未確認の点

- **umbreon の `render_image` が Node で完走するか**。`UmbreonBackend` は in-process の経路
  (`beginInProcess`) を持つが、render window (`render.html`) や main への依存が残っていないかは
  読めていない。最大の不確定要素。
- **addon が素の Node で動くか**。node-addon-api ベースで見込みは高い。`EcTimerImpl` が
  `uv_default_loop()` を直接使うので、host は main thread で動かす (worker_threads に入れない)。
- **view を bind しないまま動かない op がどれだけあるか**。カメラ系 (`zoom` / `turn` / `fit_slab`) と、
  `__current` カメラの同期 (`syncCurrentCam`) を確かめる。
- worker の service のうち、起動時に browser の global を前提にするものが無いか (grep では描画系だけ
  だったが、module の評価時に触るものは動かさないと分からない)。

## 6. 決めること

- 用途はバッチ (script を流して保存・レンダリング) が主か、計算ノード上での対話も要るか。
- GL キャプチャ (`export_image`) が headless でも要るか。要るなら方式 A の併用か別の実装を検討する。
- テスト: 最小集合にする。候補は「headless host で 1 submission が GUI と同じ `entries` を返す」
  「GL 依存の op が明示のエラーを返す」「scene コマンドで submission が分かれても残りが新しい scene に入る」。
