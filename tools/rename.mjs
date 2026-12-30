// Gives names in the C++ clearer ones: the renames tools/lists/renamed.txt lists and the last commit has not.
//
//   node tools/rename.mjs          changes the files
//   node tools/rename.mjs --try    only says how often each would be changed, and which cannot be
//
// Write "old new" into tools/lists/renamed.txt first, one to a line, with a pattern for the files after it when the old
// name means something else in others. A new name is one its files have not yet, so that two things never become one. Texts and comments are left alone. Build and run the tests afterwards.
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'

import { projectFiles, read, renameClashes, renamedCode, renamesFor, renamesSince, root } from './lib.mjs'

const renames = renamesSince('HEAD')
const files = projectFiles().filter((file) => /^(src|include|apps|tests|bench)\/.*\.(cpp|h)$/u.test(file))
const texts = new Map(files.map((file) => [file, read(file)]))
const clashes = renameClashes(texts, renames)
console.log(clashes.map((one) => `cannot: ${one}`).join('\n'))
const uses = new Map()
for (const [file, text] of texts) {
  const wanted = renamesFor(file, renames)
  const made = renamedCode(text, {
    get: (word) => {
      const name = wanted.get(word)
      if (name) {
        uses.set(`${word} -> ${name}`, (uses.get(`${word} -> ${name}`) || 0) + 1)
      }
      return name
    },
  })
  if (made !== text && !clashes.length && !process.argv.includes('--try')) {
    writeFileSync(join(root, file), made)
  }
}
console.log([...uses].map(([what, count]) => `${what} (${count})`).join(', '))
process.exitCode = clashes.length ? 1 : 0
