// Loads a component's own script for a test, which then drives the setup() the browser uses. No template is compiled.
import { readFileSync } from 'node:fs'
import { parse } from 'vue/compiler-sfc'

// The address of a module with this code, for an import.
export const moduleOf = (code) => `data:text/javascript;base64,${Buffer.from(code).toString('base64')}`

// The component in `file` (a URL), its imports pointed at the real files, or at the address `stubs` gives for one.
export async function loadComponent(file, stubs = {}) {
  const { descriptor, errors } = parse(readFileSync(file, 'utf8'))
  if (errors.length || !descriptor.script) {
    throw errors[0] || new Error(`${file} has no script of its own`)
  }
  const real = (spec) => (spec === 'vue' ? import.meta.resolve('vue') : new URL(spec, file).href)
  const code = descriptor.script.content.replace(/from '([^']+)'/g, (whole, spec) => `from '${stubs[spec] || real(spec)}'`)
  return (await import(moduleOf(code))).default
}
