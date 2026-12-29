// Host monitoring agent: posts a report with only host data, using os and statfs, to the monitor hub every interval.
import os from 'node:os'
import { statfs } from 'node:fs/promises'
import { pathToFileURL } from 'node:url'

import { again } from './src/again.mjs'
import { endWithFailure, readSenderOption, sendReport, waitForSeconds } from './src/command-line.mjs'

export const DEFAULT_REPORT_URL = 'http://127.0.0.1:8790/report'
export const DEFAULT_AGENT_INTERVAL_SECONDS = 1
const USAGE = 'usage: node agent.mjs --key-file <file> [--url <report-url>] [--server <name>] [--interval <seconds>] [--path <filesystem-path>] [--help]'

// Turns a hostname into a valid source name without changing ordinary host names.
export function normalizedServerName(hostname) {
  const cleaned = String(hostname ?? '').replace(/[^A-Za-z0-9._-]/gu, (sign) => '-'.repeat(sign.length)).slice(0, 64)
  return cleaned || 'host-agent'
}

// Sums idle and total CPU jiffies across all cores in an os.cpus() snapshot.
export function totalCpuTimes(cpuList) {
  let idle = 0
  let total = 0
  for (const cpu of cpuList) {
    const {times} = cpu
    idle += Number(times.idle) || 0
    total += (Number(times.user) || 0) + (Number(times.nice) || 0) + (Number(times.sys) || 0) + (Number(times.idle) || 0) + (Number(times.irq) || 0)
  }
  return { idle, total }
}

// Computes CPU percent across all cores from two snapshots; zero elapsed time counts as idle.
export function cpuPercentBetween(before, after) {
  const totalDelta = after.total - before.total
  const idleDelta = after.idle - before.idle
  if (!(totalDelta > 0)) {
    return 0
  }
  const percent = Math.min(100, Math.max(0, 100 * (1 - (idleDelta / totalDelta))))
  return Number(percent.toFixed(2))
}

// Reads memory, disk and CPU usage into the contract's host block.
export async function readHostSnapshot({ previousCpus, currentCpus, filesystemPath = process.cwd() }) {
  const disk = await statfs(filesystemPath)
  const blockSize = Number(disk.bsize)
  const diskTotal = Number(disk.blocks) * blockSize
  const diskFree = Number(disk.bavail) * blockSize
  const memoryTotal = os.totalmem()
  const memoryUsed = Math.max(0, memoryTotal - os.freemem())
  return {
    cpu_percent: cpuPercentBetween(totalCpuTimes(previousCpus), totalCpuTimes(currentCpus)),
    memory_used_bytes: Math.round(memoryUsed),
    memory_total_bytes: Math.round(memoryTotal),
    disk_free_bytes: Math.max(0, Math.round(diskFree)),
    disk_total_bytes: Math.max(0, Math.round(diskTotal)),
  }
}

// Builds the minimal valid report an agent without Strata sends.
export function buildAgentReport({ server, host, sentAt = new Date() }) {
  return { format: 1, server, sent_at: sentAt.toISOString(), host }
}

// Posts one report with its server's key (src/command-line.mjs).
export const sendAgentReport = sendReport

// Reads the command line: report URL, optional source name, interval, filesystem path and help.
export function readAgentOptions(argumentsList) {
  const options = {
    url: DEFAULT_REPORT_URL,
    server: normalizedServerName(os.hostname()),
    intervalSeconds: DEFAULT_AGENT_INTERVAL_SECONDS,
    filesystemPath: process.cwd(),
    help: false,
  }
  for (let index = 0; index < argumentsList.length; index += 1) {
    const argument = argumentsList[index]
    if (argument === '--help') {
      options.help = true
      continue
    }
    const value = argumentsList[index + 1]
    if (value === undefined) {
      throw new Error(USAGE)
    }
    index += 1
    if (argument === '--path') {
      options.filesystemPath = value
    } else if (!readSenderOption(options, argument, value)) {
      throw new Error(USAGE)
    }
  }
  if (!options.help && !options.key) {
    throw new Error(`--key-file is required\n${USAGE}`)
  }
  return options
}

// Measures each interval's CPU time from os.cpus(), then posts a host-only report and keeps going.
export async function runAgent(options) {
  let previousCpus = os.cpus()
  console.log(`Strata agent "${options.server}" reporting to ${options.url} every ${options.intervalSeconds} s`)
  const cpusAfterInterval = () => waitForSeconds(options.intervalSeconds).then(() => os.cpus())
  for await (const currentCpus of again(cpusAfterInterval)) {
    try {
      const host = await readHostSnapshot({ previousCpus, currentCpus, filesystemPath: options.filesystemPath })
      const report = buildAgentReport({ server: options.server, host, sentAt: new Date() })
      await sendAgentReport(options.url, report, options.key)
    } catch (error) {
      console.error(`monitor agent: ${error.message}`)
    }
    previousCpus = currentCpus
  }
}

// Runs only when invoked as the command-line program, not when imported by tests.
async function runAgentProgram() {
  try {
    const options = readAgentOptions(process.argv.slice(2))
    if (options.help) {
      console.log(USAGE)
      return
    }
    await runAgent(options)
  } catch (error) {
    endWithFailure('monitor agent', error)
  }
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  await runAgentProgram()
}
