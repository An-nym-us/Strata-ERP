// The lines of a form: steps, and questions that are asked only after a certain answer to an earlier one. What the panel
// (QuestionRule.vue), the list and the check before publishing know of them; the server decides by the same rules
// (FormRules.cpp). A question that others wait for has a `key`; they say `if_key`, `if_how` and `if_what`.
import { t } from 'studio-kit'

export const MOST_STEPS = 10
export const isStep = (line) => line.kind === 'step'
export const nameOfLine = (line, at) => line.title || (isStep(line) ? t('A step without a name') : t('Number {0}', at + 1))

// The lines of what can be chosen, a blank one as '': without the blanks a browser takes away. Blank is what the server takes
// for it: a space, and every control character but those above 0x7f.
const BLANKS = /(?:(?![\u0080-\u009f])[\p{Cc} ])+/u
const choiceLines = (line) => (line.choices || '').split('\n').map((one) => one.split(BLANKS).filter(Boolean).join(' '))
export const choicesOf = (line) => choiceLines(line).filter(Boolean)
const isChosen = (line) => line.kind === 'one' || line.kind === 'many'
const asksForWords = (how) => how === 'is' || how === 'not'

// What a question can wait for in the answer to `other`: [[how, in words], ...].
export function waysOf(other) {
  if (other.kind === 'yes') {
    return [['is', t('It is ticked')], ['not', t('It is not ticked')]]
  }
  const words = isChosen(other) && choicesOf(other).length ? [['is', t('The answer is')], ['not', t('The answer is not')]] : []
  return [...words, ['any', t('There is an answer')], ['none', t('There is no answer')]]
}
// The answers a question can wait for, where `how` asks for one of them.
export const answersOf = (other, how) => (isChosen(other) && asksForWords(how) ? choicesOf(other) : [])

const isKnown = (other, how, what) => !asksForWords(how) || (other.kind === 'yes' ? what === 'yes' : answersOf(other, how).includes(what))
// The rule of a line, or null where it is always asked. `works`: false where nobody can give that answer.
export function ruleOf(lines, at) {
  const { if_key: key, if_how: how, if_what: what = '' } = lines[at]
  if (!key) {
    return null
  }
  const other = lines.slice(0, at).find((line) => line.key === key && !isStep(line))
  return { other, how: how || 'is', what, works: Boolean(other) && isKnown(other, how || 'is', what) }
}

// The lines with another rule for one of them: `other` is the place of the question it waits for, below 0 for none. `key` is
// what that one is called from now on where it has no name yet.
export function withRule(lines, at, { other, how, what }, key) {
  const next = [...lines]
  const line = { ...lines[at] }
  for (const part of ['if_key', 'if_how', 'if_what']) {
    delete line[part]
  }
  next[at] = line
  if (other >= 0) {
    next[other] = { ...lines[other], key: lines[other].key || key }
    next[at] = { ...line, if_key: next[other].key, if_how: how }
    if (asksForWords(how)) {
      next[at].if_what = lines[other].kind === 'yes' ? 'yes' : what
    }
  }
  return next
}

// When a line is asked, in words; '' for always.
export function sentenceOf(lines, at) {
  const rule = ruleOf(lines, at)
  if (!rule) {
    return ''
  }
  if (!rule.works) {
    return t('Waits for an answer that is not there any more')
  }
  const { other, how, what } = rule
  const [title, isNot] = [nameOfLine(other, lines.indexOf(other)), how === 'not' || how === 'none']
  if (other.kind === 'yes') {
    return isNot ? t('Only if "{0}" is not ticked', title) : t('Only if "{0}" is ticked', title)
  }
  if (asksForWords(how)) {
    return isNot ? t('Only if "{0}" is not "{1}"', title, what) : t('Only if "{0}" is "{1}"', title, what)
  }
  return isNot ? t('Only if "{0}" has no answer', title) : t('Only if "{0}" has an answer', title)
}

// Where the choice of each rule stood after the last change, by the place of its line. While one is typed anew it can read like
// another, or like nothing, for some letters: its words alone do not tell then which one is meant.
const places = []

// Where the choice at `place` stands after the choices were changed, below 0 where it is gone. A line typed in keeps its place;
// where more changed at once, its words are looked for.
function placeAfter(place, choice, was, now) {
  const most = Math.min(was.length, now.length)
  let [above, below] = [0, 0]
  while (above < most && was[above] === now[above]) {
    above += 1
  }
  while (below < most && was.at(-1 - below) === now.at(-1 - below)) {
    below += 1
  }
  if (place >= 0 && place < above) {
    return place
  }
  if (place >= was.length - below) {
    return place + now.length - was.length
  }
  const isTypedIn = place >= 0 && was.length === now.length && was.length - above - below === 1
  return isTypedIn ? place : now.indexOf(choice)
}
// What a rule waits for after the choices of the question before it changed, and where that stands. It keeps the words it
// has for as long as the choice says nothing, or the same as another one.
function followChoice(choice, before, after, known) {
  const [was, now] = [choiceLines(before), choiceLines(after)]
  const isSame = known && known.what === choice && known.choices === before.choices
  const untouched = was.findIndex((line, nth) => line === choice && now[nth] === choice)
  const from = isSame ? known.place : untouched < 0 ? was.indexOf(choice) : untouched
  const place = placeAfter(from, choice, was, now)
  const isPlain = now[place] && now.indexOf(now[place]) === now.lastIndexOf(now[place])
  return { what: isPlain ? now[place] : choice, choices: after.choices, place }
}
// What is said of questions that are always asked from now on (`freed` of followRules).
export const freedWords = (freed) => t('What this waited for is not above it any more, so it is always asked now: {0}', freed.join(', '))

// Lines that were just changed, with rules that follow: to the new words of a choice, and away where the question they wait
// for is gone or stands below by now. `freed`: what those questions are called, which are always asked from now on.
export function followRules(before, after) {
  const freed = []
  const lines = after.map((line, at) => {
    const was = line.if_key && before.find((one) => one.key === line.if_key)
    if (!was) {
      return line
    }
    const other = after.slice(0, at).find((one) => one.key === line.if_key)
    if (!other) {
      freed.push(nameOfLine(line, at))
      return withRule(after, at, { other: -1 })[at]
    }
    if (!line.if_what || other.kind === 'yes') {
      return line
    }
    places[at] = followChoice(line.if_what, was, other, places[at])
    const { what } = places[at]
    return what === line.if_what ? line : { ...line, if_what: what }
  })
  return { lines, freed }
}
