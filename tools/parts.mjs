// The parts of the framework and what each may use: a folder of src uses itself and the folders named before it here,
// never one after it. So any part can be read, tested and changed knowing only what is below it, and nothing can grow
// into one knot. The check "parts" (tools/check.mjs) refuses an include that points the other way.
import { posix } from 'node:path'

import { isCpp, projectFiles, read } from './lib.mjs'

// From what knows nothing of the others to what knows them all. The base app (apps/base) is built into the host as the part "base".
export const PARTS = ['basics', 'wire', 'crashes', 'live', 'storage', 'swarm', 'models', 'records', 'access', 'login', 'views', 'settings', 'base', 'jobs', 'exchange', 'documents', 'mounting', 'server', 'databases', 'commands']

// The includes that point the other way all the same, each with its reason. This list may only get shorter.
const KNOWN = {
  'records -> access/Access.h': 'reading and writing asks who may; who may is itself kept in records',
  'access -> settings/Settings.h': 'a role can stand for a yes-or-no setting (implied_group)',
}

// The includes of `text` that name a path, quoted or in angle brackets. A relative include ("../...") is
// resolved from the file's folder. The SDK's own <Strata/...> headers are the one exception: the SDK is
// allowed in every part.
export const included = (file, text) =>
  [...text.matchAll(/^[ \t]*#[ \t]*include[ \t]*([<"])([^>"]+)[>"]/gmu)]
    .map((one) => ({ opening: one[1], header: one[2] }))
    .filter(({ opening, header }) => !(opening === '<' && header.startsWith('Strata/')))
    .map(({ header }) => {
      let resolved = header
      if (header.startsWith('./') || header.startsWith('../')) {
        resolved = posix.normalize(posix.join(posix.dirname(file), header))
        if (resolved.startsWith('src/')) {
          resolved = resolved.slice(4)
        } else if (resolved.startsWith('apps/base/')) {
          resolved = `base/${resolved.slice('apps/base/'.length)}`
        }
      }
      const slash = resolved.indexOf('/')
      return slash < 0 ? null : { header: resolved, part: resolved.slice(0, slash) }
    })
    .filter(Boolean)

// The folder of src a file belongs to; the base app's files are the part "base".
const partOf = (file) => (file.startsWith('apps/base/') ? 'base' : file.split('/')[1])

// The host knows of no app but base, which it is built with; base's model headers are included by apps, so they include
// only the SDK, one another and the standard library.
function appProblems(files) {
  const apps = new Set(files.filter((one) => /^apps\/\w+\/app\.json$/u.test(one)).map((one) => one.split('/')[1]))
  const problems = []
  for (const file of files.filter((one) => one.startsWith('src/') && isCpp(one))) {
    for (const [line, app] of read(file).matchAll(/^#include [<"](\w+)\/.*$/gmu)) {
      if (apps.has(app) && app !== 'base') {
        problems.push(`${file}: ${line}, but the host knows of no app except base`)
      }
    }
  }
  for (const file of files.filter((one) => /^apps\/base\/models\/\w+\.h$/u.test(one))) {
    for (const [line] of [...read(file).matchAll(/^#include .*$/gmu)].filter(([one]) => !/^#include <(Strata\/\w+\.h|base\/models\/\w+\.h|\w+)>/u.test(one))) {
      problems.push(`${file}: ${line}, but apps include this header: only <Strata/...>, <base/models/...> and the standard library`)
    }
  }
  return problems
}

// The includes of `text` (a file) that point at a later part, as problems unless KNOWN excuses them;
// `seen` collects the excused ones.
export function includeProblems(file, text, seen) {
  const own = partOf(file)
  if (!PARTS.includes(own)) {
    return [`${file}: the folder ${own} is not in tools/parts.mjs; say there what it may use`]
  }
  const problems = []
  for (const { header, part } of included(file, text)) {
    const known = `${own} -> ${header}`
    if (PARTS.indexOf(part) <= PARTS.indexOf(own)) {
      continue
    }
    seen.add(known)
    if (!KNOWN[known]) {
      problems.push(`${file} includes ${header}, but ${own} comes before ${part}: move what it needs down, or turn the call round`)
    }
  }
  return problems
}

// The includes in src that point at a later part, as problems; and what is on the list without being so any more.
export function partProblems() {
  const problems = []
  const seen = new Set()
  const files = projectFiles()
  for (const file of files.filter((one) => /^(src\/\w+|apps\/base)\//u.test(one) && isCpp(one))) {
    problems.push(...includeProblems(file, read(file), seen))
  }
  return [...problems, ...appProblems(files), ...Object.keys(KNOWN).filter((one) => !seen.has(one)).map((one) => `tools/parts.mjs still lists "${one}", which is no longer so: take it off`)]
}
