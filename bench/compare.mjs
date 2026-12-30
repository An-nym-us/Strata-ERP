// What a switch of the build costs in speed: runs the same benchmark built without it and with it, by turns, so that whatever else
// the computer does falls on both alike, and says for each line of its report the quickest of all rounds and how much slower the
// second is. Give the computer nothing else to do meanwhile. The programs are made with, say, -DSTRATA_PROTECT=all and the same
// list without one of its names (cmake/StrataApp.cmake), in a build folder each.
//
//   node bench/compare.mjs <program without> <program with> [rounds, or 9] [what both are given ...]
import { spawnSync } from 'node:child_process'
import { fileURLToPath } from 'node:url'

// The lines of a benchmark's report that end in a time, as [what was timed, how long]; a line without one is a heading.
export const timesIn = (report) => [...report.matchAll(/^ *(\S.*?) +(\d+(?:\.\d+)?) (?:ns|ms|s)\r?$/gmu)].map(([, what, time]) => [what, Number(time)])

// The quickest time of each line over several reports.
export function quickest(reports) {
  const best = new Map()
  for (const [what, time] of reports.flatMap(timesIn)) {
    best.set(what, Math.min(time, best.get(what) ?? Infinity))
  }
  return best
}

// Each line that both have, with its two times and the difference in percent.
export function compared(without, withIt) {
  const after = quickest(withIt)
  return [...quickest(without)].filter(([what]) => after.has(what)).map(([what, time]) => ({ what, without: time, with: after.get(what), percent: time ? ((after.get(what) / time) - 1) * 100 : 0 }))
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [without, withIt, rounds = '9', ...given] = process.argv.slice(2)
  const reports = { [without]: [], [withIt]: [] }
  for (let round = 0; round < Number(rounds); round += 1) {
    for (const program of round % 2 ? [withIt, without] : [without, withIt]) {
      const run = spawnSync(program, given, { encoding: 'utf8' })
      if (run.status !== 0) {
        console.log(`error: ${program}: ${run.error?.message ?? run.stdout + run.stderr}`)
        process.exit(1)
      }
      reports[program].push(run.stdout)
    }
  }
  console.log(`${'the quickest of'.padEnd(56)} ${rounds.padStart(3)} rounds: without, with`)
  compared(reports[without], reports[withIt]).forEach((one) => console.log(`${one.what.padEnd(66)} ${String(one.without).padStart(10)} ${String(one.with).padStart(10)} ${one.percent >= 0 ? '+' : ''}${one.percent.toFixed(1)}%`))
}
