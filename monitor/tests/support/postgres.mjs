// A PostgreSQL of a test's own, in a temporary folder, for the tests that run where STRATA_PG_ROOT names an installation.
import { execFileSync } from 'node:child_process'
import { appendFileSync, existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { delimiter, join } from 'node:path'

export const PG_ROOT = process.env.STRATA_PG_ROOT
// What a test that needs it is given beside its name.
export const NEEDS_POSTGRES = { skip: PG_ROOT ? false : 'STRATA_PG_ROOT is not set' }

// A port on this computer that nobody uses now.
export function findFreePort() {
  return new Promise((done, failed) => {
    const server = createServer()
    server.once('error', failed)
    server.listen(0, '127.0.0.1', () => {
      const { port } = server.address()
      server.close(() => done(port))
    })
  })
}

// Finds the platform's PostgreSQL executable name inside an installation root.
function postgresToolPath(root, toolName) {
  return join(root, 'bin', process.platform === 'win32' ? `${toolName}.exe` : toolName)
}

// How long pg_ctl waits for the server to start or stop, in seconds. It ends at once when the server does, so this only
// has to be longer than any busy computer needs.
const PATIENCE = '3600'

// Runs initdb or pg_ctl with a useful error and the installation's bin folder first on PATH. It is waited for however long it
// takes: both end by themselves, and on a busy computer initdb alone was seen to need more than three minutes.
function runPostgresTool(root, toolName, argumentsList) {
  try {
    return execFileSync(postgresToolPath(root, toolName), argumentsList, {
      encoding: 'utf8',
      windowsHide: true,
      env: {
        ...process.env,
        PATH: `${join(root, 'bin')}${delimiter}${process.env.PATH ?? ''}`,
      },
    })
  } catch (error) {
    const output = [error.stderr, error.stdout].filter(Boolean).join('\n').trim()
    throw new Error(`${toolName} failed: ${output || error.message}`, { cause: error })
  }
}

// Says whether this installation ships the optional pg_stat_statements library.
function hasStatementsLibrary(root) {
  const fileName = process.platform === 'win32' ? 'pg_stat_statements.dll' : 'pg_stat_statements.so'
  return [join(root, 'lib', fileName), join(root, 'lib', 'postgresql', fileName)].some((candidate) => existsSync(candidate))
}

// Deletes a folder. Windows lets go of a stopped server's log only a while later on a busy computer.
function removeWhenFree(folder) {
  const until = Date.now() + 120000
  for (;;) {
    try {
      rmSync(folder, { recursive: true, force: true })
      return
    } catch (error) {
      if (Date.now() > until) {
        throw error
      }
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 250)
    }
  }
}

// Starts a private PostgreSQL in a temporary folder, on the port STRATA_MONITOR_PG_PORT names or a free one, and gives its
// port and a stop-and-delete function.
export async function startTemporaryPostgres(root = PG_ROOT) {
  const port = Number(process.env.STRATA_MONITOR_PG_PORT) || await findFreePort()
  const folder = mkdtempSync(join(tmpdir(), 'strata-monitor-pg-'))
  const dataFolder = join(folder, 'data')
  const logFile = join(folder, 'postgres.log')
  const statementsPreloaded = hasStatementsLibrary(root)
  const removeFolder = () => removeWhenFree(folder)
  try {
    runPostgresTool(root, 'initdb', ['-D', dataFolder, '-U', 'postgres', '--auth=trust', '--encoding=UTF8', '--locale=C', '--no-sync'])
    const serverSettings = [`port = ${port}`, "listen_addresses = '127.0.0.1'"]
    if (statementsPreloaded) {
      serverSettings.push("shared_preload_libraries = 'pg_stat_statements'")
    }
    appendFileSync(join(dataFolder, 'postgresql.conf'), `\n${serverSettings.join('\n')}\n`, 'utf8')
    // Without pipes: on Windows the server keeps pg_ctl's, and reading them would wait until it stops. It writes to logFile.
    try {
      execFileSync(postgresToolPath(root, 'pg_ctl'), ['-D', dataFolder, '-l', logFile, '-w', '-t', PATIENCE, 'start'], { stdio: 'ignore', windowsHide: true })
    } catch (error) {
      throw new Error(`pg_ctl could not start PostgreSQL: ${existsSync(logFile) ? readFileSync(logFile, 'utf8').slice(-2000) : error.message}`, { cause: error })
    }
  } catch (error) {
    try {
      runPostgresTool(root, 'pg_ctl', ['-D', dataFolder, '-m', 'immediate', '-w', '-t', '10', 'stop'])
    } catch {
      // The server may never have started; the original error is the one worth reporting.
    }
    try {
      removeFolder()
    } catch {
      // Best-effort cleanup of a server that did not start.
    }
    throw error
  }
  return {
    port,
    statementsPreloaded,
    stop() {
      try {
        runPostgresTool(root, 'pg_ctl', ['-D', dataFolder, '-m', 'fast', '-w', '-t', PATIENCE, 'stop'])
      } catch {
        // Cleanup still removes the folder below; the stop attempt was made.
      }
      removeFolder()
    },
  }
}
