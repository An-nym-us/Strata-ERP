// Runs a build and keeps its log readable: the warnings that are said without stopping it (README.md, "Warnings") come by the ten
// thousand, so they are written into a file of their own and counted by kind at the end; everything else goes through.
//
//   node tools/shown.mjs <file for them> <command> [...]     ends as the command does
import { spawn } from 'node:child_process'
import { createWriteStream } from 'node:fs'
import { posix } from 'node:path'
import { createInterface } from 'node:readline'
import { fileURLToPath } from 'node:url'

import { read } from './lib.mjs'

// Which warnings do not stop a build, and where: each line has the owner's written yes for its name in its place.
export const SHOWN_LIST = 'cmake/warnings-shown.txt'

// The lines of that list: the places of code kept as it came, each with its files and folders, those of single files of our own, and
// the names, as { at, place, compiler, name, day, words }.
export function shownNames(text) {
  const places = {}
  const files = {}
  const names = []
  text.split(/\r?\n/u).forEach((line, index) => {
    const [place, compiler, name, day, ...words] = line.split(' ')
    if (place === 'place') {
      places[compiler] = line.split(' ').slice(2)
    } else if (place === 'files') {
      files[compiler] = [...(files[compiler] ?? []), ...line.split(' ').slice(2)]
    } else if (line && !line.startsWith('#')) {
      names.push({ at: index + 1, place, compiler, name, day, words: words.join(' ') })
    }
  })
  return { places, files, names }
}

export const SHOWN = shownNames(read(SHOWN_LIST))

// What the list says of a warning's name in a file, or undefined where it is not let be. A place is told by the end of a path:
// the project may lie in any folder.
export function shownIn(file, name, tools, { places, files, names } = SHOWN) {
  const path = posix.normalize(`/${file.trim().replace(/\\/gu, '/')}`)
  const stands = (place) => place === 'everywhere' || (places[place] ?? files[place]).some((one) => (one.endsWith('/') ? path.includes(`/${one}`) : path.endsWith(`/${one}`)))
  return names.find((one) => one.name === name && tools.includes(one.compiler) && stands(one.place))
}

// Which line of the list lets a line of a build's log be, or undefined. gcc ends the name of one that has levels with "=".
export function shownKind(line, list = SHOWN) {
  const cl = /^(.*?)(?:\(\d+(?:,\d+)*\))? ?: warning C(\d{4,5}): /u.exec(line) // without a line where cl speaks of code it made at the end
  const other = cl ? null : /^(.*?):\d+(?::\d+)?: warning: .*\[-W([^\]\s]+)\]\s*$/u.exec(line) ?? /^(.*?)\(\d+,\d+\): warning: .*\[-W([^\]\s]+)\]\s*$/u.exec(line)
  const said = cl ?? other
  return said ? shownIn(said[1], said[2].replace(/[=]$/u, ''), cl ? ['cl'] : ['clang', 'gcc'], list) : undefined
}

// Which lines of the list let a finding of clang-tidy be, or null: it may give one several names, and each of them must be let be.
export function tidyKinds(line, list = SHOWN) {
  const said = /^(.*?):\d+:\d+: (?:warning|error): .*\[([^\]\s]+)\]\s*$/u.exec(line)
  const kinds = said && said[2].split(',').filter((name) => name !== '-warnings-as-errors').map((name) => shownIn(said[1], name, ['clang-tidy'], list))
  return kinds?.length && kinds.every(Boolean) ? kinds : null
}

// The lines of what clang-tidy said that name something, without the code it shows below one ("  129 | …"): that may hold any word.
export const findingsIn = (said) => said.split(/\r?\n/u).filter((line) => /(warning|error): /u.test(line) && !/^\s*\d* \|/u.test(line))

// A finding in a header an interface in tests/released was kept with, which the build unpacks: said of the project's own header where
// that is still the same file, byte for byte, for it is the same finding. Of one that has changed since it is said as it came.
export function ofOwnHeader(line, isSame) {
  const kept = /^(.*[\\/]tests[\\/]released[\\/]\d+[\\/](?:\.\.?[\\/])*((?:Strata|base)[\\/][^:(]*))(?=[:(]\d)/u.exec(line)
  if (!kept) {
    return line
  }
  const name = posix.normalize(kept[2].replace(/\\/gu, '/'))
  const own = `${name.startsWith('Strata/') ? 'include' : 'apps'}/${name}`
  return isSame(kept[1], own) ? own + line.slice(kept[1].length) : line
}

// Whether cl says of its command line that a switch does not count (D9002 one it does not know, D9025 one another took back). It
// says so without a file and ends well, whatever is asked: such a build is not the one that was meant.
export const isLostSwitch = (line) => /^\s*cl(?:\.exe)? ?: Command line warning D\d{4} ?: /u.test(line)

// How often each was said, in words, the kinds in order: for the end of a log.
export const countedWords = (counts) =>
  [...counts].map(([one, count]) => `shown, not stopping (the owner's yes, ${one.day}): ${count} times ${one.name}${one.place === 'everywhere' ? '' : `, ${one.place} only`}, ${one.words}`).sort()

// Whether `line` still belongs to a warning of the kind above it: with clang the code and its notes, up to what starts anew; with cl notes alone.
const belongsTo = (one, line) => (one.compiler === 'cl' ? /: note: /u.test(line) : !/: (?:fatal )?(?:warning|error)\b|^\[\d+\/\d+\]|^ninja|^FAILED|^\d+ warnings? /u.test(line))

// Parts a log line by line: `out` gets what people read, `aside` what is only shown; what it returns ends as the counts by line of the list.
export function parting(out, aside, list = SHOWN) {
  const counts = new Map()
  let under
  return {
    counts,
    take(line) {
      const kind = shownKind(line, list)
      if (kind) {
        counts.set(kind, (counts.get(kind) ?? 0) + 1)
      }
      under = kind ?? (under && belongsTo(under, line) ? under : undefined)
      ;(under ? aside : out)(line)
    },
  }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [file, command, ...rest] = process.argv.slice(2)
  const aside = createWriteStream(file)
  const { counts, take } = parting((line) => console.log(line), (line) => aside.write(`${line}\n`))
  const run = spawn(command, rest, { stdio: ['ignore', 'pipe', 'inherit'] })
  let lost = 0
  createInterface({ input: run.stdout, crlfDelay: Infinity }).on('line', (line) => {
    lost += isLostSwitch(line) ? 1 : 0
    take(line)
  })
  run.on('error', (why) => {
    console.log(`error: ${command}: ${why.message}`)
    process.exitCode = 1
  })
  run.on('close', (code) => {
    countedWords(counts).forEach((line) => console.log(line))
    if (counts.size) {
      console.log(`each of them stands in ${file}`)
    }
    if (lost) {
      console.log(`error: cl left a switch out ${lost} times (Command line warning above): the build is not the one that was asked for`)
    }
    process.exitCode = code || (lost ? 1 : code ?? 1)
  })
}
