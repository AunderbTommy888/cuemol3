# tube 系 renderer の GPU mesh 化 (残り)

tube / ribbon / cartoon / nucl は `TubeMeshBuilder` + `TubeGpuSupport` で display list を経由せずに
`TrigGpuPrim` を直接構築し、座標 (`atomsMoved`) と色 (coloring の変更) の変化を VBO の
in-place 書き換えで反映するようになった。仕様は `../architecture/tube-gpu-mesh.md`。

ここには未実装の項目だけを置く。

## 1. 再生中だけ詳細度を落とす (4d、方針判断が要る)

trajectory / morph の再生中だけ断面と軸方向の分割を粗くし、止まったら元の細かさで作り直す。頂点数そのものが減るが
見た目が変わるので、入れるかどうかは方針として決める。

## 2. 1 本のバッファに収まらない mesh を描く

今は上限 (`getMaxBufferBytes`) を超える mesh は描かない (`../architecture/tube-gpu-mesh.md`「1 本のバッファに収まらない mesh」)。
描けるようにする案:

- chunk (segment) の境目で複数の `TrigGpuPrim` に分ける。chunk の並列更新は chunk の始めで輪の参照を切って
  (`startChunkUpdate` の `resetRing()`) 結果が build と一致するので、ring band は chunk をまたいで前の輪を参照していない
  と見ている (確かめる必要あり)。更新は、インラインの書き込みの範囲判定 (`m_nVertCur < m_nVerts`) を primitive の境目までに
  して、境目で次の primitive に切り替える。
- 上限を超えたときに detail level (断面と spline の分割数) を下げて作り直す (1 の再生中の粗い mesh と同じ仕組みで作れる)。

## 3. 将来案

- 残基ごとの色 texture: [261017-tube-color-texture-plan.md](261017-tube-color-texture-plan.md)
- GPU raycast (impostor): [261017-tube-raycast-memo-plan.md](261017-tube-raycast-memo-plan.md)
