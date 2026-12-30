// The benchmark run by turns without and with a switch of the build (bench/compare.mjs): the quickest round of each line counts.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { join } from 'node:path'
import { test } from 'node:test'

import { compared, timesIn } from '../../bench/compare.mjs'
import { root } from '../lib.mjs'

test('a report is read line by line, and what has no time is a heading', () => {
  const report = 'method calls (best of 5, 1000 calls each)\n  C++ virtual call                            1.25 ns\n  the same, 3 apps                         100.00 ns\r\npassword check (Argon2id, 64 MiB, 2 passes)    81.5 ms\n'
  assert.deepEqual(timesIn(report), [['C++ virtual call', 1.25], ['the same, 3 apps', 100], ['password check (Argon2id, 64 MiB, 2 passes)', 81.5]])
})

test('the quickest round of each line is compared, and a line only one of them has is left out', () => {
  const lines = compared(['a 10 ns\nb 4 ns\nonly here 1 ns', 'a 8 ns\nb 5 ns'], ['a 12 ns\nb 4 ns', 'a 10 ns\nb 6 ns'])
  assert.deepEqual(lines, [{ what: 'a', without: 8, with: 10, percent: 25 }, { what: 'b', without: 4, with: 4, percent: 0 }])
})

test('a program that fails is said, and nothing is compared', () => {
  const run = spawnSync(process.execPath, [join(root, 'bench', 'compare.mjs'), process.execPath, join(root, 'no such program'), '1', '-e', 'process.exit(0)'], { encoding: 'utf8' })
  assert.equal(run.status, 1)
  assert.match(run.stdout, /^error: .*no such program/u)
})
