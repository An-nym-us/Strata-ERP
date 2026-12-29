// The reading of third_party's headers (tools/outside.mjs): which headers it takes, and which lines of a compiler it counts and
// under which name. That the compilers speak at all it proves in each run, by a header that is wrong on purpose.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { includedHeaders, saidOf } from '../outside.mjs'

test('the headers read are those our code includes and third_party has, each once', () => {
  const texts = ['#include <pugixml.hpp>\n  #  include <nlohmann/json.hpp>\n#include <vector>\n// #include <miniz.h>\n', '#include "pugixml.hpp"\n#include "views/Views.h"\n']
  const there = ['third_party/miniz/miniz.h', 'third_party/nlohmann/json.hpp', 'third_party/pugixml/pugixml.hpp']
  assert.deepEqual(includedHeaders(texts, there), [['nlohmann/json.hpp', 'third_party/nlohmann/json.hpp'], ['pugixml.hpp', 'third_party/pugixml/pugixml.hpp']])
  assert.deepEqual(includedHeaders(['#include <xpugixml.hpp>\n'], there), [])
  assert.deepEqual(includedHeaders([], there), [])
})

test('a warning counts once under its name, in the headers asked for alone, whichever compiler says it', () => {
  const cl = 'C:\\work\\third_party\\miniz\\miniz.h(12): warning C4820: padding'
  const clOfOlder = 'C:\\work\\third_party\\miniz\\miniz.h(12,3) : warning C4365: signs'
  const clang = 'C:\\work\\third_party\\miniz\\miniz.h:12:3: warning: old [-Wold-style-cast]'
  const gcc = '/work/third_party/miniz/miniz.h:12:3: warning: overflow [-Wstrict-overflow=]'
  const others = ['/usr/include/c++/15/string:1:2: warning: one [-Wpadded]', '/work/third_party/miniz/miniz.h:12:3: note: here [-Wpadded]', 'In file included from /work/third_party/miniz/miniz.h:3:', '']
  assert.deepEqual(saidOf([cl, clOfOlder, clang, gcc, gcc, ...others].join('\r\n'), '/third_party/miniz/'), [['C4820', cl], ['C4365', clOfOlder], ['old-style-cast', clang], ['strict-overflow', gcc]])
  assert.deepEqual(saidOf(gcc, '/third_party/httplib/'), [])
})
