// The text rules check.mjs applies to C++ source: direct storage reads that need an "access:" comment,
// and memory held by hand. Kept apart so the tools' own tests can call them on small texts.

// Every virtual method of IStore that reads stored data, as src/storage/Store.h declares it.
export const STORE_READ_METHODS = ['Read', 'Search', 'SearchRead', 'Count', 'Group', 'RelRead', 'Children', 'LoadApps', 'LockUnchanged', 'KeptSecret']

// The other virtual methods of IStore: transactions, schema changes, writes, and the connection's own state or identity.
export const STORE_OTHER_METHODS = [
  'Connect', 'Begin', 'Commit', 'Rollback', 'Savepoint', 'RollbackTo', 'Release', 'LimitTime', 'Alive', 'Reusable',
  'EnsureTable', 'DeleteStored', 'NoteMovesDone', 'EnsureReference', 'DropReference', 'Insert', 'InsertAt', 'Update', 'UpdateRows',
  'Remove', 'BeginBatch', 'EndBatch', 'EnsureIndex', 'EnsureConstraints', 'EnsureRelation', 'RelAdd', 'RelRemove', 'LockRow',
  'Increment', 'AddTo', 'LockKey', 'TakeFromCounter', 'CounterTaken', 'ForgetCounter', 'EnsureWatched', 'ChangesNoted', 'Fingerprint', 'ClockMicros', 'SaveApps',
]

// The virtual methods `header` declares, in order; the destructor is left out.
export function storeMethods(header) {
  return header
    .split('\n')
    .filter((line) => /^\s*virtual\s/.test(line))
    .map((line) => /([~A-Za-z_]\w*)\s*\(/.exec(line)?.[1])
    .filter((name) => name && name !== '~IStore')
}

// What the lists above miss or still hold: a virtual of IStore put in neither list, or a name Store.h no longer declares.
export function storeMethodProblems(header) {
  const declared = storeMethods(header)
  const listed = [...STORE_READ_METHODS, ...STORE_OTHER_METHODS]
  return [
    ...declared
      .filter((name) => !listed.includes(name))
      .map((name) => `src/storage/Store.h: IStore::${name} is new: put it in STORE_READ_METHODS or STORE_OTHER_METHODS in tools/rules.mjs`),
    ...listed
      .filter((name) => !declared.includes(name))
      .map((name) => `tools/rules.mjs lists IStore::${name}, which no longer exists in src/storage/Store.h`),
  ]
}

// The read methods of IStore that `header` declares.
export function storeReadMethods(header) {
  const declared = storeMethods(header)
  return STORE_READ_METHODS.filter((name) => declared.includes(name))
}

// The direct storage reads in `text` without an "// access:" comment on their line or one of the three above.
export function unmarkedReads(file, text, readMethods = STORE_READ_METHODS) {
  const lines = text.split('\n')
  const calls = new RegExp(`\\b(Store|Schema|LiveSchema)(\\(\\))?(\\.|->)(?:${readMethods.join('|')})\\(`)
  const found = []
  lines.forEach((line, at) => {
    if (calls.test(line) && !lines.slice(Math.max(0, at - 3), at + 1).some((near) => /\/\/ access:/.test(near))) {
      found.push(`${file}:${at + 1} reads storage directly without an "// access:" comment saying which check covers it`)
    }
  })
  return found
}

// The same text with comments and string or character literals blanked out; line breaks stay, so line numbers do.
function codeWithoutCommentsOrTexts(text) {
  return text.replace(/R"([^\s()\\]{0,16})\([\s\S]*?\)\1"|\/\*[\s\S]*?\*\/|\/\/[^\n]*|"(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*'/g, (found) => found.replace(/[^\n]/g, ' '))
}

// A new expression (default-initialised, an array, or placement new), delete, or malloc/calloc/realloc/free.
// The prefix leaves out names ending in "new", member access and operator new; delete leaves out "= delete".
const BY_HAND = /(^|[^\w.>:]|::)(?<!operator\s)new(?:\s*\([^;{}]*\))?\s+(?:::)?[A-Za-z_][\w:<>]*|(^|[^\w=])delete(\s*\[\])?\s+[A-Za-z_(*]|(^|[^\w.>])(malloc|calloc|realloc|free)\s*\(/

// The hand-written memory in `text`: one problem for each line that holds it.
export function handWrittenMemory(file, text) {
  const found = []
  codeWithoutCommentsOrTexts(text)
    .split('\n')
    .forEach((line, at) => {
      if (BY_HAND.test(line)) {
        found.push(`${file}:${at + 1} holds memory by hand: use a smart pointer or a container, or name the file in tools/lists/own-memory.txt with why`)
      }
    })
  return found
}
