// Builds an editor with Vite and writes its files into one C++ file:
//   node pack.mjs <the editor's folder> <the file to write> <the function that gives the files>
// Vite and Vue are the client's own (client/node_modules).
import { mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { extname, join, relative, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

const [folder, target, name] = process.argv.slice(2)
const client = resolve(import.meta.dirname, '../../../client')
const { build } = await import(pathToFileURL(join(client, 'node_modules/vite/dist/node/index.js')))

const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.svg': 'image/svg+xml',
}

const out = mkdtempSync(join(tmpdir(), 'studio-editor-'))
try {
  await build({ root: folder, configFile: join(folder, 'vite.config.mjs'), logLevel: 'warn', build: { outDir: out, emptyOutDir: true } })
  const files = readdirSync(out, { recursive: true, withFileTypes: true }).filter((entry) => entry.isFile())
  const paths = files.map((entry) => join(entry.parentPath, entry.name)).sort()
  const arrays = []
  const rows = []
  paths.forEach((path, at) => {
    const type = TYPES[extname(path)]
    if (!type) {
      throw new Error(`${path}: pack.mjs does not know what kind of file this is`)
    }
    const bytes = readFileSync(path)
    const lines = []
    for (let from = 0; from < bytes.length; from += 40) {
      lines.push(`${[...bytes.subarray(from, from + 40)].join(',')},`)
    }
    arrays.push(`constexpr std::array<unsigned char, ${bytes.length + 1}> File${at} = {{\n${lines.join('\n')}\n0}};`)
    rows.push(`\t\t{.Name = "${relative(out, path).replaceAll('\\', '/')}", .Type = "${type}", .Bytes = Strata::Detail::TextFrom(File${at}.data(), File${at}.size() - 1)},`)
  })
  writeFileSync(
    target,
    `// Written by the build (apps/studio/editor/pack.mjs): the files of an editor.
#include <Strata/Sdk.h>
#include <studio/Editor.h>

#include <array>

Strata::TListView<const Studio::FPackedFile> ${name}();

namespace
{
${arrays.join('\n')}
} // namespace

Strata::TListView<const Studio::FPackedFile> ${name}()
{
	static const std::array<Studio::FPackedFile, ${rows.length}> Files{{
${rows.join('\n')}
	}};
	return Files;
}
`,
  )
} finally {
  rmSync(out, { recursive: true, force: true })
}
