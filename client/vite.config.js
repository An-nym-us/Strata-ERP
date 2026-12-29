import vue from '@vitejs/plugin-vue'
import { defineConfig } from 'vite'

// Components are .vue files, turned into plain JavaScript when the client is
// built: the browser is sent no template reader and never builds code from text.
// While developing, /api goes to a Strata server on this computer:
//   strata serve build/apps --apps-trust-folder --allow-unsafe-start -d mydb --install sale
export default defineConfig({
  plugins: [vue()],
  server: { port: 5173, strictPort: true, proxy: { '/api': 'http://127.0.0.1:8700' } },
})
