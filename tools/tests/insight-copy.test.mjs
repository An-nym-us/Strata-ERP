// The copy Strata Insight builds from (tools/insight/instrument-server.mjs) never takes anything away from the project itself: the
// copy holds a link to the project's client, and clearing up once went through it.
import assert from 'node:assert/strict'
import { existsSync, mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'

import { removeStale } from '../insight/instrument-server.mjs'

test('clearing up removes what the tool wrote, and nothing behind a link, above the copy or unknown to it', (context) => {
  const base = mkdtempSync(join(tmpdir(), 'strata-insight-'))
  context.after(() => rmSync(base, { recursive: true }))
  const [copy, project] = [join(base, 'copy'), join(base, 'project')]
  for (const folder of [copy, project, join(copy, 'src')]) {
    mkdirSync(folder)
  }
  for (const file of ['copy/src/gone.cpp', 'copy/src/kept.cpp', 'copy/src/unknown.cpp', 'project/App.vue', 'above.txt']) {
    writeFileSync(join(base, file), 'x')
  }
  symlinkSync(project, join(copy, 'client'), 'junction')
  removeStale(copy, ['src/gone.cpp', 'src/kept.cpp', 'client/App.vue', '../above.txt', 'src/never.cpp'], new Set(['src/kept.cpp']))
  assert.equal(existsSync(join(copy, 'src/gone.cpp')), false)
  for (const file of ['copy/src/kept.cpp', 'copy/src/unknown.cpp', 'project/App.vue', 'above.txt']) {
    assert.ok(existsSync(join(base, file)), file)
  }
})
