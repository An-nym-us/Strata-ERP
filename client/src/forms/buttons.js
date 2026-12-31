// The buttons of a form's header: which there are, when one is hidden or cannot be pressed, and what it says. The form draws
// them where the view has them (FormNode.vue); on a phone they stand in the bar at the bottom and in its menu (FormView.vue).
import { formatValue } from '../shared/format.js'
import { currencyIn } from '../shared/money.js'
import { holds } from '../views/pyexpr.js'

// Every button of the form's own headers, in the view's order: { node, asked }, where `asked` holds the conditions that hide
// it, its own and those of everything it stands in. A header inside a field is about that field's lines and not this record.
export function headerButtons(element, above = []) {
  return (element.children || [])
    .filter((node) => node.tag && node.tag !== 'field')
    .flatMap((node) => {
      const asked = [...above, node.attrs.invisible].filter(Boolean)
      return node.tag === 'header' ? node.children.filter((one) => one.tag === 'button').map((one) => ({ node: one, asked: [...asked, one.attrs.invisible].filter(Boolean) })) : headerButtons(node, asked)
    })
}

export const isHidden = ({ asked }, values) => asked.some((condition) => holds(condition, values))

// Whether a press on it can do anything: a kind of button the client does not know is there to be seen only.
export const canPress = ({ attrs }) => ['object', 'action', 'linked', 'email', 'print'].includes(attrs.type) || ['cancel', 'save'].includes(attrs.special)

// What it says in one line of words, for a menu: its own text, else what stands inside it, else its method's name.
export function wordsOf(node, fields, values) {
  const valueOf = (name) => (fields[name] ? formatValue(values[name], fields[name], 'second', currencyIn(fields[name], values)) : '')
  const inside = (one) => (one.tag === 'field' ? valueOf(one.attrs.name) : one.tag ? (one.children || []).map(inside).join(' ') : one.text)
  return node.attrs.string || inside({ ...node, tag: 'button' }).replace(/\s+/gu, ' ').trim() || node.attrs.name
}
