// Lets Node run an app's own editor in a unit test, as the build makes it: "@client/..." is the client's own code
// (client/src), "@client-tests/..." what its tests are written with (drawing.js, component.js), vue and what else the client
// is built with come from its packages, whichever folder asks, a .vue file is a component with its template, and a style or
// a picture is nothing. The tests of the apps' editors are tests/apps/*.test.mjs; tools/check.mjs runs them, and one alone runs with
//   node --import ./client/tests/client-loader.mjs --test tests/apps/<app>-editor.test.mjs
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { fileURLToPath } from 'node:url'
import { compileScript, compileTemplate, parse } from 'vue/compiler-sfc'

const SHORT = [
  ['@client-tests/', new URL('./', import.meta.url).href],
  ['@client/', new URL('../src/', import.meta.url).href],
]
const packages = JSON.parse(readFileSync(new URL('../package.json', import.meta.url), 'utf8')).dependencies
const isOurs = (name) => Object.keys(packages).some((one) => name === one || name.startsWith(`${one}/`))

// A single-file component as a module. What is wrong with it is said with its file.
function moduleOfComponent(url) {
  const filename = fileURLToPath(url)
  const { descriptor, errors } = parse(readFileSync(filename, 'utf8'), { filename })
  if (errors.length) {
    throw new Error(`${filename}: ${errors[0].message}`)
  }
  const { script, scriptSetup, template } = descriptor
  const code = script || scriptSetup ? compileScript(descriptor, { id: 'test', genDefaultAs: 'component', inlineTemplate: true }).content : 'const component = {}'
  if (scriptSetup || !template) {
    return `${code}\nexport default component\n`
  }
  const drawn = compileTemplate({ source: template.content, filename, id: 'test' })
  if (drawn.errors.length) {
    throw new Error(`${filename}: ${drawn.errors[0].message || drawn.errors[0]}`)
  }
  return `${drawn.code}\n${code}\ncomponent.render = render\nexport default component\n`
}

registerHooks({
  resolve(name, context, next) {
    const short = SHORT.find(([start]) => name.startsWith(start))
    if (short) {
      return next(new URL(name.slice(short[0].length), short[1]).href, context)
    }
    return isOurs(name) ? next(name, { ...context, parentURL: import.meta.url }) : next(name, context)
  },
  load(url, context, next) {
    const [path] = url.split(/[?#]/u)
    if (path.startsWith('file:') && path.endsWith('.vue')) {
      return { format: 'module', source: moduleOfComponent(path), shortCircuit: true }
    }
    if (path.startsWith('file:') && /\.(css|svg|png)$/u.test(path)) {
      return { format: 'module', source: 'export default ""', shortCircuit: true }
    }
    return next(url, context)
  },
})
