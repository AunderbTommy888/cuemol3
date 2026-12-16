/**
 * @file renderer/worker/server/services/view/viewAnim.ts
 * @description Animated view transitions for GUI view operations (camera
 * apply, focus, center). The existing synchronous computation runs unchanged
 * and moves the view to its target; the view is then put back where it was on
 * screen and C++ `View.setCameraAnim` interpolates to the target on the
 * EventManager timer (pumped each frame by the render loop, like AnimMgr
 * playback).
 *
 * Animation is opt-in per call (`animate`), so op catalog / console callers of
 * the same services keep the immediate behaviour. Either way a running
 * transition is first jumped to its target (settled), so whatever runs next
 * composes on the target, not on a midway frame. Runs in the Web Worker; the
 * wrappers are sync.
 */

import type { WorkerContext } from '@renderer/worker/server/types/WorkerContext';
import type { GUIView } from '@cuemol/core/src/wrappers/GUIView';
import type { Camera } from '@cuemol/core/src/wrappers/Camera';
import type { Scene } from '@cuemol/core/src/wrappers/Scene';
import type { AnimMgr } from '@cuemol/core/src/wrappers/AnimMgr';
import type { ViewInputConfig } from '@cuemol/core/src/wrappers/ViewInputConfig';
import { readPlayState } from '@renderer/worker/server/services/anim/read';

/** Whether a GUI transition on this view should animate right now. */
function viewAnimEnabled(ctx: WorkerContext, view: GUIView): boolean {
    const vic = ctx.svc.getService('ViewInputConfig') as ViewInputConfig | null;
    if (!vic || !(vic.view_anim_msec > 0)) return false;
    // AnimMgr playback drives the camera itself; do not fight it.
    const scene = view.getScene() as Scene | null;
    const mgr = scene?.getAnimMgr() as AnimMgr | null | undefined;
    if (mgr && readPlayState(mgr) === 'play') return false;
    return true;
}

/**
 * Run `fn`, which moves `view` synchronously, and with `animate` replay the
 * move as an animated transition. Inside `fn` the view sits at its target, so
 * `fn` may read it back; its result is returned. Do not nest: a service that
 * delegates to another passes `animate` on instead of wrapping.
 */
export function withViewAnim<T>(
    ctx: WorkerContext,
    view: GUIView,
    animate: boolean | undefined,
    fn: () => T,
): T {
    if (!animate || !viewAnimEnabled(ctx, view)) {
        view.finishCameraAnim();
        return fn();
    }

    // What is on screen now (may be midway through a transition).
    const shown = view.getCamera() as Camera;
    let result: T;
    let target: Camera;
    // Listeners must not see the target before the transition reaches it
    // (map box mode / symmetry rebuild on a settled "center" event).
    view.setViewEventsMuted(true);
    try {
        view.finishCameraAnim();
        result = fn();
        target = view.getCamera() as Camera;
    } finally {
        // Also puts the view back when fn throws.
        view.setCamera(shown);
        view.setViewEventsMuted(false);
    }
    view.setCameraAnim(target, true);
    return result;
}

/** Jump a running transition to its target before reading / writing the view. */
export function settleViewAnim(view: GUIView): void {
    view.finishCameraAnim();
}
