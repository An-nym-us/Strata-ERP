// Makes the copy of Strata's code that Strata Insight builds: every function begins with a line that tells the recording of it
// (server/Insight.h). The project's own files are only read. Lines keep their numbers, and a file that did not change is not
// written again, so the next build compiles what changed and no more.
import { execFileSync } from 'node:child_process'
import { existsSync, lstatSync, mkdirSync, readFileSync, realpathSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve, sep } from 'node:path'

import { isCpp, root } from '../lib.mjs'
import { declaredMethods, numbered, serverFunctions } from './functions.mjs'

const COPIED = /^(?:CMakeLists\.txt|(?:apps|bench|cmake|include|src|tests|third_party)\/)/u
const OWN = join(root, 'tools', 'insight', 'server')
const CMAKE = '$' // before a name in braces it is CMake's, not a place in a text here
// These run while memory is asked for or a crash is written down, where nothing else may be done.
const LEFT_ALONE = /^src\/(?:crashes\/|basics\/(?:MemoryOperators|HeldMemory|AppMemory|MemoryLimits|HeldSecrets|KeptToTheEnd|StackRoom|WorkMeasure)\.)/u

// Whether a function can hold the line, and is worth it: none of those worked out while compiling can, nor one with Windows' own way
// of catching errors. A function of the engine that is one line long is left out: they are called by the thousand and tell nothing.
function isFollowed(file, lines, one) {
  const body = lines.slice(one.open, one.end - 1)
  if (/\bconst(?:expr|eval)\b|\bSTRATA_INLINE\b|\boperator (?:new|delete)\b/u.test(one.declared) || /(?:^|::)main$/u.test(one.name) || body.some((line) => line.includes('__try'))) {
    return false
  }
  return body.length > 1 || (body.length === 1 && file.startsWith('apps/'))
}

// A C++ file with the line in each function: { text, functions }.
export function instrumented(file, text) {
  const lines = text.split('\n')
  const functions = LEFT_ALONE.test(file) ? [] : numbered(file, serverFunctions(text)).filter((one) => isFollowed(file, lines, one))
  if (!functions.length) {
    return { text, functions }
  }
  for (const { open, end, id } of functions) {
    const isInside = functions.some((one) => one.open < open && one.end >= end) // two of one name, one in the other, are a warning
    lines[open - 1] = lines[open - 1].replace('{', `{ const ::Strata::Insight::FCall StrataInsightCall${isInside ? id : ''}(${id}U);`)
  }
  const header = file.startsWith('src/live/') ? '"../../include/Strata/Insight.h"' : '<Strata/Insight.h>'
  const first = `#include ${header}`
  lines[0] = lines[0].startsWith('//') ? `${first} ${lines[0]}` : `${first}\n#line 1\n${lines[0]}`
  return { text: lines.join('\n'), functions }
}

// `text` with `from` changed to `to`. The code Insight leans on has moved when it is not there once: said, not passed over.
export function changedOnce(text, from, to, file) {
  if (text.split(from).length !== 2) {
    throw new Error(`Insight looks for "${from.trim()}" once in ${file}: say in tools/insight/instrument-server.mjs where it is now`)
  }
  return text.replace(from, () => to)
}

// The changes besides: where a request begins, what mark of it gets that far, and what the libraries of the apps and the program are built with.
export const CHANGES = {
  'src/server/Server.cpp': (text, file) => {
    const start = 'FReply Handle(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)\n\t{'
    return `#include "basics/InsightRequest.h"\n#line 1\n${changedOnce(text, start, `${start} const ::Strata::Insight::FRequest StrataInsightRequest(Method, Path, In);`, file)}`
  },
  // Of what a request brings only the headers named there go further.
  'src/server/HttpEdge.cpp': (text, file) => changedOnce(text, '"If-None-Match", AskedByItself, AskedForUser})', '"If-None-Match", AskedByItself, AskedForUser, "X-Strata-Insight"})', file),
  'cmake/StrataApp.cmake': (text, file) => {
    const start = 'function(strata_count_memory target)\n'
    const own = `"${CMAKE}{STRATA_SDK_INCLUDE}/../cmake/InsightApp.cpp"`
    const added = `  target_sources(${CMAKE}{target} PRIVATE ${own})\n  set_source_files_properties(${own} TARGET_DIRECTORY ${CMAKE}{target} PROPERTIES INCLUDE_DIRECTORIES "${CMAKE}{STRATA_SDK_INCLUDE}/../src")\n`
    return changedOnce(text, start, `${start}${added}`, file)
  },
  'CMakeLists.txt': (text, file) => {
    const start = `add_executable(strata src/Cli.cpp ${CMAKE}{STRATA_COMMAND_SOURCES})\n`
    return changedOnce(text, start, `${start}set_target_properties(strata PROPERTIES ENABLE_EXPORTS ON) # the apps' libraries tell the program's recording\n`, file)
  },
}

function writeChanged(path, content) {
  if (existsSync(path) && readFileSync(path).equals(Buffer.from(content))) {
    return false
  }
  mkdirSync(dirname(path), { recursive: true })
  writeFileSync(path, content)
  return true
}

// Takes away what the project does not have any more. Only a file this tool wrote before, by its own list, and none that is reached
// through a link: `client` in the copy is the project's own folder, and nothing of the project's may ever be removed.
export function removeStale(folder, before, kept) {
  const own = realpathSync(folder)
  for (const file of before.filter((one) => !kept.has(one))) {
    const path = resolve(own, file)
    const parent = dirname(path)
    if (existsSync(path) && lstatSync(path).isFile() && realpathSync(parent) === parent && `${parent}${sep}`.startsWith(`${own}${sep}`)) {
      rmSync(path)
    }
  }
}

// Brings the copy in `folder` up to date: { functions, written }. The recordings go to `traces`.
export function copyInstrumented(folder, traces) {
  const listed = execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard'], { cwd: root, encoding: 'utf8', maxBuffer: 1 << 26 })
  const functions = []
  const methods = new Map() // by the class and the name of the function
  const kept = new Set()
  let written = 0
  const keep = (file, content) => {
    kept.add(file)
    written += Number(writeChanged(join(folder, file), content))
  }
  for (const file of listed.split('\n').filter((one) => COPIED.test(one) && existsSync(join(root, one)))) {
    const isRead = (isCpp(file) && /^(?:src|include|apps)\//u.test(file)) || CHANGES[file]
    if (!isRead) {
      keep(file, readFileSync(join(root, file)))
      continue
    }
    const text = readFileSync(join(root, file), 'utf8').replace(/\r\n/gu, '\n')
    const made = isCpp(file) ? instrumented(file, text) : { text, functions: [] }
    functions.push(...made.functions)
    declaredMethods(text).forEach((one) => methods.set(one.name, one))
    keep(file, CHANGES[file] ? CHANGES[file](made.text, file) : made.text)
  }
  const own = (name) => readFileSync(join(OWN, name), 'utf8')
  keep('include/Strata/Insight.h', own('Insight.h'))
  for (const name of ['Insight.h', 'InsightRequest.h', 'InsightHost.cpp']) {
    keep(`src/basics/${name}`, name === 'Insight.h' ? '// The one of the SDK (tools/insight).\n#pragma once\n\n#include <Strata/Insight.h> // IWYU pragma: export\n' : own(name))
  }
  keep('cmake/InsightApp.cpp', own('InsightApp.cpp'))
  keep('src/basics/InsightFolder.h', `// Written by tools/insight: where the recordings go.\n#pragma once\n\nnamespace Strata::Insight\n{\n\tinline constexpr const char8_t* Folder = u8${JSON.stringify(traces.replaceAll('\\', '/'))};\n} // namespace Strata::Insight\n`)
  const list = join(folder, '..', 'copied.json')
  removeStale(folder, existsSync(list) ? JSON.parse(readFileSync(list, 'utf8')) : [], kept)
  writeFileSync(list, JSON.stringify([...kept]))
  if (!existsSync(join(folder, 'client'))) {
    symlinkSync(join(root, 'client'), join(folder, 'client'), 'junction') // the editors some apps bring are built with it
  }
  return { functions: functions.map((one) => ({ ...one, ...methods.get(one.name) })), written }
}
