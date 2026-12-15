# viewport のツール (Tool palette)

3D viewport のマウス操作のモード (navigate / 選択 / 測定 / 結合の編集) の切り替え方。

## action と tool を分ける

- **状態を持たない action** (Open / Save / Undo など) は上の toolbar (`shell/Toolbar.tsx`) に置く。押せば 1 回
  実行して終わる。UXP の ribbon から移した経緯は
  [ADR-0013](../migration/adr/ADR-0013-toolbar-ribbon-port.md)。
- **状態を持つ tool** (モード) は viewport の左端に浮かぶ縦長の palette (`features/molview/ViewportToolPalette.tsx`)
  に置く。選んだ tool は別の tool を選ぶまで続き、viewport のクリック・ドラッグの意味を変える。palette は
  molview タブが前面にあるときだけ出る (`shell/ContentPane.tsx`)。
- palette の上端の cap で palette を cap だけに畳める。View > Tool palette (`CmdOrCtrl+Shift+P`) も同じフラグを
  切り替え、フラグは layout と一緒に保存される。

## tool の定義

tool は `data/viewportTools.ts` の `TOOLS` 表だけで定義する (`ToolId` を足すのもここ)。palette は `category`
(`navigate` / `select` / `measure` / `edit`) ごとに区切って並べる。

| tool | key | category |
|---|---|---|
| Navigate | N | navigate |
| Rect Select | B | select |
| Lasso | L | select |
| Distance | D | measure |
| Angle | A | measure |
| Torsion | T | measure |
| Add Bond | E | edit |

測定 ([ADR-0023](../migration/adr/ADR-0023-measure-tool.md)) と結合の追加
([ADR-0024](../migration/adr/ADR-0024-bond-editor.md)) は、palette のボタンから開く popover に option を持つ。

## 今の tool は 1 か所だけが持つ

今の tool は `contexts/ActiveToolContext.tsx` の `ActiveToolProvider` (中身は `features/molview/useActiveTool.ts`)
だけが持つ。palette、status bar (`shell/StatusBar.tsx`、"Navigate (N)" のように tool 名と key を出す)、viewport
のクリック処理 (`useNaviClickHandler` / `useMeasureClickHandler` / `useBondEditClickHandler` /
`RectSelectOverlay`) は同じ値を読むだけで、自分では持たない。context は id / 定義 / setter の 3 つに分けてあり、
読み手は使うものだけ購読する。

## 1 文字の shortcut

`useActiveTool` が window に keydown listener を置き、修飾なしの 1 文字が tool の key に一致すれば (大文字小文字は
区別しない) その tool に切り替える。次のときは発火しない:

- input / textarea / select、または contentEditable に focus があるとき (console などに文字を打てるように)
- ctrl / meta / alt のどれかが押されているとき (menu の accelerator や OS のショートカットとぶつけないため)
