// Views say when something shows with small Python expressions:
//   invisible="state != 'draft'"      readonly="not active or amount > 100"
//   required="kind in ('company', 'reseller')"
// This evaluates them against a record's values. It knows comparisons, in,
// and / or / not, brackets, numbers, texts, True / False / None, lists, {'a': 1}, and
// names (a field of the record; a many2one counts as its id, as in Odoo). The names an action
// gives besides are active_id and context, of which context.get('key') is read.
// Known in every expression, unless the record has a field of that name:
//   uid     the number of who is signed in (the store tells it: knowEverywhere)
//   today   the day it is, '2026-12-31', and
//   now     the moment it is, as the server writes one, both by the person's clock
// Compared with a day or a moment, a text such as 'today +7d' or 'now -2H' is the one it names (relativeMoment, domain.js):
//   invisible="date_deadline >= 'today'"      decoration-warning="date_deadline <= 'today +7d'"
// In a domain the text is the better one, too: it is made what the field holds, where the names stay a day and a moment.
// What it cannot read is treated as false, so a screen still shows.
import { datedAsDays, relativeMoment } from '../shared/domain.js'
import { faceOfValue, valueOfFace } from '../server/moments.js'

// What gives the names known in every expression their value, each asked when an expression names it.
const EVERYWHERE = { today: () => relativeMoment('today', 'date'), now: () => relativeMoment('now', 'datetime') }
// Adds names to those: { name: what gives its value }. In a test without a server there are the clock's alone.
export const knowEverywhere = (names) => Object.assign(EVERYWHERE, names)

function tokenize(source) {
  const tokens = []
  const pattern = /\s*(?:(\d+\.\d*|\.\d+|\d+)|'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)"|([A-Za-z_][A-Za-z0-9_.]*)|(==|!=|<=|>=|<|>|\(|\)|\[|\]|\{|\}|:|-|,))/yu
  let at = 0
  while (at < source.length) {
    pattern.lastIndex = at
    const match = pattern.exec(source)
    if (!match) {
      if (!source.slice(at).trim()) {
        break
      }
      throw new Error(`cannot read "${source}" at character ${at}`)
    }
    at = pattern.lastIndex
    const [, number, single, double, word, sign] = match
    const text = single ?? double
    if (number !== undefined) {
      tokens.push({ kind: 'value', value: Number(number) })
    } else if (text !== undefined) {
      tokens.push({ kind: 'value', value: text.replace(/\\(.)/gu, '$1') })
    } else if (word === undefined) {
      tokens.push({ kind: 'op', value: sign })
    } else if (word === 'True' || word === 'False') {
      tokens.push({ kind: 'value', value: word === 'True' })
    } else if (word === 'None') {
      tokens.push({ kind: 'value', value: null })
    } else {
      tokens.push({ kind: ['and', 'or', 'not', 'in'].includes(word) ? 'op' : 'name', value: word })
    }
  }
  return tokens
}

// What a field's value counts as in an expression.
function plain(value) {
  if (value && typeof value === 'object' && !Array.isArray(value) && 'id' in value) {
    return value.model ? `${value.model},${value.id}` : value.id // a reference, a many2one
  }
  return value === undefined ? null : value
}

// Whether `value` itself holds the name. It is asked with `in` first, which Vue follows: a condition worked out before its
// record was read is worked out again once the field is there. Object.hasOwn alone is not followed.
const hasIn = (value, name) => value !== null && typeof value === 'object' && name in value && Object.hasOwn(value, name)

function truthy(value) {
  if (Array.isArray(value)) {
    return value.length > 0
  }
  return Boolean(value)
}

function same(left, right) {
  if (Array.isArray(left) && Array.isArray(right)) {
    return left.length === right.length && left.every((item, index) => same(item, right[index]))
  }
  // Python's False == 0 and True == 1; an empty field reads as False.
  const norm = (value) => (value === null || value === false ? 0 : value === true ? 1 : value)
  return norm(left) === norm(right)
}

// Whether a list holds a value, or a text a piece of text (`in`).
function isAmong(value, list) {
  return Array.isArray(list) ? list.some((item) => same(item, value)) : String(list ?? '').includes(String(value))
}

// How a day and a moment look as the server writes them.
const LOOKS = { date: /^\d{4}-\d{2}-\d{2}$/u, datetime: /^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}(?:\.\d+)?$/u }
// Which of the two a value looks like; '' for neither.
const momentKind = (value) => Object.keys(LOOKS).find((kind) => typeof value === 'string' && LOOKS[kind].test(value)) || ''

// One side of a comparison as it is meant beside the other: next to a day or a moment, 'today +7d' is the one it names, and
// a day next to a moment is when it begins on the person's clock. Anything else is what it is.
function besideOther(value, other) {
  const kind = momentKind(other)
  if (kind === 'datetime' && momentKind(value) === 'date') {
    return valueOfFace(faceOfValue(value), kind)
  }
  return (kind && typeof value === 'string' && relativeMoment(value, kind)) || value
}

// What each sign of a comparison asks of its two sides. An empty day is neither before nor after another.
const COMPARISONS = {
  '==': same,
  '!=': (left, right) => !same(left, right),
  '<=': (left, right) => left <= right,
  '>=': (left, right) => left >= right,
  '<': (left, right) => left < right,
  '>': (left, right) => left > right,
}

// Brackets inside brackets are read by the reader calling itself; past this many it refuses,
// before a text made of a hundred thousand brackets runs the stack out. No view needs more.
const DEEPEST = 100

// Reads one expression from its start to its end, each method one kind of part: they call each other as the parts stand in
// each other. `strict`: a name that is not among the values is an error, not an empty value.
class ExpressionReader {
  #source

  #values

  #strict

  #tokens

  #at = 0

  #depth = 0

  constructor(source, values, strict) {
    this.#source = source
    this.#values = values
    this.#strict = strict
    this.#tokens = tokenize(String(source))
  }

  whole() {
    const result = this.#or()
    if (this.#at !== this.#tokens.length) {
      throw new Error(`"${this.#source}": there is more after the expression`)
    }
    return result
  }

  #peek(value) {
    const token = this.#tokens[this.#at]
    return Boolean(token) && token.kind === 'op' && token.value === value
  }

  #take(value) {
    if (this.#peek(value)) {
      this.#at += 1
      return true
    }
    return false
  }

  // A name, or .get('key') of one. Only what the values themselves hold: a name like "constructor" is not taken from what every
  // object has.
  #named(name) {
    const parts = name.split('.')
    const asks = this.#peek('(') && parts.length > 1 && parts[parts.length - 1] === 'get' ? parts.pop() : ''
    const bOwn = hasIn(this.#values, parts[0])
    if (!bOwn && Object.hasOwn(EVERYWHERE, name)) {
      return EVERYWHERE[name]()
    }
    if (this.#strict && !bOwn) {
      throw new Error(`"${this.#source}": ${parts[0]} is not known here`)
    }
    let value = this.#values
    for (const part of parts) {
      value = hasIn(value, part) ? value[part] : null
    }
    if (asks) {
      const given = [].concat(this.#atom())
      return hasIn(value, String(given[0])) ? plain(value[given[0]]) : plain(given[1])
    }
    return plain(value)
  }

  // What stands in {} after the first of them: keys with their values.
  #keyed() {
    const out = {}
    while (!this.#take('}')) {
      const key = String(this.#atom())
      if (!this.#take(':')) {
        throw new Error(`"${this.#source}": : is missing`)
      }
      // review: keys that mean something to JavaScript itself (__proto__), and braces in braces, which are not counted as brackets are
      out[key] = this.#or()
      if (!this.#take(',') && !this.#peek('}')) {
        throw new Error(`"${this.#source}": } is missing`)
      }
    }
    return out
  }

  // What stands in () or [] after the first of them: a list, or in () one value alone.
  #bracketed(open) {
    this.#depth += 1
    if (this.#depth > DEEPEST) {
      throw new Error(`"${String(this.#source).slice(0, 40)}...": it is nested too deep`)
    }
    const close = open === '(' ? ')' : ']'
    const items = []
    let bList = open === '['
    while (!this.#take(close)) {
      items.push(this.#or())
      if (this.#take(',')) {
        bList = true
      } else if (!this.#peek(close)) {
        throw new Error(`"${this.#source}": ${close} is missing`)
      }
    }
    this.#depth -= 1
    return bList || items.length !== 1 ? items : items[0]
  }

  #atom() {
    const token = this.#tokens[this.#at]
    this.#at += 1
    if (!token) {
      throw new Error(`"${this.#source}" ends too soon`)
    }
    if (token.kind === 'value') {
      return token.value
    }
    if (token.kind === 'name') {
      return this.#named(token.value)
    }
    if (token.value === '-') {
      return -this.#atom()
    }
    if (token.value === '{') {
      return this.#keyed()
    }
    if (token.value === '(' || token.value === '[') {
      return this.#bracketed(token.value)
    }
    throw new Error(`"${this.#source}": ${token.value} is not expected there`)
  }

  #comparison() {
    let left = this.#atom()
    for (;;) {
      const sign = Object.keys(COMPARISONS).find((one) => this.#take(one))
      if (sign) {
        const right = this.#atom()
        left = COMPARISONS[sign](besideOther(left, right), besideOther(right, left))
      } else if (this.#take('in')) {
        left = isAmong(left, this.#atom())
      } else if (this.#peek('not') && this.#tokens[this.#at + 1] && this.#tokens[this.#at + 1].value === 'in') {
        this.#at += 2
        left = !isAmong(left, this.#atom())
      } else {
        return left
      }
    }
  }

  // "not not not x": counted, not read by calling itself once per word.
  #not() {
    let count = 0
    while (this.#take('not')) {
      count += 1
    }
    const value = this.#comparison()
    return count === 0 ? value : count % 2 === 1 ? !truthy(value) : truthy(value)
  }

  #and() {
    let left = this.#not()
    while (this.#take('and')) {
      const right = this.#not()
      left = truthy(left) ? right : left
    }
    return left
  }

  #or() {
    let left = this.#and()
    while (this.#take('or')) {
      const right = this.#and()
      left = truthy(left) ? left : right
    }
    return left
  }
}

// The names an expression asks for, each up to its first point; for `parent` the ones after it are asked of the record its
// lines are of: { own, parent }. Of what cannot be read, none.
export function namesAsked(source) {
  try {
    const names = tokenize(String(source))
      .filter((token) => token.kind === 'name')
      .map((token) => token.value.split('.'))
    return {
      own: names.map(([first]) => first).filter((name) => name !== 'parent'),
      parent: names.filter(([first, second]) => first === 'parent' && second).map(([, second]) => second),
    }
  } catch {
    return { own: [], parent: [] }
  }
}

export const evaluate = (source, values = {}, strict = false) => new ExpressionReader(source, values, strict).whole()

// Whether an attribute like invisible="..." holds for a record. Missing: false.
export function holds(expression, values) {
  if (expression === undefined || expression === null || expression === '') {
    return false
  }
  try {
    // review: whether a condition that cannot be read should be false for each use: hidden and readonly leave the field shown and open
    return truthy(evaluate(expression, values))
  } catch {
    return false
  }
}

// What an attribute written in Python says (a domain, a context, options), with the names it may
// use; `otherwise` where it is missing or cannot be read.
export function written(text, names, otherwise) {
  if (!text) {
    return otherwise
  }
  try {
    return evaluate(text, names, true)
  } catch {
    return otherwise
  }
}

// The domain that says what may be chosen in a link, with the days it names ('today -7d') worked out: no conditions where it
// is missing or cannot be read.
export function writtenDomain(text, names) {
  const domain = written(text, names, [])
  return Array.isArray(domain) ? datedAsDays(domain) : domain || [] // the name of a field that is empty says nothing
}
