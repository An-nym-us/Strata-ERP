// Draws a part of a side of the Studio as the frame does, for a test: the side is given once, and whatever Vue says while drawing
// (a name the template uses that the part does not give, a part it does not know) fails the test.
import assert from 'node:assert/strict'
import { createSSRApp, h } from 'vue'
import { renderToString } from 'vue/server-renderer'

import { giveSide } from '../../apps/studio/editor/src/kit/own-side.js'
import { t } from '../../client/src/shared/texts.js'

// The words and tags of `part` drawn for `side`, those it puts elsewhere on the page (a dialog) among them. `prepare(app)`:
// what else the frame registers.
export async function pageWith(part, side, prepare = () => {}) {
  const app = createSSRApp({
    setup() {
      giveSide(() => side)
      return () => h(part)
    },
  })
  const said = []
  app.config.warnHandler = (message) => said.push(message)
  app.config.globalProperties.t = t
  prepare(app)
  const elsewhere = {}
  const html = await renderToString(app, elsewhere)
  assert.deepEqual(said, [], part.name)
  return [html, ...Object.values(elsewhere.teleports || {})].join('\n')
}
