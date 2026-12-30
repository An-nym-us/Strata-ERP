// The tool that puts a release together (tools/release.mjs), on small files of this test's own.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, truncateSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { after, test } from 'node:test'

import { root } from '../lib.mjs'
import { filesBelow, importsOf, makeRelease } from '../release.mjs'

const folder = mkdtempSync(join(tmpdir(), 'strata-release-'))
after(() => rmSync(folder, { recursive: true, force: true }))

// The least a 64-bit Windows program is: its headers, one part, and in it the list of the libraries it needs.
function windowsProgram(libraries) {
  const bytes = Buffer.alloc(0x400 + (libraries.length * 100))
  bytes.writeUInt32LE(0x40, 0x3c)
  bytes.write('PE\0\0', 0x40, 'latin1')
  bytes.writeUInt16LE(1, 0x46)
  bytes.writeUInt16LE(240, 0x54)
  bytes.writeUInt16LE(0x20b, 0x58)
  bytes.writeUInt32LE(libraries.length ? 0x1000 : 0, 0x58 + 120)
  bytes.writeUInt32LE(0x1000, 0x148 + 8 + 4)
  bytes.writeUInt32LE(bytes.length, 0x148 + 8)
  bytes.writeUInt32LE(0x200, 0x148 + 20)
  libraries.forEach((name, at) => {
    bytes.writeUInt32LE(0x1000 + 0x200 + (at * 40), 0x200 + (at * 20) + 12)
    bytes.write(`${name}\0`, 0x400 + (at * 40), 'latin1')
  })
  return bytes
}

// A folder with the files given by name and content.
function madeFolder(name, files) {
  for (const [file, content] of Object.entries(files)) {
    mkdirSync(join(folder, name, file, '..'), { recursive: true })
    writeFileSync(join(folder, name, file), content)
  }
  return join(folder, name)
}

const client = madeFolder('client', { 'index.html': 'page', 'assets/a.js': 'code' })

test('a release for Windows holds the program, every library it needs and the C++ runtime, or is not made', () => {
  const files = {
    'strata.exe': windowsProgram(['KERNEL32.dll', 'api-ms-win-crt-heap-l1-1-0.dll', 'libpq.dll', 'MSVCP140.dll']), 'libpq.dll': windowsProgram(['WS2_32.dll', 'libintl-8.dll']),
    'strata_tests.exe': 'no', 'strata.pdb': 'no', 'apps/sale.dll': 'app', 'apps/sale.lib': 'no',
  }
  assert.deepEqual(importsOf(files['strata.exe']), ['kernel32.dll', 'api-ms-win-crt-heap-l1-1-0.dll', 'libpq.dll', 'msvcp140.dll'])
  assert.deepEqual(importsOf(windowsProgram([])), [])
  assert.throws(() => importsOf(Buffer.alloc(0x400)), /not a 64-bit Windows program/u)
  const runtime = madeFolder('runtime', { 'msvcp140.dll': windowsProgram([]), 'vcruntime140.dll': windowsProgram([]), 'vccorlib140.dll': 'no' })
  const out = join(folder, 'out')
  assert.throws(() => makeRelease(madeFolder('build', files), out, { client, runtime }), /lacks libintl-8\.dll \(for libpq\.dll\)\./u)
  assert.ok(!existsSync(out), 'half a release is taken away')
  const build = madeFolder('build', { 'libintl-8.dll': windowsProgram(['icu.dll']) })
  assert.throws(() => makeRelease(build, out, { client, runtime: '' }), /lacks msvcp140\.dll \(for strata\.exe\)\./u)
  assert.equal(makeRelease(build, out, { client, runtime }), 8)
  const names = filesBelow(out)
  assert.deepEqual(names, ['apps/sale.dll', 'client/dist/assets/a.js', 'client/dist/index.html', 'libintl-8.dll', 'libpq.dll', 'msvcp140.dll', 'strata.exe', 'strata.sha256', 'vcruntime140.dll'])
  const list = readFileSync(join(out, 'strata.sha256'), 'utf8').trim().split('\n')
  assert.deepEqual(list.map((line) => line.slice(66)), names.filter((name) => name !== 'strata.sha256'))
  assert.equal(list[0], 'a172cedcae47474b615c54d510a5d84a8dea3032e958587430b413538be3f333  apps/sale.dll')
  assert.throws(() => makeRelease(build, out, { client, runtime }), /EEXIST/u, 'a folder that is there is not filled up')
})

test('a release for Linux brings an OpenSSL that lies in the build folder, and stops when something was not built', () => {
  const build = madeFolder('linux', { strata: 'program', 'libssl.so.3': 'ssl', 'libcrypto.so.3': 'crypto', 'libstrata_core.a': 'no', strata_tests: 'no', 'apps/sale.so': 'app', 'apps/sale.o': 'no' })
  assert.equal(makeRelease(build, join(folder, 'linux-out'), { client }), 6)
  assert.deepEqual(readdirSync(join(folder, 'linux-out')).sort(), ['apps', 'client', 'libcrypto.so.3', 'libssl.so.3', 'strata', 'strata.sha256'])
  assert.throws(() => makeRelease(build, join(folder, 'other'), { client: join(folder, 'none') }), /index\.html is missing: build Strata/u)
  const run = spawnSync(process.execPath, [join(root, 'tools', 'release.mjs'), join(folder, 'none'), join(folder, 'other')], { encoding: 'utf8' })
  assert.equal(run.status, 1)
  assert.match(run.stderr, /strata is missing/u)
  assert.ok(!existsSync(join(folder, 'other')))
  assert.equal(spawnSync(process.execPath, [join(root, 'tools', 'release.mjs')]).status, 2)
})

const canBuild = process.platform === 'linux' && ['cmake', 'c++', 'readelf'].every((tool) => !spawnSync(tool, ['--version']).error)

test('on Linux the program looks beside itself for its libraries and in no other folder of the computer that built it', { skip: canBuild ? false : 'needs Linux with cmake and a C++ compiler' }, () => {
  assert.match(readFileSync(join(root, 'CMakeLists.txt'), 'utf8'), /^strata_looks_beside\(strata\)$/mu)
  const source = madeFolder('project', {
    'far.cpp': 'int Far() { return 7; }\n', 'main.cpp': 'int Far();\nint main() { return Far(); }\n',
    'CMakeLists.txt': `cmake_minimum_required(VERSION 3.20)\nproject(beside CXX)\ninclude(${join(root, 'cmake', 'StrataApp.cmake')})\nadd_library(far SHARED far.cpp)\n` +
      `set_target_properties(far PROPERTIES LIBRARY_OUTPUT_DIRECTORY \${CMAKE_BINARY_DIR}/away)\nadd_executable(near main.cpp)\ntarget_link_libraries(near PRIVATE far)\nstrata_looks_beside(near)\nstrata_copy_beside(near $<TARGET_FILE:far>)\n`,
  })
  const build = join(folder, 'project-build')
  for (const step of [['-S', source, '-B', build], ['--build', build]]) {
    const run = spawnSync('cmake', step, { encoding: 'utf8' })
    assert.equal(run.status, 0, run.stdout + run.stderr)
  }
  assert.match(spawnSync('readelf', ['-d', join(build, 'near')], { encoding: 'utf8' }).stdout, /R(UN)?PATH\).*\[\$ORIGIN\]\n/u)
  rmSync(join(build, 'away'), { recursive: true })
  assert.equal(spawnSync(join(build, 'near')).status, 7)
})

const hasCmake = !spawnSync('cmake', ['--version']).error

test('an app larger than any library the host takes stops the build, and one of just that size does not', { skip: hasCmake ? false : 'needs cmake' }, () => {
  const host = join(root, 'src', 'mounting', 'LibraryFile.h')
  const [, megabytes] = /MostLibraryBytes = uint64_t\{(\d+)\} \* 1024 \* 1024;/u.exec(readFileSync(host, 'utf8'))
  const most = Number(megabytes) * 1024 * 1024
  const sized = (bytes, header = host) => {
    const library = join(folder, 'sized.so')
    writeFileSync(library, '')
    truncateSync(library, bytes)
    return spawnSync('cmake', ['-D', `library=${library}`, '-D', `host=${header}`, '-P', join(root, 'cmake', 'LibrarySize.cmake')], { encoding: 'utf8' })
  }
  assert.equal(sized(most).status, 0)
  const refused = sized(most + 1)
  assert.notEqual(refused.status, 0)
  assert.match(refused.stderr, new RegExp(`sized\\.so\\s+is\\s+${most + 1}\\s+bytes`, 'u'))
  assert.notEqual(sized(1, join(root, 'cmake', 'LibrarySize.cmake')).status, 0) // a header that no longer says it is told of, not passed over
  // Every app is asked, right after it is linked.
  assert.match(readFileSync(join(root, 'cmake', 'StrataApp.cmake'), 'utf8'), /add_custom_command\(TARGET \$\{target\} POST_BUILD VERBATIM\n\s+COMMAND [^\n]*library=\$<TARGET_FILE:\$\{target\}>[^\n]*host=\$\{host\}[^\n]*LibrarySize\.cmake"\)/u)
})
