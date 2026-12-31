// The website's side of Studio: one module Studio loads, with one stylesheet. Vue and Studio's own pieces are not packed
// into it again; it takes them from Studio (apps/studio/editor/src/kit.js). Beside it a small module of its own, which needs
// neither: the screen that leads to a private page after the login (src/enter.js).
import { resolve } from 'node:path'

import vue from '../../../client/node_modules/@vitejs/plugin-vue/dist/index.mjs'

const FROM_STUDIO = { vue: '/studio/vue.js', 'studio-kit': '/studio/kit.js' }

export default {
  root: import.meta.dirname,
  plugins: [vue()],
  build: {
    cssCodeSplit: false,
    modulePreload: false,
    rolldownOptions: {
      input: { side: resolve(import.meta.dirname, 'src/side.js'), enter: resolve(import.meta.dirname, 'src/enter.js') },
      external: Object.keys(FROM_STUDIO),
      preserveEntrySignatures: 'exports-only',
      output: { entryFileNames: '[name].js', assetFileNames: 'side[extname]', paths: FROM_STUDIO },
    },
  },
}
