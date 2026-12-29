// While apps are made the engine is read-only (the owner, 2026-12-20): a lane whose branch is app/<name> changes its apps
// and their tests, never the host, the SDK, the base app, the client or the tools. What an app finds missing in the engine
// goes to the engine agent, which works in an engine lane, and the app waits for it. The check "frozen" (tools/check.mjs)
// refuses the rest; `node tools/frozen.mjs --may <path>` answers for one file, for an editor's hook (exit 0: may, 2: may not).
import { execFileSync } from 'node:child_process'
import { relative, resolve } from 'node:path'

import { root } from './lib.mjs'

// The branches of app lanes.
export const APP_BRANCH = /^app\//u

// Whether an app lane may change this file, a path from the top of the project with forward slashes.
export function appMayChange(path) {
  const file = path.replaceAll('\\', '/')
  return (file.startsWith('apps/') && !file.startsWith('apps/base/')) || file.startsWith('tests/apps/') || file.startsWith('tests/snapshots/')
}

const git = (...args) => execFileSync('git', args, { cwd: root, encoding: 'utf8' }).trim()

// The engine commit an app lane is built on: set once when the lane is made, `git config branch.<branch>.engineBase <commit>`.
function engineBaseOf(branch) {
  try {
    return git('config', `branch.${branch}.engineBase`)
  } catch {
    return ''
  }
}

// The files an app lane changed since the engine it is built on, committed or not, new files too.
function changedSince(base) {
  const changed = git('diff', '--name-only', base).split('\n')
  const added = git('ls-files', '--others', '--exclude-standard').split('\n')
  return [...new Set([...changed, ...added])].filter(Boolean)
}

export function frozenProblems() {
  const branch = git('branch', '--show-current')
  if (!APP_BRANCH.test(branch)) {
    return []
  }
  const base = engineBaseOf(branch)
  if (!base) {
    return [`${branch} is an app lane and does not say which engine it is built on: git config branch.${branch}.engineBase <commit>`]
  }
  return changedSince(base)
    .filter((file) => !appMayChange(file))
    .map((file) => `${file} is the engine's, read-only in an app lane: the engine agent changes it in an engine lane, and the app waits`)
}

if (process.argv[1] && resolve(process.argv[1]) === resolve(root, 'tools/frozen.mjs') && process.argv.includes('--may')) {
  const asked = relative(root, resolve(process.argv[process.argv.indexOf('--may') + 1] ?? ''))
  const branch = git('branch', '--show-current')
  if (APP_BRANCH.test(branch) && !asked.startsWith('..') && !appMayChange(asked)) {
    console.error(`${asked} is the engine's, read-only in an app lane (${branch}): the engine agent changes it in an engine lane`)
    process.exitCode = 2
  }
}
