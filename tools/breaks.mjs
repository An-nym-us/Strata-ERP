// The ways a piece of C++ can be broken on purpose, and the source with all of them built in, each
// switched on by its number while the program runs. tools/noticed.mjs uses it to learn whether a
// test notices. The code is read with its comments and texts blanked out, by brackets and not by a
// compiler: a break that does not compile is dropped later, so reading too much does no harm.
//
// The breaks, in what a person would call them:
//   a condition that is always so, or never; one part of an `a && b` or `a || b` left out;
//   `<` for `<=` and the other way round, which is where a limit is off by one;
//   a call, an assignment or a throw that is left out; `return true` for `return false`.

// Where `word` ends when it stands at or after `from`, or the end of the text.
const endOf = (text, word, from) => (text.indexOf(word, from) < 0 ? text.length : text.indexOf(word, from) + word.length)

// Where the line of `at` ends, before its line break; and a preprocessor line with those it goes on in.
const lineEnd = (text, at) => (text.indexOf('\n', at) < 0 ? text.length : text.indexOf('\n', at))
function directiveEnd(text, at) {
  let end = at
  do {
    end = lineEnd(text, end + 1)
  } while (text[end - 1] === '\\' && end < text.length)
  return end
}

// Where the text or character that opens at `at` has its closing quote; a line break ends one that was never closed.
function quoteEnd(text, at) {
  let end = at + 1
  while (end < text.length && text[end] !== text[at] && text[end] !== '\n') {
    end += text[end] === '\\' ? 2 : 1
  }
  return end
}

// What at `at` is not code: { from, to: what becomes spaces, end: where reading goes on, isText }, or null. `fresh`: only spaces
// stand before it on its line.
function notCode(text, at, fresh) {
  const two = text.slice(at, at + 2)
  if (two === '//' || two === '/*') {
    const end = two === '//' ? lineEnd(text, at) : endOf(text, '*/', at + 2)
    return { from: at, to: end, end, isText: false }
  }
  const raw = /^R"([^\s()\\]{0,16})\(/u.exec(text.slice(at, at + 20))
  const before = text[at - 1] || ' '
  if (raw && !/\w/u.test(before)) {
    const end = endOf(text, `)${raw[1]}"`, at)
    return { from: at + 2, to: end - 1, end, isText: true }
  }
  if (text[at] === '"' || (text[at] === "'" && !/[0-9a-fA-F]/u.test(before))) {
    const end = quoteEnd(text, at)
    return { from: at + 1, to: end, end: end + 1, isText: true }
  }
  if (text[at] === '#' && fresh) {
    const end = directiveEnd(text, at)
    return { from: at, to: end, end, isText: false }
  }
  return null
}

// The text with comments, and unless `keepTexts` the insides of strings, as spaces: every character
// keeps its place. Preprocessor lines go too.
export function blank(text, keepTexts = false) {
  const out = text.split('')
  let at = 0
  let fresh = true // only spaces since the line began
  while (at < text.length) {
    const found = notCode(text, at, fresh)
    if (found) {
      const to = found.isText && keepTexts ? found.from : found.to
      for (let here = found.from; here < to; here += 1) {
        out[here] = out[here] === '\n' ? '\n' : ' '
      }
      fresh &&= !found.isText
      at = found.end
    } else {
      fresh = text[at] === '\n' || (fresh && /\s/u.test(text[at]))
      at += 1
    }
  }
  return out.join('')
}

const closing = { '(': ')', '[': ']', '{': '}' }

// Where the bracket opened at `at` closes; the end of the text when it does not.
function closeOf(code, at) {
  let depth = 0
  for (let here = at; here < code.length; here += 1) {
    if (closing[code[here]]) {
      depth += 1
    } else if (')]}'.includes(code[here])) {
      depth -= 1
      if (depth === 0) {
        return here
      }
    }
  }
  return code.length
}

// Where `word` stands between `from` and `to` outside every bracket.
function outside(code, from, to, word) {
  const found = []
  for (let at = from; at < to; at += 1) {
    if (closing[code[at]]) {
      at = closeOf(code, at)
    } else if (code.startsWith(word, at)) {
      found.push(at)
      at += word.length - 1
    }
  }
  return found
}

// A whole condition made always so, and never.
const both = (from, to) => [
  { from, to, put: 'true', what: 'always so' },
  { from, to, put: 'false', what: 'never so' },
]

// The breaks of one true-or-false expression, as { from, to, put, what } with the piece to replace.
function ofCondition(code, start, end, whole = true) {
  const said = code.slice(start, end)
  const from = start + (said.length - said.trimStart().length)
  const to = Math.max(from, start + said.trimEnd().length)
  if (from >= to || outside(code, from, to, ' ? ').length) {
    return whole && from < to ? both(from, to) : []
  }
  for (const [sign, none] of [
    ['||', 'false'],
    ['&&', 'true'],
  ]) {
    const signs = outside(code, from, to, sign)
    if (signs.length) {
      const cuts = [from, ...signs.map((at) => at + 2), to]
      const breaks = whole ? [{ from, to, put: none === 'true' ? 'false' : 'true', what: none === 'true' ? 'never so' : 'always so' }] : []
      for (let part = 0; part + 1 < cuts.length; part += 1) {
        const last = part + 2 < cuts.length ? cuts[part + 1] - 2 : to
        breaks.push({ from: cuts[part], to: last, put: ` ${none} `, what: 'without' }, ...ofCondition(code, cuts[part], last, false))
      }
      return breaks
    }
  }
  const inner = /^!?\(/u.exec(code.slice(from, from + 2))
  if (inner) {
    const open = from + inner[0].length - 1
    if (closeOf(code, open) === to - 1) {
      return [...(whole ? both(from, to) : []), ...ofCondition(code, open + 1, to - 1, false)]
    }
  }
  const breaks = whole ? both(from, to) : []
  for (const [sign, other] of [
    [' < ', ' <= '],
    [' > ', ' >= '],
    [' <= ', ' < '],
    [' >= ', ' > '],
  ]) {
    for (const at of outside(code, from, to, sign)) {
      breaks.push({ from: at, to: at + sign.length, put: other, what: `${sign.trim()} as ${other.trim()}` })
    }
  }
  return breaks
}

// Calls that change nothing a test could see: room set aside, words printed for a person.
const unseen = /\.(reserve|shrink_to_fit)\(|^std::c(out|err)\b|^std::(fprintf|printf|fflush)\b|^fprintf\b|^OutputDebugString/u

// Every break of a file: { line, what, text, at, to, kind: 'when' | 'skip' | 'value', instead }. `at` to `to` is the
// piece of the source it belongs to; for 'when' `instead` is the condition to use in its place.
export function breaksOf(text) {
  const code = blank(text)
  const plain = blank(text, true)
  const lineAt = (at) => code.slice(0, at).split('\n').length
  const tidy = (from, to) => plain.slice(from, to).replace(/\s+/gu, ' ').trim()
  const found = []
  const addCondition = (from, to) => {
    for (const one of ofCondition(code, from, to)) {
      const instead = `${tidy(from, one.from)} ${one.put} ${tidy(one.to, to)}`.trim()
      const what = one.what === 'without' ? `without "${tidy(one.from, one.to)}"` : one.what
      found.push({ line: lineAt(one.from + (plain.slice(one.from).match(/^\s*/u)?.[0].length || 0)), what, text: tidy(from, to), at: from, to, kind: 'when', instead })
    }
  }

  // Whether the value there is a yes or a no, by the signs outside its brackets: `A < B`, `!A`. Not
  // `A < B ? -1 : 1`, nor `Pick(A == B)`: made into a yes or no, those would be something else.
  function yesOrNo(from, to) {
    const none = (word) => !outside(code, from, to, word).length
    return none(' ? ') && none(', ') && (code[from] === '!' || [' == ', ' != ', ' < ', ' > ', ' <= ', ' >= ', ' && ', ' || '].some((sign) => !none(sign)))
  }

  // Adds the breaks of the statement that stands there.
  function addStatement(from, to) {
    const said = code.slice(from, to)
    const returned = /^return (.+)$/su.exec(said)
    if (returned) {
      const value = returned[1].trim()
      if (value === 'true' || value === 'false') {
        const other = value === 'true' ? 'false' : 'true'
        found.push({ line: lineAt(from), what: `return ${other}`, text: tidy(from, to), at: from + 7, to, kind: 'when', instead: other })
      } else if (yesOrNo(from + 7, to)) {
        addCondition(from + 7, to)
      }
      return
    }
    const set = /^(?:(?:const )?bool \w+|[\w.>-]*\bb[A-Z]\w*) = /u.exec(said)
    if (set && yesOrNo(from + set[0].length, to)) {
      const [comma] = outside(code, from + set[0].length, to, ',') // `bool bOne = ..., bOther = ...;`: the first
      addCondition(from + set[0].length, comma ?? to)
      return
    }
    if (/^(if|for|while|else|do|switch|case|default|using|typedef|static|const|constexpr|auto|class|struct|template|public|private|protected|friend|goto|extern|return|virtual|inline|explicit|delete|STRATA_\w+)\b/u.test(said) || unseen.test(said)) {
      return
    }
    const head = /^(?:\+\+|--|\*|\()*[\w:~]+(?:<[^;=()]*>)?/u.exec(said)
    if (!head) {
      return
    }
    const rest = said.slice(head[0].length)
    const [word] = head
    const runs = /^(break|continue|throw)$/u.test(word) || /^\s*(\(|\.|->|\[|\)|=[^=]|[+\-*/|&^%]=|\+\+|--|<<=|>>=)/u.test(rest) || /^(\+\+|--)/u.test(word)
    // `Type Name(...)`, `Type Name = ...`: something is declared, and what follows needs it.
    if (runs && !/^\s+[A-Za-z_]/u.test(word === 'throw' ? '' : rest)) {
      found.push({ line: lineAt(from), what: 'left out', text: tidy(from, to), at: from, to: to + 1, kind: 'skip' })
    }
  }

  for (const start of code.matchAll(/\b(?:if|while) \(/gu)) {
    const open = start.index + start[0].length - 1
    const close = closeOf(code, open)
    const last = outside(code, open + 1, close, ';').pop()
    const from = last === undefined ? open + 1 : last + 1
    const declares = /^\s*(const\s+)?[\w:]+(<.*>)?[\s*&]+(const\s+)?(\w+|\[[^\]]*\])\s*=[^=]/su.test(code.slice(from, close))
    if (!declares && start[0].startsWith('if')) {
      addCondition(from, close)
    }
  }

  // Statements: pieces that end with ';' directly inside a function's braces.
  const scopes = [] // true: code runs here
  let began = 0
  for (let at = 0; at < code.length; at += 1) {
    const here = code[at]
    if (here === '(' || here === '[') {
      // A bracket can hold a lambda, whose statements count as well.
      continue
    }
    if (here === '{') {
      // What stands before the brace, since the last brace or semicolon. A ')' in it: a function, a condition or a loop; a ']' with
      // only words of a lambda, or its type, after it: a lambda without arguments.
      const head = code.slice(began, at)
      const names = /\b(namespace|struct|class|union|enum|extern)\b/u.test(head) && !/\)(const|noexcept|override|\s)*$/u.test(head)
      scopes.push(!names && (head.includes(')') || /\](const|noexcept|override|mutable|\s)*((->|:).*)?$/su.test(head) || /\b(else|do|try)\s*$/u.test(head) || !head.trim()))
      began = at + 1
    } else if (here === '}') {
      scopes.pop()
      began = at + 1
    } else if (here === ';') {
      const from = began + (code.slice(began, at).match(/^\s*/u)?.[0].length || 0)
      began = at + 1
      if (scopes[scopes.length - 1]) {
        addStatement(from, at)
      }
    }
  }

  return found.sort((a, b) => a.at - b.at)
}

// The lines that can be broken in several ways and whose "// untested:" names none of them: the reason is then taken for each,
// also for the one that leaves out a right or a lock (542). As noticed.mjs reads it: on the line, else on the one above.
export function marksTooWide(text) {
  const lines = text.split('\n')
  const ways = new Map()
  for (const { line, what } of breaksOf(text)) {
    ways.set(line, [...(ways.get(line) || []), what])
  }
  const bare = (line) => /\/\/ untested: \S/u.test(lines[line - 1]) || /^\s*\/\/ untested: \S/u.test(lines[line - 2] || '')
  return [...ways].filter(([line, whats]) => whats.length > 1 && bare(line)).map(([line, whats]) => ({ line, whats }))
}

// The numbers of the lines of code, of those in `lines` (null: of all), that hold nothing `breaks` changes: declarations, texts, calls.
export function withoutBreak(text, breaks, lines) {
  const broken = new Set(breaks.map((one) => one.line))
  return blank(text).split('\n').flatMap((line, at) => (/\w/u.test(line) && !/^\s*#/u.test(line) && (!lines || lines.has(at + 1)) && !broken.has(at + 1) ? [at + 1] : []))
}

// The source with `breaks` (each with its number `id`) built in, every line where it was. A break
// is switched on by StrataBreak(id), from the header noticed.mjs puts in front of every file.
export function withBreaks(text, breaks) {
  const opening = new Map() // place -> texts to insert there
  const ending = new Map()
  const groups = new Map()
  for (const one of breaks) {
    const key = `${one.at}:${one.to}:${one.kind}`
    groups.set(key, [...(groups.get(key) || []), one])
  }
  // Outer pieces open first and close last.
  for (const group of [...groups.values()].sort((a, b) => a[0].at - b[0].at || b[0].to - a[0].to)) {
    const [{ at, to, kind }] = group
    const before = kind === 'skip' ? group.map((one) => `if (!StrataBreak(${one.id})) { `).join('') : `(${group.map((one) => `StrataBreak(${one.id}) ? static_cast<bool>(${one.instead}) : `).join('')}static_cast<bool>(`
    const after = kind === 'skip' ? ' }'.repeat(group.length) : '))'
    opening.set(at, (opening.get(at) || '') + before)
    ending.set(to, after + (ending.get(to) || ''))
  }
  let out = ''
  let last = 0
  for (const at of [...new Set([...opening.keys(), ...ending.keys()])].sort((a, b) => a - b)) {
    out += text.slice(last, at) + (ending.get(at) || '') + (opening.get(at) || '')
    last = at
  }
  return out + text.slice(last)
}

// The lines that are only built on Linux: what stands under the `#else` of a question for Windows, or under one for what is not
// Windows. The breaks are built in on Windows, so no test there can pass by them; they are counted and said.
export function linuxLines(text) {
  const lines = new Set()
  const open = [] // of each #if around this line: whether it asks about Windows, and whether this is the part for others
  for (const [at, line] of text.split('\n').entries()) {
    const [, word, what = ''] = /^\s*#\s*(if|ifdef|ifndef|else|endif)\b(.*)/u.exec(line) ?? []
    if (word === 'endif') {
      open.pop()
    } else if (word === 'else') {
      open.at(-1).others = !open.at(-1).others
    } else if (word) {
      open.push({ windows: /\b_WIN32\b/u.test(what), others: word === 'ifndef' || /!\s*defined\b/u.test(what) })
    } else if (open.some((one) => one.windows && one.others)) {
      lines.add(at + 1)
    }
  }
  return lines
}

// The breaks a small piece of code must give; check.mjs shows with it that the reading still works.
export function probe() {
  const code = `bool F(int A)
{
\tif (A < 3 && G("x;"))
\t{ // if (never)
\t\tH(A);
\t\treturn true;
\t}
\tconst int B = A;
\treturn A > 1 ? B : 2;
}`
  const wanted = ['3 never so', '3 without "A < 3"', '3 < as <=', '3 without "G("x;")"', '5 left out', '6 return false']
  const got = breaksOf(code).map((one, id) => ({ ...one, id }))
  const said = got.map((one) => `${one.line} ${one.what}`)
  const built = withBreaks(code, got)
  const problems = wanted.filter((one) => !said.includes(one)).map((one) => `the breaks of the probe lack: ${one}`)
  problems.push(...said.filter((one) => !wanted.includes(one)).map((one) => `the breaks of the probe have one too many: ${one}`))
  if (built.split('\n').length !== code.split('\n').length || !built.includes('return A > 1 ? B : 2;')) {
    problems.push('the probe with its breaks built in is not the same code, line by line')
  }
  return problems
}

// Whether a file is asked about: the code that ships. The command line belongs to it (579): strata_tests does not link it, but
// tests start strata itself, and a program a test starts has the same breaks on and notes what it passes by. Apps' declarations
// (fields, rules, rights) are also watched by the snapshots and by the checks made from the lists
// (tests/whole/SnapshotTests.cpp, tests/whole/EveryModelTests.cpp).
const apart = {
  'apps/trade_demo/TradeDemo.cpp': 'made-up records to look at: how much of what is ordered is of no matter',
  'apps/project_demo/ProjectDemo.cpp': 'made-up records to look at: which task falls in which stage is a throw of dice',
}
export const isWatched = (file) => /^(src|include\/Strata|apps)\/.*\.(h|cpp)$/u.test(file) && !apart[file]

// The names of the tests in a file of tests that hold one of these lines (1 for the first); all of them where `lines` is null.
export function testsAt(text, lines) {
  const names = new Set()
  let name = null
  text.split('\n').forEach((line, at) => {
    const begun = /^\t+Run\("((?:[^"\\]|\\.)*)"/u.exec(line)
    name = begun ? begun[1].replace(/\\(.)/gu, '$1') : name
    if (name && (!lines || lines.has(at + 1))) {
      names.add(name)
    }
  })
  return names
}
