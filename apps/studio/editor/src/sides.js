// The sides of Studio: its own, and those other apps bring (studio.side on the server says which there are).
import { markRaw } from 'vue'

import { ask } from './kit/ask.js'
import { side as apps } from './apps/side.js'
import { side as dashboards } from './dashboards/side.js'
import { side as automations } from './flows/side.js'
import { side as screens } from './screens/side.js'

const OWN = { screens, apps, dashboards, automations } // by their keys (Side.h); one the server does not name is not shown

// Everything of another app's comes from this server, as its address says.
// review: whether "of this origin" is enough to be run as a program here, as files people upload come from it too
const here = (address) => new URL(address, location.origin).origin === location.origin

export const readSides = async () => (await ask('/api/studio/sides')).map((one) => ({ ...one, side: null }))

// The side `one` has from now on: the one that was made first, as somebody may be working in it.
const giveOwn = (one, made) => {
  one.side ||= markRaw({ now: made }).now
}
// Makes the side itself (`one.side`) when it is first opened.
export async function startSide(one) {
  if (!one.side) {
    if (one.style && here(one.style)) {
      document.head.append(Object.assign(document.createElement('link'), { rel: 'stylesheet', href: one.style }))
    }
    const make = one.module && here(one.module) ? (await import(/* @vite-ignore */ one.module)).side : OWN[one.key]
    giveOwn(one, make())
  }
}
