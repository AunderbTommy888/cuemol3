/**
 * @file features/inspector/schema/shared/clipCap.ts
 * @description The clip cap rows of the common "Basic settings" page: how a
 * renderer paints the cap that closes its cut where the slab front plane
 * cuts it (docs/architecture/slab-surface-cap.md, slab-atom-cap.md,
 * slab-tube-cap.md).
 *
 * Whether caps are drawn at all is the scene's switch (View pane, "Slab
 * caps"); these rows only say how. The renderers that cap carry the
 * properties themselves (there is no `clip_cap_mode` on the C++ `Renderer`
 * base), so a renderer that does not cap simply has no rows. The three kinds
 * differ only in what their `clip_cap_mode` enumdef offers:
 *
 *   - surfaces (`isosurf`, `dsurface`, `molsurf`): solid / surface / off, and
 *     a colour grid (`clip_cap_grid`) for the surface mode;
 *   - spheres / sticks (`cpk`, `ballstick`, `tracestick`): surface (the atom
 *     colours, their default) / solid / off, no grid;
 *   - tube-like renderers (`tube`, `ribbon`, `cartoon`, `nucl`): solid / off.
 *
 * The enum row drops the options a renderer's enumdef lacks and the grid row
 * drops itself where `clip_cap_grid` is absent, so only the sphere / stick
 * order and naming need a row of their own. The colour is edited in the solid
 * mode only, the grid in the surface mode only. While left at its default, a
 * surface's cap colour reads back as the surface colour, which is what is
 * painted.
 */

import { eq, not, typeIs } from '@renderer/features/inspector/schema/predicates'
import type { PropRowDef } from '@renderer/features/inspector/schema/types'

/** Renderers that paint the atom colours in the `surface` mode. */
const ATOM_CAP_TYPES = ['cpk', 'ballstick', 'tracestick']

const isAtomCap = typeIs(...ATOM_CAP_TYPES)

/**
 * The clip cap rows, in one group. `anisou` inherits both properties from
 * `BallStickRenderer` but draws its ellipsoids itself and never caps them,
 * so the whole group is gated off by type there (a gate per row would let
 * `Clip cap color` through once its mode reads `solid`).
 */
export const CLIP_CAP_ROWS: PropRowDef = {
  kind: 'group',
  visibleWhen: not(typeIs('anisou')),
  rows: [
    {
      kind: 'mappedEnum',
      key: 'clip_cap_mode',
      label: 'Clip cap',
      labels: { solid: 'Solid color', surface: 'Same as surface', off: 'Off' },
      options: ['solid', 'surface', 'off'],
      visibleWhen: not(isAtomCap),
    },
    {
      kind: 'mappedEnum',
      key: 'clip_cap_mode',
      label: 'Clip cap',
      labels: { surface: 'Atom colors', solid: 'Solid color', off: 'Off' },
      options: ['surface', 'solid', 'off'],
      visibleWhen: isAtomCap,
    },
    {
      kind: 'color',
      key: 'clip_cap_color',
      label: 'Clip cap color',
      visibleWhen: eq('clip_cap_mode', 'solid'),
    },
    {
      kind: 'numInput',
      key: 'clip_cap_grid',
      label: 'Clip cap grid',
      // The setter refuses less than 0.1 A.
      min: 0.1,
      max: 10,
      step: 0.1,
      unit: 'Å',
      visibleWhen: eq('clip_cap_mode', 'surface'),
    },
  ],
}
