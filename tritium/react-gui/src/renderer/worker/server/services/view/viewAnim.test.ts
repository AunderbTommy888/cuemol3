/**
 * @file renderer/worker/server/services/view/viewAnim.test.ts
 * @description Pins the contract of `withViewAnim`: an animated call computes
 * the target with view events muted, puts the view back where it was on
 * screen, and only then starts the C++ transition; a call that does not
 * animate (op / console callers, or the length set to 0) settles a running
 * transition and runs as before, with no transition and no muting.
 */

import { describe, expect, it } from 'vitest'
import type { WorkerContext } from '@renderer/worker/server/types/WorkerContext'
import type { GUIView } from '@cuemol/core/src/wrappers/GUIView'
import { withViewAnim } from './viewAnim'

/** A view whose transition members append to `log`; getCamera tells the moves apart. */
function makeView(log: string[]) {
    let cam = 'shown'
    return {
        getScene: () => ({ getAnimMgr: () => null }),
        getCamera: () => {
            log.push(`getCamera=${cam}`)
            return cam
        },
        setCamera: (c: string) => {
            cam = c
            log.push(`setCamera(${c})`)
        },
        setCameraAnim: (c: string, b: boolean) => log.push(`setCameraAnim(${c},${b})`),
        finishCameraAnim: () => log.push('finish'),
        setViewEventsMuted: (b: boolean) => log.push(`muted=${b}`),
        moveTo: (c: string) => {
            cam = c
            log.push(`fn->${c}`)
        },
    }
}

function makeCtx(msec: number): WorkerContext {
    return {
        svc: { getService: () => ({ view_anim_msec: msec }) },
    } as unknown as WorkerContext
}

describe('withViewAnim', () => {
    it('computes the target muted, restores the shown view, then animates to the target', () => {
        const log: string[] = []
        const view = makeView(log)
        const res = withViewAnim(makeCtx(500), view as unknown as GUIView, true, () => {
            view.moveTo('target')
            return 42
        })
        expect(res).toBe(42)
        expect(log).toEqual([
            'getCamera=shown',
            'muted=true',
            'finish',
            'fn->target',
            'getCamera=target',
            'setCamera(shown)',
            'muted=false',
            'setCameraAnim(target,true)',
        ])
    })

    it('does not animate without animate, or with the length set to 0', () => {
        for (const [animate, msec] of [[undefined, 500], [true, 0]] as const) {
            const log: string[] = []
            const view = makeView(log)
            withViewAnim(makeCtx(msec), view as unknown as GUIView, animate, () => view.moveTo('target'))
            expect(log).toEqual(['finish', 'fn->target'])
        }
    })
})
