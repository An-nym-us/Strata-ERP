// What ESLint reads of the project's JavaScript and Vue files, and how: every rule ESLint holds, those it has given up and leaves out
// of its list "all" too, and every rule of its Vue plugin is on, each as an error (client/tests/eslint-rules.test.js holds it to
// that). The owner's rule: "All warnings, errors, etc all on highest level everywhere. And you will not change that without
// written consent from me!" So no rule is taken out, turned down or given room here, no comment in a file switches one off, and
// what a rule says is mended in the code. tools/check.mjs runs it as "eslint"; by hand, from the project's folder:
//   node client/node_modules/eslint/bin/eslint.js --config client/eslint.config.js
import { builtinRules } from 'eslint/use-at-your-own-risk'
import vue from 'eslint-plugin-vue'
import vueParser from 'vue-eslint-parser'

// Every rule the Vue plugin has, those for older versions of Vue too. One of them, "comment-directive", lets a comment in a
// template switch rules off: tools/check.mjs refuses such a comment wherever it stands.
const vueRules = Object.fromEntries(Object.keys(vue.rules).map((name) => [`vue/${name}`, 'error']))

const ownRules = Object.fromEntries([...builtinRules.keys()].map((name) => [name, 'error']))

const named = (names) => Object.fromEntries(names.split(/\s+/u).map((name) => [name, 'readonly']))
// What a browser and what Node give every file by name. A name neither lists is one "no-undef" calls unknown.
const everywhere = `AbortController AbortSignal Blob clearInterval clearTimeout console crypto DOMException Event EventTarget fetch File
  performance setInterval setTimeout structuredClone TextDecoder TextEncoder URL URLSearchParams WebSocket atob btoa`
const browser = named(`${everywhere} addEventListener cancelAnimationFrame createImageBitmap CSS document DOMParser Element FileReader
  getComputedStyle getSelection history innerHeight innerWidth localStorage location matchMedia MutationObserver navigator Node
  removeEventListener requestAnimationFrame ResizeObserver sessionStorage window`)
const node = named(`${everywhere} Buffer clearImmediate process setImmediate`)

export default [
  { ignores: ['**/node_modules/', '**/dist/'] },
  {
    files: ['{client,apps,tools,tests,bench,monitor}/**/*.{js,mjs,vue}'],
    plugins: { vue },
    processor: vue.processors.vue,
    linterOptions: { noInlineConfig: true, reportUnusedDisableDirectives: 'error', reportUnusedInlineConfigs: 'error' },
    languageOptions: { ecmaVersion: 'latest', sourceType: 'module', parser: vueParser },
    rules: { ...ownRules, ...vueRules },
  },
  { files: ['client/src/**', 'apps/**', 'monitor/page/**'], languageOptions: { globals: browser } },
  { files: ['client/*.js', 'client/tests/**', 'tools/**', 'tests/**', 'bench/**', 'monitor/*.mjs', 'monitor/{src,tests}/**', 'apps/*/editor/*.mjs'], languageOptions: { globals: node } },
]
