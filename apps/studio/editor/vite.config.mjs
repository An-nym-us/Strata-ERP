// The editor is a page of its own, made of the client's own parts (@client) so that a screen in it is drawn as it is
// everywhere else. For working on it: a Strata server (STUDIO_SERVER, or port 8700), then `node ../../../client/node_modules/vite/bin/vite.js`.
import { resolve } from 'node:path'

import vue from '../../../client/node_modules/@vitejs/plugin-vue/dist/index.mjs'

const SERVER = process.env.STUDIO_SERVER || 'http://127.0.0.1:8700'
const client = resolve(import.meta.dirname, '../../../client')

export default {
  root: import.meta.dirname,
  base: '/studio/',
  cacheDir: resolve(client, 'node_modules/.vite-studio'),
  plugins: [vue()],
  resolve: {
    alias: {
      '@client': resolve(client, 'src'),
      vue: resolve(client, 'node_modules/vue'),
      'vue-router': resolve(client, 'node_modules/vue-router'),
      'chart.js': resolve(client, 'node_modules/chart.js'),
    },
  },
  build: {
    rolldownOptions: {
      // vue.js and kit.js are for the editors of other apps, open.js for the client's bar: they are imported by these names.
      // dashboard.js is the program of a dashboard's page in the ERP (Dashboard.cpp says its address).
      input: { main: resolve(import.meta.dirname, 'index.html'), vue: resolve(import.meta.dirname, 'src/vue.js'), kit: resolve(import.meta.dirname, 'src/kit.js'), open: resolve(import.meta.dirname, 'src/open.js'), dashboard: resolve(import.meta.dirname, 'src/dashboards/dashboard.js') },
      preserveEntrySignatures: 'exports-only',
      output: { entryFileNames: (chunk) => (['vue', 'kit', 'open', 'dashboard'].includes(chunk.name) ? '[name].js' : 'assets/[name]-[hash].js') },
    },
  },
  server: { port: 5174, strictPort: true, fs: { allow: [resolve(client, '..')] }, proxy: Object.fromEntries(['/api', '/site', '/website-editor'].map((path) => [path, SERVER])) },
}
