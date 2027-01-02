// What ESLint says of the project's JavaScript and Vue files, by client/eslint.config.js, for the check "eslint" of check.mjs:
// one finding is enough to fail it, whatever ESLint calls it, and so is a comment that would hide one. Only the 78 rules of
// tools/lists/eslint-shown.txt are shown instead, by the owner's yes for each by name and for one release.
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, readFileSync } from 'node:fs'
import { join } from 'node:path'

import { root } from './lib.mjs'

const PROGRAM = join(root, 'client', 'node_modules', 'eslint', 'bin', 'eslint.js')
// What the last run found is kept by what is in each file, so that only what changed is read again.
const KEPT = join(root, 'client', 'node_modules', '.cache', 'eslint.json')
// Room for the answer: a hundred thousand findings are some sixty megabytes.
const MOST_BYTES = 512 * 1024 * 1024
// The rules that are only shown, the version of Strata the owner said it for, and what the 78 names they were asked about add
// up to: another name in the list, or one less, is not what they said yes to.
const SHOWN_LIST = 'tools/lists/eslint-shown.txt'
const SHOWN_IN = '1.6'
const SAID_YES_TO = 'ae081f3223d4ce44'

// The rules `list` (the text of eslint-shown.txt) lets be shown in `version`: { names, problems }. None in any other version,
// and none at all where the list is not the one the owner said yes to.
export function shownRules(list, version) {
  const names = list.split('\n').map((line) => line.trim()).filter((line) => line && !line.startsWith('#'))
  if (createHash('sha256').update(names.join('\n')).digest('hex').slice(0, SAID_YES_TO.length) !== SAID_YES_TO) {
    return { names: new Set(), problems: [`${SHOWN_LIST} is not the list of 78 rules the owner said yes to: no rule is shown without their written yes for it by name`] }
  }
  return { names: new Set(version === SHOWN_IN ? names : []), problems: [] }
}

// The places in `texts` ({ file, text }) where a comment asks ESLint to look away. In a template it would obey one, as
// "vue/comment-directive" is on like every other rule.
export function hushingComments(texts) {
  return texts.flatMap(({ file, text }) => text.split('\n').flatMap((line, at) => {
    const said = /eslint-(?:disable|enable)[\w-]*/u.exec(line)
    return said ? [`${file}:${at + 1} asks ESLint to look away (${said[0]}): mend what it says; only the owner lets a rule be silenced`] : []
  }))
}

// `answer`, what ESLint writes with --format json, in two: what stops the check, as such an answer again, and how many places
// the rules `shown` have. What has no rule, a file that cannot be read, stops.
export function withoutShown(answer, shown) {
  const stopping = answer.map((file) => ({ ...file, messages: file.messages.filter(({ ruleId }) => !shown.has(ruleId)) }))
  const count = (files) => files.reduce((sum, { messages }) => sum + messages.length, 0)
  return { stopping, count: count(stopping), places: count(answer) - count(stopping) }
}

// One line for each rule that found something, the fewest first: how often, and where the first is. A warning counts as an
// error does.
export function findingsByRule(answer) {
  const rules = new Map()
  for (const { filePath, messages } of answer) {
    const file = filePath.slice(root.length + 1).replaceAll('\\', '/')
    for (const { ruleId, line, message } of messages) {
      const name = ruleId || 'cannot be read'
      const known = rules.get(name) || { count: 0, first: `${file}:${line || 1} ${message.split('\n')[0]}` }
      known.count += 1
      rules.set(name, known)
    }
  }
  return [...rules].sort(([, one], [, other]) => one.count - other.count).map(([name, { count, first }]) => `${name} (${count}): ${first}`)
}

// Runs ESLint over everything its configuration names: { problems, count, files, shown: { rules, places } }, or { missing }
// where the packages are not installed.
export function lint() {
  if (!existsSync(PROGRAM)) {
    return { missing: 'client/node_modules has no eslint (npm ci in client/)' }
  }
  const run = spawnSync(process.execPath, [PROGRAM, '--config', 'client/eslint.config.js', '--format', 'json', '--cache', '--cache-strategy', 'content', '--cache-location', KEPT], { cwd: root, encoding: 'utf8', maxBuffer: MOST_BYTES })
  // 0: nothing found; 1: something; anything else: ESLint itself failed, and so did the check.
  if (run.status !== 0 && run.status !== 1) {
    return { problems: [`ESLint did not run: ${(run.stderr || String(run.error)).trim().split('\n')[0]}`], count: 1 }
  }
  const answer = JSON.parse(run.stdout)
  const { version } = JSON.parse(readFileSync(join(root, 'apps/base/app.json'), 'utf8'))
  const { names, problems } = shownRules(readFileSync(join(root, SHOWN_LIST), 'utf8'), version)
  const { stopping, count, places } = withoutShown(answer, names)
  const silent = run.status === 1 && !count && !places ? ['ESLint failed and named no finding'] : []
  return { problems: [...problems, ...silent, ...findingsByRule(stopping)], count, files: answer.length, shown: { rules: names.size, places } }
}
