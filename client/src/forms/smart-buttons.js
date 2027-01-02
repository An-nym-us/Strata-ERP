// The smart buttons of a form: what stands in its button boxes (<div name="button_box">), which the server has put the buttons
// to all linked records into (views/LinkedButtons.h). Which there are, and what each of them says.
import { formatValue, isNumber } from '../shared/format.js'
import { currencyIn } from '../shared/money.js'
import { formatNumber } from '../server/moments.js'
import { holds } from '../views/pyexpr.js'
import { wordsOf } from './buttons.js'

const isBox = ({ tag, attrs }) => tag === 'div' && (attrs.name === 'button_box' || (attrs.class || '').split(/\s+/u).includes('oe_button_box'))

// Every button of the form's own boxes, in the view's order: { node, asked }, as headerButtons (buttons.js) gives those of its
// headers. A box inside a field is about that field's lines and not this record.
export function smartButtons(element, above = [], boxed = false) {
  return (element.children || [])
    .filter((node) => node.tag && node.tag !== 'field')
    .flatMap((node) => {
      const asked = [...above, node.attrs.invisible].filter(Boolean)
      return boxed && node.tag === 'button' ? [{ node, asked }] : smartButtons(node, asked, boxed || isBox(node))
    })
}

// The fields a button shows, however deep in it they stand, without those the person does not get or that are hidden now.
function fieldsIn(node, fields, values) {
  return (node.children || []).filter((one) => one.tag && !holds(one.attrs.invisible, values)).flatMap((one) => (one.tag === 'field' ? (fields[one.attrs.name] ? [one] : []) : fieldsIn(one, fields, values)))
}

// Whether a button shows how many records its window has for the record: counts="1", beside the number of a window.
export const isWindowCounted = ({ type, name, counts }) => type === 'action' && counts === '1' && /^\d+$/u.test(name || '')

// What a button says: { count, value, words, countsNone }. `count` is the number as text, '' where the button has none or it is not known
// yet; `value` the number itself, for counting to it; `countsNone`: it counts records, and there are none. A quantity of nothing
// (On Hand) is not that: it says something. `counts`: what the server counted, by link and by window (ServerLinked.cpp).
export function saidBy(node, fields, values, counts) {
  const { attrs } = node
  if (attrs.type === 'linked' || isWindowCounted(attrs)) {
    const got = counts[attrs.name]
    return { count: got ? `${formatNumber(got.count)}${got.more ? '+' : ''}` : '', value: got && !got.more ? got.count : null, words: attrs.string || attrs.name, countsNone: Boolean(got) && got.count === 0 }
  }
  const inside = fieldsIn(node, fields, values)
  const number = inside.find((one) => isNumber(fields[one.attrs.name]))
  const labels = inside.filter((one) => one.attrs.widget === 'statinfo' && one.attrs.nolabel !== '1').map((one) => one.attrs.string || fields[one.attrs.name].label)
  const without = (one) => ({ ...one, children: (one.children || []).filter((child) => child !== number && !(child.tag && holds(child.attrs.invisible, values))).map(without) })
  const others = wordsOf({ ...without(node), attrs: { name: '' } }, fields, values)
  const words = [attrs.string, others, ...labels].filter(Boolean).join(' ') || attrs.name
  const value = number ? values[number.attrs.name] : null
  const field = number && fields[number.attrs.name]
  return { count: number ? formatValue(value || 0, field, 'second', currencyIn(field, values)) : '', value: typeof value === 'number' ? value : null, words, countsNone: value === 0 && field.type === 'integer' }
}
