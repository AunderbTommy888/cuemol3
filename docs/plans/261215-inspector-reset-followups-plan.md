# inspector の reset UI の残り

Status: **未実装 / 必要になったら**。

inspector の reset UI のうち、最初の依頼 (2026-06) にあって作っていないもの。今あるのは、
変更済みの印 (`is-modified`、`PropertyField.tsx` / `_form-kit.css`)、property ごとの reset、
全体の reset (`InspectorResetAllButton`) で、いずれも undo に積まれる
(`docs/migration/mapping/overlay.md` の `overlay.propeditor-generic`、ADR-0015)。

## 残りの項目

1. **変更済みだけを表示する切り替え**: inspector 上部に、default から変わった property だけを出す
   toggle を置く (VS Code の `@modified` に当たる)。判定は今の変更済みの印と同じものを使う。
2. **section ごとの reset**: 折りたたみの見出し (`AccordionSection.tsx`) に hover で reset を出し、
   その section の property だけを default に戻す。全体の reset と同じ `resetMany` に、その section の
   変更済みの key を渡す形にする。
3. **default の値の表示**: property の reset を hover したとき、ラベルの横に戻す先の値を出す
   (例: `Opacity · default: 1.00`)。戻す前に何になるか分かるようにするため。

どれも見た目の追加で、契約は今の reset (`resetMany` と undo の 1 txn) のまま。
