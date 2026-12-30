// Strata Insight: press or point at something in Strata, and see in a second window which functions run, in the order they run, each
// at its place in the code: the web client's and, through the request, the server's and the apps'.
//
//   node tools/insight.mjs -- -c local/strata.conf        everything: builds the traced server, starts it, the client and the window
//   node tools/insight.mjs --client http://127.0.0.1:8700 the client's functions alone, against a server that runs already
//
//   --no-build            start the traced server as it was built last
//   --build-only          build it and stop
//   --port <number>       the client's address (5174); the window has the one after it, the traced server the one after that
//
// What stands after -- goes to `strata serve`, which has to be told its database (-d or -c). The traced server is built from a copy
// of the code in a folder of its own (STRATA_INSIGHT names another): the project's files and its own build stay as they are.
import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { parseArgs } from 'node:util'

import { createHub, createKnown } from './insight/hub.mjs'
import { ofClient, readClientFile, tracedClient } from './insight/instrument-client.mjs'
import { copyInstrumented } from './insight/instrument-server.mjs'
import { projectFiles, read, root, studio, toolset } from './lib.mjs'

const HOST = '127.0.0.1'
const isWindows = process.platform === 'win32'

const { values: asked, positionals } = parseArgs({
  allowPositionals: true,
  options: { client: { type: 'string' }, 'no-build': { type: 'boolean' }, 'build-only': { type: 'boolean' }, port: { type: 'string', default: '5174' } },
})
const port = Number(asked.port)
// On Windows in the temporary folder, as the project's own builds: a deeper path is too long for cl (CMakePresets.json).
const folder = process.env.STRATA_INSIGHT || (isWindows ? join(tmpdir(), 'strata-build', 'insight') : join(root, 'build-insight'))
const [source, build, traces, list] = ['source', 'build', 'traces', 'functions.json'].map((one) => join(folder, one))

// Configures and builds the copy, the program and the apps alone: true when it is built.
function buildServer() {
  const apps = readdirSync(join(source, 'apps')).filter((one) => existsSync(join(source, 'apps', one, 'CMakeLists.txt'))).map((one) => `app_${one}`)
  const targets = ['strata', ...apps]
  const postgres = process.env.STRATA_PG_ROOT || (existsSync(join(root, 'local', 'pgsql')) ? join(root, 'local', 'pgsql') : '')
  const options = ['-DCMAKE_BUILD_TYPE=Debug', ...(postgres ? [`-DPostgreSQL_ROOT=${postgres.replaceAll('\\', '/')}`] : [])]
  if (isWindows) {
    const setUp = join(studio(), 'VC', 'Auxiliary', 'Build', 'vcvars64.bat')
    const given = [...options, '-DCMAKE_CXX_COMPILER=cl'].map((one) => `"${one}"`).join(' ')
    const line = `""${join(root, 'tools', 'build.bat')}" "${setUp}" "${source}" "${build}""`
    return spawnSync('cmd', ['/d', '/s', '/c', line], { stdio: 'inherit', windowsVerbatimArguments: true, env: { ...process.env, STRATA_TOOLSET: toolset(), STRATA_CMAKE_ARGS: given, STRATA_BUILD_ARGS: targets.join(' ') } }).status === 0
  }
  const run = (program, ...given) => spawnSync(program, given, { stdio: ['ignore', 'inherit', 'inherit'] }).status === 0
  const isSetUp = existsSync(join(build, 'build.ninja')) || run('cmake', '-S', source, '-B', build, '-G', 'Ninja', ...options)
  return isSetUp && run(process.execPath, join(root, 'tools', 'shown.mjs'), join(build, 'warnings-shown.txt'), 'cmake', '--build', build, '--target', ...targets)
}

// The functions of the traced server, once it stands built.
function builtServer() {
  if (!asked['no-build']) {
    mkdirSync(source, { recursive: true })
    const { functions, written } = copyInstrumented(source, traces)
    console.log(`insight: ${functions.length} functions of the server are followed, ${written} files changed since the last build`)
    if (!buildServer()) {
      throw new Error('the traced server could not be built: what stopped it stands above')
    }
    writeFileSync(list, JSON.stringify(functions))
  }
  if (!existsSync(list)) {
    throw new Error('there is no traced server yet: run it once without --no-build')
  }
  return JSON.parse(readFileSync(list, 'utf8'))
}

function startServer() {
  const program = join(build, isWindows ? 'strata.exe' : 'strata')
  const given = ['serve', join(build, 'apps'), '--apps-trust-folder', '--allow-unsafe-start', '--port', String(port + 2), ...positionals]
  const path = isWindows ? `${join(root, 'local', 'pgsql', 'bin')};${process.env.PATH}` : process.env.PATH
  const server = spawn(program, given, { cwd: root, stdio: ['ignore', 'inherit', 'inherit'], env: { ...process.env, PATH: path } })
  server.on('exit', (code) => {
    console.error(`insight: the traced server ended (${code})`)
    process.exitCode = code || 0
  })
  return server
}

async function main() {
  const known = createKnown(source)
  if (!asked.client) {
    known.addServer(builtServer())
    if (asked['build-only']) {
      return
    }
  }
  for (const file of projectFiles().filter((one) => /^client\/src\/.*\.(?:js|vue)$/u.test(one))) {
    known.addClient(file, readClientFile(file, read(file)))
  }
  const hub = createHub({ known, traces })
  const server = asked.client ? null : startServer()
  const { createServer } = await ofClient('vite')
  const traced = tracedClient({
    heard: (events) => hub.heard(events),
    read(file, found) {
      known.addClient(file, found)
      hub.reindex()
    },
  })
  const client = await createServer({
    root: join(root, 'client'),
    cacheDir: join(folder, 'vite'), // apart from that of `npm run dev`
    plugins: [traced],
    server: { host: HOST, port, strictPort: true, proxy: { '/api': asked.client || `http://${HOST}:${port + 2}` } },
  })
  await client.listen()
  hub.server.listen(port + 1, HOST)
  console.log(`\n  Strata, traced:  http://${HOST}:${port}\n  Insight window:  http://${HOST}:${port + 1}\n`)
  const stop = async () => {
    server?.kill('SIGTERM')
    hub.close()
    await client.close()
    process.exit()
  }
  process.once('SIGINT', stop)
  process.once('SIGTERM', stop)
}

try {
  await main()
} catch (problem) {
  console.error(`insight: ${problem.message}`)
  process.exitCode = 1
}
