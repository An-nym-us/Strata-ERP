// What the compilers say of the headers in third_party, which every build reads as other people's and therefore says nothing of
// (the owner, 2026-12-24: "Show third_party's"). Each header the project's code includes is read by itself, with every
// warning each compiler here has, nothing is built, and what is said is counted by name. No count fails it: a header nobody
// could read does, and a compiler that finds nothing in the one written wrong on purpose. Run by `node tools/check.mjs --all`.
//
//   node tools/outside.mjs [<file for every line>]
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { clangProgram, isCpp, projectFiles, read, root, studio, toolset, toolsetBin } from './lib.mjs'

const cmakeOfStudio = join(studio(), 'Common7', 'IDE', 'CommonExtensions', 'Microsoft', 'CMake', 'CMake', 'bin', 'cmake.exe')
export const cmake = ['cmake', cmakeOfStudio].find((one) => !spawnSync(one, ['--version']).error)

// What a script of cmake says after it has read the build's own functions (cmake/StrataWarnings.cmake).
export function askCmake(folder, script) {
  const file = join(folder, 'ask.cmake')
  const forward = (path) => path.replaceAll('\\', '/')
  writeFileSync(file, `cmake_minimum_required(VERSION 3.20)\nset(CMAKE_BINARY_DIR "${forward(folder)}")\ninclude("${forward(root)}/cmake/StrataWarnings.cmake")\n${script}\n`)
  const run = spawnSync(cmake, ['-P', file], { encoding: 'utf8' })
  if (run.status !== 0) {
    throw new Error(`cmake: ${run.stderr}`)
  }
  return run.stderr.trim().split(/\r?\n/u).filter(Boolean)
}

// Work in a folder of its own that is gone afterwards.
export function inFolder(work) {
  const folder = mkdtempSync(join(tmpdir(), 'strata-warnings-'))
  try {
    return work(folder)
  } finally {
    rmSync(folder, { recursive: true })
  }
}

// The headers of `third_party` ([path of each]) that `texts` include, by the name they are included by: [name, path] each.
export function includedHeaders(texts, headers) {
  const names = new Set(texts.flatMap((text) => [...text.matchAll(/^[ \t]*#[ \t]*include[ \t]*[<"]([^>"]+)[>"]/gmu)].map(([, name]) => name)))
  return [...names].map((name) => [name, headers.find((path) => path.endsWith(`/${name}`))]).filter(([, path]) => path).sort()
}

// What a compiler's lines say of a file whose path holds `within`: [name of the warning, the line] each, a line said twice once.
export function saidOf(text, within) {
  const lines = [...new Set(text.split(/\r?\n/u).filter((line) => line.replaceAll('\\', '/').includes(within)))]
  return lines.flatMap((line) => {
    const name = /^.*?\(\d+(?:,\d+)*\) ?: warning (C\d{4,5}): /u.exec(line)?.[1] ?? /^.*?:\d+(?::\d+)?: warning: .*\[-W([^\]\s]+?)=?\]\s*$/u.exec(line)?.[1]
    return name ? [[name, line.trim()]] : []
  })
}

// The compilers there are here, each with what makes it say all it can: [name, what reads a file in a folder and gives its answer].
function compilersHere(folder, places) {
  const found = []
  const reader = (program, options, env = process.env) => (file) => spawnSync(program, [...options, file], { cwd: folder, encoding: 'utf8', env, maxBuffer: 1 << 29 })
  const clang = clangProgram('clang++')
  if (clang) {
    found.push(['clang', reader(clang, ['-fsyntax-only', '-std=c++20', '-Weverything', '-ferror-limit=0', ...places.map((place) => `-I${place}`)])])
  }
  if (process.platform === 'linux' && cmake && !spawnSync('g++', ['--version']).error) {
    const all = askCmake(folder, `set(CMAKE_CXX_COMPILER g++)\nstrata_gcc_warnings(everywhere all)\nforeach(one \${all})\nmessage("\${one}")\nendforeach()`)
    found.push(['gcc', reader('g++', ['-fsyntax-only', '-std=c++20', ...all, ...places.map((place) => `-I${place}`)])])
  }
  const setUp = join(studio(), 'VC', 'Auxiliary', 'Build', 'vcvars64.bat')
  if (toolsetBin() && existsSync(setUp)) {
    // The file's name and the toolset reach cmd as values of its own, never as part of the command's text.
    const asked = { ...process.env, STRATA_SET_UP: setUp, STRATA_TOOLSET: toolset() }
    const { stdout } = spawnSync('cmd', ['/d', '/s', '/c', '"call "%STRATA_SET_UP%" -vcvars_ver=%STRATA_TOOLSET% >nul && set"'], { encoding: 'utf8', env: asked, windowsVerbatimArguments: true })
    const env = Object.fromEntries(stdout.split(/\r?\n/u).map((line) => /^([^=]+)=(.*)$/u.exec(line)).filter(Boolean).map(([, name, value]) => [name, value]))
    found.push(['cl', reader(join(toolsetBin(), 'cl.exe'), ['/nologo', '/Zs', '/TP', '/std:c++20', '/EHsc', '/utf-8', '/Wall', '/external:env:INCLUDE', '/external:W0', ...places.map((place) => `/I${place}`)], env)])
  }
  return found
}

// Reads every header with every compiler: { said: [compiler, header, name, line] each, problems }.
function readAll(folder, headers) {
  const said = []
  const problems = []
  mkdirSync(join(folder, 'wrong'))
  writeFileSync(join(folder, 'wrong', 'wrong.h'), 'inline int Use(int A) { return 1; }\n')
  const places = ['third_party', ...new Set(headers.map(([name, path]) => path.slice(0, -name.length - 1)))].map((place) => join(root, place))
  const compilers = compilersHere(folder, [join(folder, 'wrong'), ...places])
  // With what the server's own files ask of httplib, where OpenSSL is found; hpdf.h stands before libharu's others, as in our code.
  const before = '#if __has_include(<openssl/ssl.h>)\n#define CPPHTTPLIB_OPENSSL_SUPPORT\n#endif\n'
  for (const [compiler, reads] of compilers) {
    for (const [name, path] of [['wrong.h', 'wrong/wrong.h'], ...headers]) {
      const file = `${name.replace(/\W/gu, '_')}.cpp`
      writeFileSync(join(folder, file), `${before}${name.startsWith('hpdf_') ? '#include <hpdf.h>\n' : ''}#include <${name}>\n`)
      const run = reads(file)
      const text = `${run.stdout}${run.stderr}`
      const here = saidOf(text, name === 'wrong.h' ? '/wrong/wrong.h' : `/${path.split('/').slice(0, 2).join('/')}/`)
      if (run.status !== 0) {
        problems.push(`error: ${compiler} cannot read ${path}: ${text.split(/\r?\n/u).find((line) => /error/u.test(line)) ?? run.error ?? ''}`)
      } else if (name !== 'wrong.h') {
        said.push(...here.map(([kind, line]) => [compiler, path, kind, line]))
      } else if (!here.some(([kind]) => ['unused-parameter', 'C4100'].includes(kind))) {
        problems.push(`error: ${compiler} says nothing of a header that is wrong on purpose, so what it says of the others counts for nothing`)
      }
    }
  }
  return { said, problems, compilers: compilers.map(([compiler]) => compiler) }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const headers = includedHeaders(projectFiles().filter((file) => isCpp(file) && !file.startsWith('third_party/')).map(read), readdirSync(join(root, 'third_party'), { recursive: true }).map((path) => `third_party/${path.replaceAll('\\', '/')}`).filter((path) => /\.(h|hpp)$/u.test(path)))
  const { said, problems, compilers } = inFolder((folder) => readAll(folder, headers))
  const counts = new Map()
  const lines = new Map() // a header is read again inside another, so a line counts once for each compiler
  said.forEach(([compiler, , kind, line]) => lines.set(`${compiler} ${line}`, `${compiler} ${kind}`))
  lines.forEach((kind) => counts.set(kind, (counts.get(kind) ?? 0) + 1))
  if (process.argv[2]) {
    writeFileSync(process.argv[2], [...lines.keys(), ''].join('\n'))
  }
  for (const [kind, count] of [...counts].sort((left, right) => right[1] - left[1] || left[0].localeCompare(right[0]))) {
    console.log(`shown, not stopping, in the headers of third_party: ${count} times ${kind}`)
  }
  problems.forEach((line) => console.log(line))
  console.log(compilers.length ? `${headers.length} headers read with ${compilers.join(', ')}: ${lines.size} warnings of ${counts.size} kinds, none of them stops` : 'skipped: no compiler here')
  process.exitCode = problems.length ? 1 : 0
}
