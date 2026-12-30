// Words with their looks as pages keep them, and what is done to them. They are a list of runs, one after the other: { t: 'words' }, and
// of what is said about them b (bold), i (slanted), u (underlined), s (struck out), m (marked), size, colour, to (a link) and new_tab.
// `begins` in a run says that a new line begins with it: 'dot' or 'number', one of a list, or 'words' behind a list (Pieces.h). A break
// in a line is a "\n". Places are counted in the letters of plain(runs). Nothing here knows of a browser or of Vue.
export const LOOKS_OF_RUNS = ['b', 'i', 'm', 'u', 's', 'size', 'colour', 'to', 'new_tab']
// What a run says of its size and of its colour, and how a class of the page says it: words-large, in-main.
export const SIZES = ['small', 'large', 'larger', 'largest']
export const COLOURS = ['main', 'second', 'spark']

export const isList = (begins) => begins === 'dot' || begins === 'number'
const wordsOf = (runs) => runs.map((run) => run.t).join('')
// All words without looks. A line stands in a row of its own.
export const plain = (runs) => (runs || []).map((run, nth) => (run.begins && nth > 0 ? `\n${run.t}` : run.t)).join('')

// The looks two runs have in common.
const shared = (one, other) => Object.fromEntries(LOOKS_OF_RUNS.filter((key) => one?.[key] && one[key] === other?.[key]).map((key) => [key, one[key]]))
const isAlike = (one, other) => LOOKS_OF_RUNS.every((key) => (one[key] || '') === (other[key] || ''))

// ---- lines ----

// The lines: [{ begins, runs }], '' for words that no line begins.
export function linesOf(runs) {
  const lines = []
  for (const { begins = '', ...run } of runs) {
    if (begins || !lines.length) {
      lines.push({ begins, runs: [] })
    }
    lines.at(-1).runs.push(run)
  }
  return lines
}
// Runs of one line, neighbours that say the same as one and none without letters.
function merged(runs) {
  const out = []
  for (const run of runs.filter(({ t }) => t)) {
    const last = out.at(-1)
    if (last && isAlike(last, run)) {
      last.t += run.t
    } else {
      out.push({ t: run.t, ...shared(run, run) })
    }
  }
  return out
}
// Lines as runs again. Words behind words are rows of one line, so that a line of words only ever begins behind a list.
function runsOf(lines) {
  const out = []
  for (const { begins, runs } of lines) {
    const before = out.at(-1)
    if (isList(begins) || !before || isList(before.begins)) {
      out.push({ begins: isList(begins) ? begins : before ? 'words' : '', runs: [...runs] })
    } else {
      before.runs.push({ ...shared(before.runs.at(-1), runs[0]), t: '\n' }, ...runs)
    }
  }
  const said = out.flatMap(({ begins, runs }) => {
    const [first = { t: '' }, ...rest] = merged(runs)
    return [begins ? { ...first, begins } : first, ...rest]
  })
  return said.length === 1 && !said[0].t && !said[0].begins ? [] : said
}

// The same said as shortly as it can be: neighbours that say the same are one. Lines without letters stay.
export const joined = (runs) => runsOf(linesOf(runs))
// As a page keeps them: a line that says nothing is none.
export const withoutEmpty = (runs) => runsOf(linesOf(runs).filter((line) => wordsOf(line.runs)))
// Lines as rows, for a heading.
export const withoutLists = (runs) => runsOf(linesOf(runs).map((line) => ({ ...line, begins: 'words' })))

// ---- rows ----

// What can become a line of a list: { begins, runs, start, end }. Words have one for each of their rows, a line of a list is one.
function rowsOf(runs) {
  const inRows = (line) => {
    const rows = [{ begins: line.begins, runs: [] }]
    for (const run of line.runs) {
      const [first, ...others] = run.t.split('\n')
      rows.at(-1).runs.push({ ...run, t: first })
      rows.push(...others.map((t) => ({ begins: 'words', runs: [{ ...run, t }] })))
    }
    return rows
  }
  let next = 0
  return linesOf(runs.length ? runs : [{ t: '' }]).flatMap((line) => (isList(line.begins) ? [line] : inRows(line))).map((row) => {
    const start = next
    const end = start + wordsOf(row.runs).length
    next = end + 1 // behind the break
    return { ...row, start, end }
  })
}
// Whether some of a row is among these letters. One that only borders on them is not.
const isTouched = ({ start, end }, from, to) => (from === to || start === end ? start <= to && end >= from : start < to && end > from)

// ---- some of the letters ----

// Whether a place is in the middle of a letter of two units, as a smiley is.
const isWithin = (text, at) => text.codePointAt(at - 1) > 0xffff

// The runs before a place and those behind it. What says that a line begins there stays before it.
function split(runs, at) {
  const [before, behind] = [[], []]
  let left = at
  runs.forEach((run, nth) => {
    const room = left - (run.begins && nth > 0 ? 1 : 0)
    if (behind.length || room < 0 || (room === 0 && !run.begins)) {
      behind.push(run)
    } else {
      before.push({ ...run, t: run.t.slice(0, room) })
      left = room - run.t.length
      if (left < 0) {
        behind.push({ ...shared(run, run), t: run.t.slice(room) })
      }
    }
  })
  return [before, behind]
}
// Three lists of runs: before the letters from one place to another, these, and behind them. No letter is cut in two.
export function cutAt(runs, from, to) {
  const text = plain(runs)
  const [rest, behind] = split(runs, isWithin(text, to) ? to + 1 : to)
  return [...split(rest, isWithin(text, from) ? from - 1 : from), behind]
}

// These letters with looks: { b: true, size: 'large' }; undefined takes one away.
export function dressed(runs, from, to, looks) {
  const [before, between, behind] = cutAt(runs, from, to)
  return joined([...before, ...between.map((run) => ({ ...run, ...looks })), ...behind])
}
// These letters without any look. Links stay, and so do lines.
export const undressed = (runs, from, to) => dressed(runs, from, to, Object.fromEntries(LOOKS_OF_RUNS.filter((key) => key !== 'to' && key !== 'new_tab').map((key) => [key, undefined])))

// The letter before a cursor, or behind it where a row begins: what is typed there will look like it.
function beside(runs, at) {
  const text = plain(runs)
  return at > 0 && text[at - 1] !== '\n' ? [at - 1, at] : [at, at + 1]
}
// The looks all of these letters have, and as `begins` the kind of list all of their lines are in.
export function looksIn(runs, from, to) {
  const [, between] = cutAt(runs, ...(from === to ? beside(runs, from) : [from, to]))
  const said = between.filter(({ t }) => t.replaceAll('\n', ''))
  const [first] = said
  const kinds = new Set(rowsOf(runs).filter((row) => isTouched(row, from, to)).map((row) => row.begins))
  const [begins] = kinds
  return { ...said.reduce((all, run) => shared(all, run), first || {}), ...(kinds.size === 1 && isList(begins) ? { begins } : {}) }
}

// ---- lists ----

// Has every line of these letters begin with 'dot' or 'number', or makes words of them again where all of them do already. A row
// without letters between others is no line.
export function linedUp(runs, from, to, beginning) {
  const rows = rowsOf(runs)
  const touched = rows.filter((row) => isTouched(row, from, to))
  const begins = touched.every((row) => row.begins === beginning) ? 'words' : beginning
  const isSaid = (row) => Boolean(wordsOf(row.runs).trim())
  const isAnySaid = touched.some(isSaid)
  return runsOf(rows.filter((row) => !touched.includes(row) || !isList(begins) || !isAnySaid || isSaid(row)).map((row) => (touched.includes(row) ? { ...row, begins } : row)))
}

// ---- others in their place ----

// Has the row behind the next break begin a line of words: the row before it has come into a list.
function wordsAgain(runs) {
  const nth = runs.findIndex((run) => run.begins || run.t.includes('\n'))
  const run = runs[nth]
  if (!run || run.begins) {
    return runs
  }
  const at = run.t.indexOf('\n')
  return runs.toSpliced(nth, 1, { ...run, t: run.t.slice(0, at) }, { ...run, t: run.t.slice(at + 1), begins: 'words' })
}
// Puts `others` in the place of these letters: { runs, at }, the place behind them. Where those bring lines of another kind, the words
// behind them begin a line of the kind they were in.
export function replaced(runs, from, to, others) {
  const [before, between, rest] = cutAt(runs, from, to)
  const kindOf = (all) => all.findLast((run) => run.begins)?.begins || 'words'
  const kind = kindOf([...before, ...between]) // of the line the words behind stand in
  const behind = kind === 'words' && isList(kindOf(before)) ? wordsAgain(rest) : rest
  if (others[0]?.begins && before.length && plain(others)) {
    const last = before.at(-1)
    before[before.length - 1] = { ...last, t: last.t.replace(/\n$/u, '') } // the row the cursor stood in had no words yet
    if (last.begins && !last.t) {
      before.pop()
    }
  }
  if (others.some((run) => run.begins) && behind.length && !behind[0].begins && kindOf(others) !== kind) {
    behind[0] = { ...behind[0], t: behind[0].t.replace(/^\n/u, ''), begins: kind }
  }
  const next = joined([...before, ...others, ...behind])
  return { runs: next, at: plain(next).length - plain(behind).length - (behind[0]?.begins ? 1 : 0) }
}

// ---- what is around the cursor ----

// Where the word at this place begins and ends, as [from, to]; null where there is none.
export function wordAround(text, at) {
  const start = text.lastIndexOf('\n', at - 1) + 1
  const [row] = text.slice(start).split('\n', 1)
  const found = Intl.Segmenter ? [...new Intl.Segmenter(undefined, { granularity: 'word' }).segment(row)].filter((one) => one.isWordLike).map(({ index, segment }) => [index, segment]) : [...row.matchAll(/\S+/gu)].map((one) => [one.index, one[0]])
  const around = found.map(([index, word]) => [start + index, start + index + word.length]).findLast(([from, to]) => from <= at && to >= at)
  return around || null
}
// Where the link at this place begins and ends, whatever looks its words have; null where there is none.
export function linkAround(runs, at) {
  let end = 0
  let found = null
  for (const [nth, run] of runs.entries()) {
    const start = end + (run.begins && nth > 0 ? 1 : 0)
    end = start + run.t.length
    if (run.to && found?.to === run.to && found.end === start) {
      found.end = end
    } else if (!found || found.end < at) {
      found = run.to && start <= at ? { to: run.to, start, end } : null
    }
  }
  return found && found.end >= at ? [found.start, found.end] : null
}
