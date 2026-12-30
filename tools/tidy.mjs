// Runs clang-tidy over every C++ file of a build folder that has a compile_commands.json, many at
// once, with the checks of .clang-tidy. Run by `tools/test.ps1 -Analyze`.
//
//   node tools/tidy.mjs <clang-tidy> <build folder>
//
// Each finding is printed once, however many files include the header it is in; any finding fails, but for the names that are
// only shown (cmake/warnings-shown.txt): those are written into <build folder>/clang-tidy-shown.txt and counted by name.
// Left out: third_party (not ours) and the files the build writes, which hold other files as numbers.
import { execFile } from 'node:child_process'
import { existsSync, readFileSync, writeFileSync } from 'node:fs'
import { join, relative, resolve } from 'node:path'

import { root } from './lib.mjs'
import { countedWords, findingsIn, ofOwnHeader, tidyKinds } from './shown.mjs'
import { inParallel, width } from './tests.mjs'

const [tidy, build] = process.argv.slice(2)
const files = [...new Set(JSON.parse(readFileSync(`${build}/compile_commands.json`, 'utf8')).map((entry) => entry.file))].filter((file) => !/third_party|_files\.cpp$|Noto[A-Za-z]+-[A-Za-z]+\.cpp$/u.test(file))

// Asked by its bytes, once for every two files.
const same = new Map()
const isSame = (kept, own) => {
  const key = `${kept}|${own}`
  if (!same.has(key)) {
    const [one, other] = [resolve(root, kept), join(root, own)]
    same.set(key, existsSync(one) && existsSync(other) && readFileSync(one).equals(readFileSync(other)))
  }
  return same.get(key)
}

// Ended from outside, or with more to say than there is room for: what it said until then is not all of it.
const wasCut = (error) => Boolean(error?.killed || error?.signal || typeof error?.code === 'string')
// Only what names something is kept of what it said: of every file together that was longer than a text may be (512 MB), and the
// whole run was lost at its end (2026-12-25). The checks are named for the files the build writes, which no .clang-tidy lies above.
const look = (file) =>
  new Promise((done) => {
    execFile(tidy, ['-p', build, '--quiet', '--experimental-custom-checks', `--config-file=${join(root, '.clang-tidy')}`, file], { cwd: root, encoding: 'utf8', maxBuffer: 1 << 28 }, (error, out, err) => done(findingsIn(wasCut(error) || (error && !/(warning|error): /u.test(out)) ? `${file}: error: clang-tidy stopped: ${err.trim().split('\n').pop() || error.message.slice(0, 200)}` : out)))
  })
// Shown first to find something: an analyzer that is not working finds nothing either. One mistake is for its own checks, one
// for those of .clang-tidy's CustomChecks. They are no findings; whatever else it says of that file is.
const onPurpose = ['clang-analyzer-cplusplus.NewDelete', 'custom-text-compared-by-address']
const isOnPurpose = (line) => /fixtures[\\/]Probe\.cpp/u.test(line) && onPurpose.some((check) => line.includes(`[${check}`))
const probed = (await look('tests/fixtures/Probe.cpp')).filter(isOnPurpose)
const missed = onPurpose.filter((check) => !probed.some((line) => line.includes(`[${check}`)))
if (missed.length) {
  console.log(`static analysis (clang-tidy): error: it did not find the mistake made on purpose in tests/fixtures/Probe.cpp: ${missed.join(', ')}`)
  process.exit(1)
}
const told = await inParallel(files.map((file) => () => look(file)), width())
// Code of others is not ours to mend: its findings are counted and stop nothing (the owner, 2026-12-25).
const isOutside = (line) => /third_party|[\\/]VC[\\/]Tools[\\/]MSVC[\\/]/u.test(line)
const outside = new Set()
const found = new Set()
const shown = new Map() // each finding that is only shown, once, with the lines of the list that let it be
for (const line of new Set(told.flat().map((said) => ofOwnHeader(said, isSame)))) {
  if (isOutside(line)) {
    outside.add(line)
  } else if (!isOnPurpose(line)) {
    const [, path, rest] = /^(.*?)([:(]\d+.*)$/u.exec(line) ?? [line, '', line]
    const finding = path ? relative(root, resolve(root, path)).replace(/\\/gu, '/') + rest : rest
    const kinds = tidyKinds(line)
    if (kinds) {
      shown.set(finding, kinds)
    } else {
      found.add(finding)
    }
  }
}
const counts = new Map()
for (const kind of [...shown.values()].flat()) {
  counts.set(kind, (counts.get(kind) ?? 0) + 1)
}
writeFileSync(`${build}/clang-tidy-shown.txt`, [...shown.keys(), ''].join('\n'))
countedWords(counts).forEach((line) => console.log(line))
found.forEach((line) => console.log(`  ${line.replace(/(warning|error): /u, 'FAIL ')}`))
console.log(`static analysis (clang-tidy): ${files.length} files, ${found.size} findings, ${shown.size} only shown, ${outside.size} in code of others`)
process.exitCode = found.size ? 1 : 0
