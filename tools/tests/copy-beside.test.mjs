// cmake/CopyBeside.cmake: many programs built at once into one folder each bring the same libraries there.
import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'

const script = fileURLToPath(new URL('../../cmake/CopyBeside.cmake', import.meta.url))
const skip = spawnSync('cmake', ['--version']).status === 0 ? false : 'cmake is not on the PATH'

function copy(files, into, lock) {
  return new Promise((done) => {
    const run = spawn('cmake', [`-DFILES=${files.join(';')}`, `-DINTO=${into}`, `-DLOCK=${lock}`, '-P', script])
    let said = ''
    run.stderr.on('data', (piece) => {
      said += piece
    })
    run.on('close', (code) => done(code === 0 ? '' : said || `ended with ${code}`))
  })
}

test('twenty programs built at once bring the same libraries into one folder, and one that cannot be copied stops the build', { skip }, async () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-copy-beside-'))
  try {
    const from = join(folder, 'from')
    mkdirSync(from)
    const files = ['one.dll', 'two words.dll', 'three.dll'].map((name, at) => {
      writeFileSync(join(from, name), Buffer.alloc(3_000_000, at + 1))
      return join(from, name).replaceAll('\\', '/')
    })
    const into = join(folder, 'into')
    mkdirSync(into)
    const lock = join(folder, 'lock')
    const said = await Promise.all(Array.from({ length: 20 }, () => copy(files, into, lock)))
    assert.deepEqual(said.filter(Boolean), [])
    for (const file of files) {
      assert.ok(readFileSync(file).equals(readFileSync(join(into, file.split('/').pop()))))
    }
    assert.notEqual(await copy([join(from, 'missing.dll')], into, lock), '')
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
})
