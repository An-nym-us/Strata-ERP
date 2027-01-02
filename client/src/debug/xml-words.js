// What may be written where in a view's XML: the elements, their attributes and the values of those, offered by the debug
// editor while somebody types. The server says what is right; what is missing here is only not offered. No screen, no server.
import { unescapeXml } from '../views/xml.js'
import { piecesOf } from './xml-text.js'

const words = (text) => text.split(' ')

// What any element may have, besides its own.
const ANYWHERE = words('string class groups and_groups invisible')
// What each element may have, and what may stand in it.
const HTML = { attrs: [], inside: words('field button span div p b i strong small br label') }
export const ELEMENTS = {
  form: { attrs: words('create edit delete duplicate smart_buttons'), inside: words('header sheet group notebook field button separator label div p widget footer chatter app') },
  header: { attrs: [], inside: words('button field widget') },
  sheet: { attrs: [], inside: words('group notebook field button separator label div p h1 widget') },
  group: { attrs: words('name domain'), inside: words('field group button separator label div p filter widget') },
  notebook: { attrs: words('name'), inside: words('page') },
  page: { attrs: words('name'), inside: words('field group button separator label div p widget') },
  field: { attrs: words('name widget readonly required nolabel placeholder help domain context options optional sum avg width column_invisible hide_empty confirm statusbar_visible decoration-danger decoration-warning decoration-success decoration-info decoration-muted interval type precision colspan'), inside: words('list kanban form') },
  button: { attrs: words('name type help confirm special context action icon document records display hide_empty counts'), inside: words('field span div') },
  separator: { attrs: words('name'), inside: [] },
  label: { attrs: words('for'), inside: [] },
  widget: { attrs: words('name title bg_color'), inside: [] },
  chatter: { attrs: [], inside: [] },
  footer: { attrs: [], inside: words('button field span div') },
  list: { attrs: words('create edit delete duplicate editable default_order default_group_by decoration-danger decoration-warning decoration-success decoration-info decoration-muted'), inside: words('field button header') },
  search: { attrs: [], inside: words('field filter group separator') },
  filter: { attrs: words('name domain context help'), inside: [] },
  kanban: { attrs: words('default_group_by highlight_color records_draggable group_create quick_create create can_open type action catalog_of'), inside: words('header field card progressbar tiles menu') },
  card: { attrs: [], inside: words('field div span footer a button label') },
  menu: { attrs: [], inside: words('a field') },
  progressbar: { attrs: words('field colors sum_field'), inside: [] },
  tiles: { attrs: [], inside: words('tile') },
  tile: { attrs: words('action domain measure of tone widget'), inside: [] },
  calendar: { attrs: words('date_start date_stop date_delay all_day color mode scales quick_create event_limit hide_time'), inside: words('field') },
  gantt: { attrs: words('date_start date_stop color default_scale default_group_by dependency_field dependency_inverted_field done_field whole_field first_date_start first_date_stop progress precision'), inside: words('field') },
  graph: { attrs: words('type stacked order'), inside: words('field') },
  pivot: { attrs: words('display_quantity disable_linking'), inside: words('field') },
  activity: { attrs: [], inside: words('field') },
  document: { attrs: words('address lang labels paper copies'), inside: words('title group field p') },
  title: { attrs: words('domain'), inside: words('field') },
  app: { attrs: words('name'), inside: words('block') },
  block: { attrs: words('title name'), inside: words('setting') },
  setting: { attrs: words('id name help'), inside: words('field button widget') },
  a: { attrs: words('type name'), inside: words('field span') },
  div: { ...HTML, attrs: words('name') },
  span: HTML,
  p: { ...HTML, attrs: words('domain') },
  h1: HTML,
  // Only in changes to a view that is there.
  data: { attrs: [], inside: words('xpath') },
  xpath: { attrs: words('expr position'), inside: [] },
  attribute: { attrs: words('name add remove separator'), inside: [] },
}
const CHANGE_ONLY = words('data xpath attribute')

export const WIDGETS = words('many2many_tags many2one_avatar_user many2many_avatar_user statusbar priority badge avatar attachment_image image monetary float_time date remaining_days percentpie progressbar statinfo radio handle color color_picker kanban_color_picker language letter_text next_activity password state_selection project_task_state_selection job_progress roles role_rights document_look letter_example barcode boolean_toggle dashboard_graph url email phone CopyClipboardChar CopyClipboardText percentage selection_badge many2many_checkboxes daterange')

const YES_NO = ['1', '0']
const VALUES = {
  position: ['after', 'before', 'inside', 'replace', 'attributes', 'move'],
  optional: ['show', 'hide'],
  editable: ['bottom', 'top'],
  special: ['save', 'cancel'],
  display: ['always'],
  tone: ['danger', 'warning', 'success', 'info'],
  mode: ['month', 'week', 'day', 'year'],
  default_scale: ['month', 'week', 'day', 'year'],
  interval: ['day', 'week', 'month', 'quarter', 'year'],
  widget: WIDGETS,
  bg_color: ['text-bg-success', 'text-bg-info', 'text-bg-warning', 'text-bg-danger'],
  ...Object.fromEntries(words('create edit delete duplicate can_open nolabel records_draggable group_create quick_create stacked display_quantity disable_linking hide_time smart_buttons').map((name) => [name, YES_NO])),
}
const PARTS = ['web_ribbon', 'user_access'] // what <widget name="..."/> can be (FormNode.vue)
const TYPES = { button: ['object', 'action', 'linked', 'email', 'print'], a: ['object', 'action'], graph: ['bar', 'line', 'pie'], field: ['row', 'col', 'measure'], kanban: ['action'] }
// Attributes that name a field, and those that hold an expression over the record's fields.
const NAMES_FIELD = new Set(words('for field sum_field highlight_color default_group_by default_order date_start date_stop date_delay all_day color progress dependency_field dependency_inverted_field done_field whole_field first_date_start first_date_stop measure'))
const EXPRESSIONS = new Set(words('invisible readonly required domain context column_invisible'))

const endsIn = (piece, text) => piece && piece.kind === 'other' && piece.text === text
const valueOf = (piece) => unescapeXml(piece.replace(/^["']/u, '').replace(/["']$/u, ''))
const isOpenValue = (piece) => piece.kind === 'value' && /^["']/u.test(piece.text) && (piece.text.length < 2 || piece.text.at(-1) !== piece.text[0])

// The elements that are open where the pieces end, outermost first, and the tag being written there, or null.
function followPieces(pieces) {
  const above = []
  let now = null
  let last = ''
  for (const piece of pieces) {
    if (endsIn(piece, '<') || endsIn(piece, '</') || endsIn(piece, '<?')) {
      now = { tag: '', attrs: {}, closing: piece.text !== '<' }
    } else if (now && piece.kind === 'tag') {
      now.tag = piece.text
    } else if (now && piece.kind === 'name') {
      last = piece.text
      now.attrs[last] = ''
    } else if (now && piece.kind === 'value') {
      now.attrs[last] = valueOf(piece.text)
    } else if (now && (endsIn(piece, '>') || endsIn(piece, '/>') || endsIn(piece, '?>'))) {
      if (now.closing) {
        above.pop()
      } else if (piece.text === '>') {
        above.push({ tag: now.tag, attrs: now.attrs })
      }
      now = null
    }
  }
  return { above, now, last }
}

// What is being written at a place of the text: { kind: 'tag' | 'close' | 'name' | 'value', word, from, tag, attrs, attribute,
// above }, `word` being what stands there already and `from` where it begins. Null: nothing one could be offered for.
export function placeIn(text, at) {
  const before = String(text).slice(0, at)
  const pieces = piecesOf(before)
  const last = pieces[pieces.length - 1]
  const { above, now, last: attribute } = followPieces(pieces)
  if (!last || !now) {
    return null
  }
  const place = (kind, word) => ({ kind, word, from: at - word.length, tag: now.tag, attrs: now.attrs, attribute: kind === 'value' ? attribute : '', above })
  if (!now.tag || last.kind === 'tag') {
    return last.kind === 'tag' || last.text === '<' || last.text === '</' ? place(now.closing ? 'close' : 'tag', now.tag) : null
  }
  if (now.closing) {
    return null
  }
  if (last.kind === 'name') {
    return place('name', last.text)
  }
  if (isOpenValue(last)) {
    return place('value', last.text.slice(1))
  }
  return last.kind === 'other' && /^\s+$/u.test(last.text) ? place('name', '') : null
}

const isChange = (node, above) => Boolean(node.attrs.position) || node.tag === 'xpath' || (!above.length || (above.length === 1 && above[0].tag === 'data'))

// The model whose fields count at a place, from the model of the screen: inside a list of lines it is the lines'. `known(model)`
// gives a model's fields, or null while they are not known yet.
export function modelAt(place, model, known) {
  let at = model
  const enter = (name) => {
    const field = (known(at) || []).find((one) => one.name === name)
    at = field && field.model ? field.model : at
  }
  for (const [depth, node] of place.above.entries()) {
    const inside = !node.attrs.position || node.attrs.position === 'inside'
    if (node.tag === 'xpath') {
      const steps = [...String(node.attrs.expr || '').matchAll(/field\[@name=['"]([^'"]+)['"]\](\/?)/gu)]
      steps.filter((step) => step[2] || inside).forEach((step) => enter(step[1]))
    } else if (node.tag === 'field' && (inside || !isChange(node, place.above.slice(0, depth)))) {
      enter(node.attrs.name)
    }
  }
  return at
}

// The tag of the element a change is made to: what stands in it is said of that one.
function targetOf(node) {
  const last = /([\w.-]+)(?:\[[^\]]*\])*$/u.exec(node.tag === 'xpath' ? node.attrs.expr || '' : '')
  return last ? last[1] : node.tag
}

function tagsAt(place) {
  const parent = place.above[place.above.length - 1]
  if (!parent || parent.tag === 'data') {
    return ['xpath', ...Object.keys(ELEMENTS).filter((tag) => !CHANGE_ONLY.includes(tag)), ...(parent ? [] : ['data'])]
  }
  if (parent.attrs.position === 'attributes') {
    return ['attribute']
  }
  const known = ELEMENTS[parent.attrs.position === 'inside' || !parent.attrs.position ? targetOf(parent) : '']
  const all = Object.keys(ELEMENTS).filter((tag) => !CHANGE_ONLY.includes(tag))
  return known ? [...known.inside, ...all.filter((tag) => !known.inside.includes(tag))] : all
}

function namesAt(place) {
  const own = ELEMENTS[place.tag] ? ELEMENTS[place.tag].attrs : []
  const change = isChange(place, place.above) && !CHANGE_ONLY.includes(place.tag) ? ['position'] : []
  const names = CHANGE_ONLY.includes(place.tag) ? own : [...own.slice(0, 1), ...change, ...own.slice(1), ...ANYWHERE]
  return names.filter((name) => name === place.word || !Object.hasOwn(place.attrs, name))
}

const fieldWords = (fields) => fields.map((field) => ({ word: field.name, hint: field.label || field.type }))

function valuesAt(place, fields, anchors) {
  const { tag, attribute, above } = place
  if (tag === 'xpath' && attribute === 'expr') {
    return anchors
  }
  if (tag === 'attribute' && attribute === 'name') {
    const target = above.length ? ELEMENTS[targetOf(above[above.length - 1])] : null
    return [...new Set([...(target ? target.attrs : []), ...ANYWHERE])].map((word) => ({ word, hint: '' }))
  }
  if ((tag === 'field' && attribute === 'name') || NAMES_FIELD.has(attribute) || EXPRESSIONS.has(attribute)) {
    return fieldWords(fields)
  }
  return ((tag === 'widget' && attribute === 'name' ? PARTS : attribute === 'type' ? TYPES[tag] : VALUES[attribute]) || []).map((word) => ({ word, hint: '' }))
}

// Of a value that is an expression, a list or a word with a minus before it, what one is writing now begins here.
const wordIn = (place) => (place.kind === 'value' && place.attribute !== 'expr' ? /[\w.]*$/u.exec(place.word)[0] : place.word)

const MOST = 40 // offered at once

// What to offer at a place: { from, words: [{ word, hint }] }, those that begin with what is there first, then those that
// have it in them. `fields`: those of modelAt(); `anchors`: the elements of the screen, for expr="".
export function wordsAt(place, { fields = [], anchors = [] } = {}) {
  const plain = (list) => list.map((word) => ({ word, hint: '' }))
  const word = wordIn(place)
  const all =
    place.kind === 'close' ? plain(place.above.length ? [place.above[place.above.length - 1].tag] : [])
    : place.kind === 'tag' ? plain(tagsAt(place))
    : place.kind === 'name' ? plain(namesAt(place))
    : valuesAt(place, fields, anchors)
  const sought = word.toLowerCase()
  const begin = all.filter((one) => one.word.toLowerCase().startsWith(sought))
  const hold = all.filter((one) => !begin.includes(one) && sought && `${one.word} ${one.hint}`.toLowerCase().includes(sought))
  const offered = [...begin, ...hold].slice(0, MOST)
  const done = offered.length === 1 && offered[0].word === word // nothing left to write
  return { from: place.from + place.word.length - word.length, words: done ? [] : offered }
}

// What a word that was offered puts in place of the text between `from` and `at`: { put, from, caret, more }, `caret` where typing
// goes on, and `more`: what comes there can be offered at once.
export function withWord(text, at, place, from, word) {
  const rest = text.slice(at)
  const isName = place.kind === 'name' && !/^[\w.-]*\s*=/u.test(rest)
  const put = word + (isName ? '=""' : place.kind === 'close' && !/^[\w.-]*>/u.test(rest) ? '>' : '')
  return { put, from, caret: from + put.length - (isName ? 1 : 0), more: isName }
}
