// The tools' own unit tests for the list of what is open (tools/open.mjs), run on notes of their own.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import test from 'node:test'
import { fileURLToPath } from 'node:url'

const program = join(dirname(fileURLToPath(import.meta.url)), '..', 'open.mjs')

// Runs open.mjs over a roadmap with these problems: how it ended, what it said, and the problems OPEN.md then lists.
function listed(problems, ...options) {
  const notes = mkdtempSync(join(tmpdir(), 'strata-open-'))
  try {
    writeFileSync(join(notes, 'ROADMAP.md'), `# Roadmap\n\n## Problems seen\n\nLast number used: 9\n\n${problems.join('\n\n')}\n\n## Decisions\n`)
    const run = (...asked) => spawnSync(process.execPath, [program, ...asked], { encoding: 'utf8', env: { ...process.env, STRATA_NOTES: notes } })
    const { status, stdout } = run()
    const lines = readFileSync(join(notes, 'OPEN.md'), 'utf8').split('\n')
    const from = lines.findIndex((line) => line.startsWith('## Problems open'))
    const checked = run('--check')
    return { status, stdout, count: lines[from], open: lines.slice(from).filter((line) => /^- \d+\. /.test(line)), checked: checked.status, check: checked.stdout }
  } finally {
    rmSync(notes, { recursive: true, force: true })
  }
}

test('a state wrapped onto the next line is read, and Done is as good as Fixed', () => {
  const got = listed(['1. **Wrapped**: words. State:\n     Open', '2. **Over**: words. State: Done', '3. **Over too**: words. State:\n     Fixed', '4. **Meant so**. State: Kept', '5. Plain title. State:\n   Open'])
  assert.deepEqual(got.open, ['- 1. Wrapped', '- 5. Plain title.'])
  assert.equal(got.count, '## Problems open: 2 of 9')
  assert.deepEqual([got.status, got.checked, got.check.trim()], [0, 0, ''])
})

test('a problem that does not say its state is listed as open, and the run says so and fails after writing the list', () => {
  const got = listed(['1. **Silent**: fixed, one would think.', '2. **Misspelt**. State: Opened', '3. **Said**. State: Open', '4. **Said too early**. State: Fixed\n     and more words'])
  assert.deepEqual(got.open, ['- 1. Silent (does not say its state)', '- 2. Misspelt (does not say its state)', '- 3. Said', '- 4. Said too early (does not say its state)'])
  assert.equal(got.count, '## Problems open: 4 of 9')
  for (const [status, said] of [[got.status, got.stdout], [got.checked, got.check]]) {
    assert.equal(status, 1)
    assert.deepEqual([...said.matchAll(/problem (\d+) does not say its state/g)].map((found) => found[1]), ['1', '2', '4'])
  }
})
