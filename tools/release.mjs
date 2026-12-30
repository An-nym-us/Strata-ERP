// Makes a release from a build folder, as the two installers take it (installer/README.md): the program, the libraries it
// needs beside it, the apps, the built web client, and strata.sha256, the list of all their hashes.
//
//   node tools/release.mjs <build folder> <new folder> [--client <built client, client/dist by default>]
//
// On Windows it also brings the C++ runtime (from Visual Studio, or --runtime <folder>), which a fresh Windows does not
// have, and reads from every library which others it needs: one that is neither here nor Windows' own stops it.
// A release for Linux is made on the release of the distribution it is to run on.
import { createHash } from 'node:crypto'
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { basename, dirname, join, relative } from 'node:path'
import { pathToFileURL } from 'node:url'

import { root } from './lib.mjs'

// The libraries of Windows itself that Strata's own ones use; api-ms-win-* and ucrtbase came with Windows 10, icu with its
// release of May 2019.
const WINDOWS_OWN = new Set(('advapi32 bcrypt bcryptprimitives comdlg32 crypt32 cryptbase dbghelp dnsapi gdi32 icu iphlpapi kernel32 normaliz ntdll ole32 oleaut32 psapi rpcrt4 ' +
  'secur32 shell32 shlwapi synchronization ucrtbase user32 userenv version winspool.drv wldap32 ws2_32').split(' '))
const isWindowsOwn = (name) => /^(api|ext)-ms-win-/u.test(name) || WINDOWS_OWN.has(name.replace(/\.dll$/u, ''))

// The names, in small letters, of the libraries a Windows program or library asks for when it is loaded.
export function importsOf(bytes) {
  const header = bytes.readUInt32LE(0x3c)
  if (bytes.toString('latin1', header, header + 4) !== 'PE\0\0' || bytes.readUInt16LE(header + 24) !== 0x20b) {
    throw new Error('not a 64-bit Windows program')
  }
  const sections = header + 24 + bytes.readUInt16LE(header + 20)
  const count = bytes.readUInt16LE(header + 6)
  const inFile = (address) => {
    for (let at = sections; at < sections + (count * 40); at += 40) {
      const start = bytes.readUInt32LE(at + 12)
      if (address >= start && address < start + Math.max(bytes.readUInt32LE(at + 8), bytes.readUInt32LE(at + 16))) {
        return address - start + bytes.readUInt32LE(at + 20)
      }
    }
    throw new Error('an address lies in no part of the file')
  }
  const names = []
  const table = bytes.readUInt32LE(header + 24 + 112 + 8)
  for (let at = table && inFile(table); at && bytes.readUInt32LE(at + 12); at += 20) {
    const name = inFile(bytes.readUInt32LE(at + 12))
    names.push(bytes.toString('latin1', name, bytes.indexOf(0, name)).toLowerCase())
  }
  return names
}

// What the files of a folder need and neither the folder nor Windows has, as "<library> (for <file>)".
export function missingLibraries(folder, files) {
  const here = new Set(files.map((file) => file.toLowerCase()))
  return files.filter((file) => /\.(exe|dll)$/iu.test(file)).flatMap((file) =>
    importsOf(readFileSync(join(folder, file))).filter((name) => !here.has(name) && !isWindowsOwn(name)).map((name) => `${name} (for ${file})`))
}

// The newest C++ runtime for 64-bit programs of the Visual Studio on this computer, or nothing.
function visualStudioRuntime() {
  const inside = (folder, wanted) => (existsSync(folder) ? readdirSync(folder).filter((name) => wanted.test(name)).sort((one, other) => one.localeCompare(other, 'en', { numeric: true })).reverse() : [])
    .map((name) => join(folder, name))
  return inside('C:/Program Files/Microsoft Visual Studio', /^\d+$/u).flatMap((version) => inside(version, /./u))
    .flatMap((edition) => inside(join(edition, 'VC', 'Redist', 'MSVC'), /^\d+\.\d+\.\d+$/u)).flatMap((runtime) => inside(join(runtime, 'x64'), /^Microsoft\.VC\d+\.CRT$/u))[0]
}

// Every file below a folder, by its path from it with slashes, in order.
export const filesBelow = (folder) => readdirSync(folder, { recursive: true, withFileTypes: true }).filter((entry) => entry.isFile())
  .map((entry) => relative(folder, join(entry.parentPath, entry.name)).replaceAll('\\', '/')).sort()

// The list as sha256sum writes it.
export const hashList = (folder) => filesBelow(folder).map((file) => `${createHash('sha256').update(readFileSync(join(folder, file))).digest('hex')}  ${file}\n`).join('')

// Copies what belongs to a release into its folder and refuses one a fresh Windows could not start.
function fillRelease(build, out, { client, runtime, forWindows, program, library, app }) {
  mkdirSync(join(out, 'apps'))
  const copied = [program, ...readdirSync(build).filter((name) => library.test(name)), ...readdirSync(join(build, 'apps')).filter((name) => app.test(name)).map((name) => join('apps', name))]
  for (const file of copied) {
    copyFileSync(join(build, file), join(out, file))
  }
  if (forWindows) {
    for (const name of runtime ? readdirSync(runtime).filter((file) => /^(msvcp140|vcruntime140)[a-z0-9_]*\.dll$/iu.test(file)) : []) {
      copyFileSync(join(runtime, name), join(out, name))
    }
    const missing = missingLibraries(out, readdirSync(out))
    if (missing.length) {
      throw new Error(`a fresh Windows could not start this program; it lacks ${missing.join(', ')}. Put them into ${build}, or name the C++ runtime's folder with --runtime`)
    }
  }
  cpSync(client, join(out, 'client', 'dist'), { recursive: true })
}

// Puts a release together in a folder that is not there yet.
export function makeRelease(build, out, { client = join(root, 'client', 'dist'), runtime = visualStudioRuntime() } = {}) {
  const forWindows = existsSync(join(build, 'strata.exe'))
  const program = forWindows ? 'strata.exe' : 'strata'
  const library = forWindows ? /^(?!strata|fuzz_)[^/]+\.dll$/iu : /^lib(ssl|crypto)\.so\.\d+$/u
  const app = forWindows ? /\.dll$/iu : /\.so$/u
  for (const needed of [join(build, program), join(build, 'apps'), join(client, 'index.html')]) {
    if (!existsSync(needed)) {
      throw new Error(`${needed} is missing: build Strata and its web client first`)
    }
  }
  mkdirSync(dirname(out), { recursive: true })
  mkdirSync(out) // refuses one that is there: old files in it would be in no list, or in this one by mistake
  try {
    fillRelease(build, out, { client, runtime, forWindows, program, library, app })
  } catch (error) {
    rmSync(out, { recursive: true, force: true }) // half a release is none, and it was made here
    throw error
  }
  // review: whether hashes beside the files are enough or must be signed: they show a download is whole, not who made it
  const list = hashList(out)
  writeFileSync(join(out, 'strata.sha256'), list)
  return list.split('\n').length - 1
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  const given = process.argv.slice(2)
  const options = {}
  for (const name of ['client', 'runtime']) {
    const at = given.indexOf(`--${name}`)
    if (at >= 0) {
      [, options[name]] = given.splice(at, 2)
    }
  }
  if (given.length === 2) {
    try {
      console.log(`${basename(given[1])}: ${makeRelease(given[0], given[1], options)} files, listed in strata.sha256`)
    } catch (error) {
      console.error(error.message)
      process.exitCode = 1
    }
  } else {
    console.error('node tools/release.mjs <build folder> <new folder> [--client <folder>] [--runtime <folder>]')
    process.exitCode = 2
  }
}
