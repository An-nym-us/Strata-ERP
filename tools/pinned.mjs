// The code Strata is built on but did not write, held to what was taken in: each library in third_party by its version and
// the SHA-256 of every file (third_party/pinned.json), and the web client's packages by exact versions, each from the npm
// registry with its checksum and none running a script when installed. A file changed, added or taken away by anyone, or a
// package that moved, is a problem until it was taken in on purpose.
//
//   node tools/pinned.mjs                           what does not match (tools/check.mjs runs it as "pinned")
//   node tools/pinned.mjs --accept <name> <version> after a library's files were replaced by a new release: says which files
//                                                   changed and keeps their checksums and the version. docs/BUILDING.md, "The code
//                                                   Strata is built on", says how a security fix is taken in.
import { createHash } from 'node:crypto'
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

import { root } from './lib.mjs'

const listFile = 'third_party/pinned.json'
const registry = 'https://registry.npmjs.org/'

// A file's checksum; text as git keeps it (line ends as "\n"), so a checkout on Windows gives the same.
function checksumOf(file) {
  const bytes = readFileSync(join(root, file))
  const kept = bytes.includes(0) ? bytes : Buffer.from(bytes.toString('latin1').replace(/\r\n/g, '\n'), 'latin1')
  return createHash('sha256').update(kept).digest('hex')
}

const filesIn = (folder) =>
  readdirSync(join(root, folder), { recursive: true, withFileTypes: true })
    .filter((one) => one.isFile())
    .map((one) => join(one.parentPath ?? one.path, one.name).slice(root.length + 1).replaceAll('\\', '/'))
    .sort()

function libraryProblems(list) {
  const problems = []
  const folders = new Set(list.libraries.map((library) => library.folder))
  for (const folder of readdirSync(join(root, 'third_party'), { withFileTypes: true }).filter((one) => one.isDirectory())) {
    if (!folders.has(`third_party/${folder.name}`)) {
      problems.push(`third_party/${folder.name} is in no entry of ${listFile}: take it in with --accept`)
    }
  }
  for (const library of list.libraries) {
    const found = existsSync(join(root, library.folder)) ? filesIn(library.folder) : []
    for (const file of found.filter((one) => !(one in library.files))) {
      problems.push(`${file} was added to ${library.name} ${library.version}`)
    }
    for (const [file, sum] of Object.entries(library.files)) {
      if (!found.includes(file)) {
        problems.push(`${file} of ${library.name} ${library.version} is gone`)
      } else if (checksumOf(file) !== sum) {
        problems.push(`${file} is not the file of ${library.name} ${library.version} that was taken in`)
      }
    }
    for (const said of library.versionSaid || []) {
      if (!readFileSync(join(root, said.file), 'utf8').includes(said.text)) {
        problems.push(`${said.file} no longer says "${said.text}": the version in ${listFile} is not the one there`)
      }
    }
  }
  return problems
}

// The npm packages of one folder (client/, monitor/): exact versions, from the registry with their hash, no scripts.
function packageProblems(folder) {
  const problems = []
  const wanted = JSON.parse(readFileSync(join(root, `${folder}/package.json`), 'utf8'))
  const lock = JSON.parse(readFileSync(join(root, `${folder}/package-lock.json`), 'utf8'))
  const direct = { ...wanted.dependencies, ...wanted.devDependencies }
  const locked = { ...lock.packages[''].dependencies, ...lock.packages[''].devDependencies }
  for (const [name, version] of Object.entries(direct)) {
    if (!/^\d+\.\d+\.\d+$/.test(version)) {
      problems.push(`${folder}/package.json: ${name} "${version}" is not one exact version`)
    }
    if (locked[name] !== version || lock.packages[`node_modules/${name}`]?.version !== version) {
      problems.push(`${folder}/package-lock.json: ${name} is not ${version}: run npm install in ${folder}/ and read what changed`)
    }
  }
  for (const [place, entry] of Object.entries(lock.packages).filter(([place, entry]) => place && !entry.link)) {
    if (!entry.resolved?.startsWith(registry) || !entry.integrity?.startsWith('sha512-')) {
      problems.push(`${folder}/package-lock.json: ${place} does not come from the npm registry with its SHA-512`)
    }
  }
  const settings = existsSync(join(root, `${folder}/.npmrc`)) ? readFileSync(join(root, `${folder}/.npmrc`), 'utf8') : ''
  if (!/^ignore-scripts=true$/m.test(settings)) {
    problems.push(`${folder}/.npmrc: packages may run scripts when installed (ignore-scripts=true is missing)`)
  }
  return problems
}

export function pinnedProblems() {
  return [...libraryProblems(JSON.parse(readFileSync(join(root, listFile), 'utf8'))), ...['client', 'monitor'].flatMap(packageProblems)]
}

// Keeps a library's files as they are now, after saying what changed since the version before.
function accept(name, version) {
  const list = JSON.parse(readFileSync(join(root, listFile), 'utf8'))
  const library = list.libraries.find((one) => one.name === name)
  if (!library || !version) {
    throw new Error(`usage: node tools/pinned.mjs --accept <${list.libraries.map((one) => one.name).join('|')}> <version>`)
  }
  const files = Object.fromEntries(filesIn(library.folder).map((file) => [file, checksumOf(file)]))
  for (const file of new Set([...Object.keys(library.files), ...Object.keys(files)])) {
    if (library.files[file] !== files[file]) {
      console.log(`${!library.files[file] ? 'added  ' : !files[file] ? 'gone   ' : 'changed'} ${file}`)
    }
  }
  Object.assign(library, { version, files })
  writeFileSync(join(root, listFile), `${JSON.stringify(list, null, 2)}\n`)
  console.log(`${name} is taken in as ${version}; correct its versionSaid in ${listFile} if the text changed`)
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  if (process.argv[2] === '--accept') {
    accept(process.argv[3], process.argv[4])
  } else {
    const problems = pinnedProblems()
    problems.forEach((problem) => console.log(problem))
    console.log(problems.length ? `pinned: ${problems.length} not as taken in` : 'pinned: everything is as it was taken in')
    process.exitCode = problems.length ? 1 : 0
  }
}
