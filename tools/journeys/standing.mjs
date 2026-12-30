// What a page of the walk is doing while it gives no answer: running a script without end, or waiting for something. Without this
// a page that stands still says neither which screen it was, nor what it was asked, nor where in our code it stands. What the
// computer itself was doing stands beside it: one that others keep busy lets a page wait as well.
import { execFile } from 'node:child_process'
import { readFileSync, readdirSync } from 'node:fs'
import { cpus, freemem, platform } from 'node:os'
import { promisify } from 'node:util'

const PAUSED = 10000 // how long a running script is given to be stopped at its next statement
const SYSTEM_ANSWERS = 60000 // how long the system is given to list its processes, on a full computer
const GIGABYTE = 2 ** 30
const WATCHED = 3000 // over how long the browser's processes are watched, for the processor's time they take

const later = (ms, value) => new Promise((done) => {
  setTimeout(done, ms, value)
})
const nameOf = ({ functionName, url, location }) => `${functionName || 'a function without a name'} (${url.replace(/^https?:\/\/[^/]+/u, '')}:${location.lineNumber + 1}:${location.columnNumber + 1})`

// The functions a page's script is in, the innermost first; [] when none is running. The page goes on after.
async function runningIn(chrome, sessionId, most) {
  let heard = () => {}
  const paused = new Promise((done) => {
    heard = done
  })
  chrome.listen(({ method, params, sessionId: from }) => method === 'Debugger.paused' && from === sessionId && heard(params.callFrames))
  chrome.send('Debugger.pause', {}, sessionId).catch(() => heard([]))
  const frames = await Promise.race([paused, later(most, null)])
  if (frames) {
    chrome.send('Debugger.resume', {}, sessionId).catch(() => null) // it is not waited for: the page may not answer that either
  }
  return frames || []
}

// Every process of the computer as the system knows it: Map of its number to { parent, type, spent: milliseconds of a processor }.
// The system is asked, not the browser: when that stands still as a whole it does not even say this of itself.
const LISTED = `$now = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds(); "$now"; Get-CimInstance Win32_Process | ForEach-Object {
  '{0} {1} {2} {3}' -f $_.ProcessId, $_.ParentProcessId, [long](($_.UserModeTime + $_.KernelModeTime) / 10000), $(if ($_.CommandLine -match '--type=([\\w-]+)') { $matches[1] } else { 'main' }) }`
async function windowsProcesses(most) {
  const { stdout } = await promisify(execFile)('powershell', ['-NoProfile', '-NonInteractive', '-Command', LISTED], { timeout: most, maxBuffer: 1 << 24 })
  const [at, ...lines] = stdout.trim().split(/\r?\n/u)
  return { at: Number(at), all: new Map(lines.map((line) => line.split(' ')).map(([id, parent, spent, type]) => [Number(id), { parent: Number(parent), spent: Number(spent), type }])) }
}
function linuxProcess(id) {
  try {
    const words = readFileSync(`/proc/${id}/stat`, 'utf8').split(') ').at(-1).split(' ') // from its state on: the parent next, its time in ticks from the 12th
    const type = /--type=([\w-]+)/u.exec(readFileSync(`/proc/${id}/cmdline`, 'utf8'))
    return [[id, { parent: Number(words[1]), spent: 10 * (Number(words[11]) + Number(words[12])), type: type ? type[1] : 'main' }]]
  } catch {
    return [] // it ended meanwhile
  }
}
const linuxProcesses = () => ({ at: Date.now(), all: new Map(readdirSync('/proc').filter((name) => /^\d+$/u.test(name)).flatMap((name) => linuxProcess(Number(name)))) })
// `most`: how long it may take, in milliseconds; 0 is as long as it needs.
export const systemProcesses = async (most = SYSTEM_ANSWERS) => (platform() === 'win32' ? windowsProcesses(most) : linuxProcesses())

// How much of a processor the process `first` and each one it began take, the busiest first.
export async function busyProcesses(first, watched, readAll = () => systemProcesses()) {
  const before = await readAll()
  await later(watched)
  const now = await readAll()
  const known = new Set(now.all.has(first) ? [first] : [])
  known.forEach((id) => now.all.forEach(({ parent }, child) => parent === id && known.add(child))) // those added are gone through as well
  const ours = [...known].map((id) => ({ id, ...now.all.get(id) })).map(({ id, type, spent }) => ({ id, type, share: Math.round((100 * (spent - (before.all.get(id)?.spent ?? 0))) / Math.max(1, now.at - before.at)) }))
  return { count: ours.length, busy: ours.filter((one) => one.share > 5).sort((one, other) => other.share - one.share).slice(0, 4) }
}

// How busy the whole computer is meanwhile, whoever works on it.
async function computerLoad(watched) {
  const read = () => cpus().reduce((sum, { times }) => ({ idle: sum.idle + times.idle, all: sum.all + Object.values(times).reduce((one, other) => one + other, 0) }), { idle: 0, all: 0 })
  const before = read()
  await later(watched)
  const now = read()
  const share = (now.idle - before.idle) / Math.max(1, now.all - before.all) // of the time nobody used
  return `the computer's ${cpus().length} processors are ${100 - Math.round(100 * share)} % busy, ${(freemem() / GIGABYTE).toFixed(1)} GB of its memory is free`
}

// In words. `chrome` is the connection (screens.mjs), `page` the page that stands, `asked` what it was asked, `browser` the number
// of the browser's own process.
export async function whatStands(chrome, page, asked, { browser, paused = PAUSED, watched = WATCHED, readAll = systemProcesses }) {
  const load = computerLoad(watched)
  const processes = await busyProcesses(browser, watched, readAll).then(
    ({ count, busy }) => (count ? `of the browser's ${count} processes ${busy.length ? busy.map((one) => `${one.type} ${one.id} takes ${one.share} % of a processor`).join(', ') : 'none works'}` : 'the browser is gone'),
    (error) => `the system does not say what the browser's processes do (${error.message})`,
  )
  const frames = await runningIn(chrome, page.sessionId, paused)
  const script = frames.length ? `a script runs in ${frames.slice(0, 12).map(nameOf).join(' < ')}` : 'no script of the page runs'
  return `${page.name}, ${page.where}: no answer yet to ${asked.slice(0, 400)}; ${script}; ${processes}; ${await load}`
}
