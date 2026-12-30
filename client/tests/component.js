// Loads a component's own script for a test, which then drives the setup() the browser uses. No template is compiled.
import { readFileSync } from 'node:fs'
import { NodeTypes } from '@vue/compiler-dom'
import { parse } from 'vue/compiler-sfc'

import './client-loader.mjs' // a part imports the parts it draws

// The address of a module with this code, for an import.
export const moduleOf = (code) => `data:text/javascript;base64,${Buffer.from(code).toString('base64')}`

// `code` of `file` with its imports pointed at the real files, or at the address `stubs` gives for one; without its styles.
function pointed(code, file, stubs) {
  const real = (spec) => (spec.startsWith('.') ? new URL(spec, file).href : import.meta.resolve(spec))
  return code.replace(/^import '[^']+\.css'$/gmu, '').replace(/from '([^']+)'/gu, (whole, spec) => `from '${stubs[spec] || real(spec)}'`)
}

// The component in `file` (a URL), its imports pointed at the real files, or at the address `stubs` gives for one.
export async function loadComponent(file, stubs = {}) {
  const { descriptor, errors } = parse(readFileSync(file, 'utf8'))
  if (errors.length || !descriptor.script) {
    throw errors[0] || new Error(`${file} has no script of its own`)
  }
  const component = (await import(moduleOf(pointed(descriptor.script.content, file, stubs)))).default
  // What a component shows its parent is Vue's to keep: a test that drives setup() itself need not give a place for it.
  return { ...component, setup: (props, context) => component.setup(props, { expose() {}, ...context }) }
}

// The same for a module: what it exports.
export const loadModule = (file, stubs) => import(moduleOf(pointed(readFileSync(file, 'utf8'), file, stubs)))

// ---- a component's source as a test reads it --------------------------------------------------------------

// Elements that hold nothing, and so have no end.
const VOID = new Set(['br', 'col', 'hr', 'img', 'input'])
const dashed = (name) => name.replace(/([a-z0-9])([A-Z])/gu, '$1-$2').toLowerCase()
const inLine = (text) => text.replace(/\s+/gu, ' ')
// What an attribute says, in one line, with room inside its braces (not where a text has a number in them) and no quotes
// round plain names.
const attributeOf = (prop) => inLine(prop.loc.source).replace(/\{ ?(?=[^{} \d])/gu, '{ ').replace(/(?<=[^{} ])(?<!\{\d+) ?\}/gu, ' }').replace(/([{,] )'(\w+)': /gu, '$1$2: ')
function written(node) {
  if (node.type === NodeTypes.TEXT) {
    return !node.content.trim() && node.content.includes('\n') ? '' : inLine(node.content)
  }
  if (node.type !== NodeTypes.ELEMENT) {
    return inLine(node.loc.source)
  }
  const name = dashed(node.tag)
  const open = `<${[name, ...node.props.map(attributeOf)].join(' ')}>`
  return VOID.has(name) ? open : `${open}${node.children.map(written).join('')}</${name}>`
}

// The source in `file` (a URL). Of a component: its script and style as they stand, and its template in one manner, whatever
// its lines and spaces are, so that a test that looks for something in it does not fail when only its look was changed.
export function sourceOf(file) {
  const source = readFileSync(file, 'utf8')
  if (!String(file).endsWith('.vue')) {
    return source
  }
  const { script, styles, template } = parse(source).descriptor
  const parts = [script && `<script>${script.content}</script>`, template && `<template>\n${template.ast.children.map(written).filter(Boolean).join('\n')}\n</template>`, ...styles.map((one) => `<style>${one.content}</style>`)]
  return parts.filter(Boolean).join('\n\n')
}
