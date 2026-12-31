// What a <label> of a form shows: its own string, or the words of the field its for names, with that
// field's required mark and help as the field's own label shows them; and which field that is.
import { findAll } from '../views/xml.js'

function namedField(node, fields) {
  const name = node.attrs && node.attrs.for
  return node.tag === 'label' && name && Object.hasOwn(fields, name) ? fields[name] : null
}

// The field a <label for="..."> names and the attributes of its <field> element in the view: the
// conditions a field card tells and the help the view gives it are written on that element, not on the label.
export function labelFieldOf(node, fields, arch) {
  const field = namedField(node, fields)
  if (!field) {
    return { field: null, attrs: {} }
  }
  const found = arch ? findAll(arch, 'field', ['field']).find((child) => child.attrs.name === node.attrs.for) : null
  return { field, attrs: found ? found.attrs : {} }
}

export function labelOf(node, fields, arch) {
  const own = node.attrs || {}
  const { field, attrs } = labelFieldOf(node, fields, arch)
  return {
    text: own.string || (field ? field.label : ''),
    required: Boolean(field && field.required && !field.readonly),
    help: (field && (attrs.help || field.help)) || null,
  }
}
