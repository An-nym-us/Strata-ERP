// Reads monitor.conf: [options] settings, [watch:<name>] PostgreSQL watches with each password_file, [server:<name>] report
// keys and databases of the Strata servers, and [viewer:<login>] logins for the page.
import { readFileSync } from 'node:fs'
import { dirname, resolve } from 'node:path'

import { createProxyList } from './addresses.mjs'
import { LEAST_KEY_LENGTH, MOST_KEY_LENGTH, isPasswordHash, isReportKey } from './keys.mjs'
import { isValidSourceName } from './names.mjs'
import { DEFAULT_SILENT_AFTER_SECONDS } from './sources.mjs'

const OPTION_KEYS = new Set([
  'http_interface',
  'http_port',
  'silent_after',
  'keep_days',
  'keep_megabytes',
  'collect_seconds',
  'database_size_seconds',
  'db_host',
  'db_port',
  'db_name',
  'db_user',
  'db_password',
  'db_ca_file',
  'tls_certificate',
  'tls_key',
  'proxy_from',
])
const SECTION_KEYS = {
  watch: new Set(['host', 'port', 'user', 'database', 'password_file', 'ca_file']),
  server: new Set(['key_file', 'databases']),
  viewer: new Set(['password_hash']),
}
// Databases one server may report for.
export const MOST_DATABASES = 200
const MOST_NAME_LENGTH = 64
const LOGIN_PATTERN = /^[A-Za-z0-9._@-]{1,64}$/u

const DEFAULTS = {
  httpInterface: '127.0.0.1',
  httpPort: 8790,
  silentAfterSeconds: DEFAULT_SILENT_AFTER_SECONDS,
  keepDays: 90,
  keepMegabytes: 300,
  collectSeconds: 5,
  databaseSizeSeconds: 60,
  dbHost: 'localhost',
  dbPort: 5432,
  dbName: 'strata_monitor',
  dbUser: 'strata_monitor',
  dbPassword: '',
}

// Turns one settings-file line into a key and value, rejecting malformed assignments.
function splitConfigurationLine(text) {
  const found = /^([^=:]+)[=:](.*)$/u.exec(text)
  if (!found) {
    throw new Error('has to be "name = value"')
  }
  const name = found[1].trim().toLowerCase()
  if (!name) {
    throw new Error('has no setting name')
  }
  return { name, value: found[2].trim() }
}

// Adds a setting to its section, catching unknown or repeated names with the line that caused it.
function addConfigurationValue(target, kind, name, value, lineNumber) {
  const allowed = kind === 'options' ? OPTION_KEYS : SECTION_KEYS[kind]
  if (!allowed.has(name)) {
    throw new Error(`line ${lineNumber}: ${kind === 'options' ? '[options]' : kind} does not know "${name}"`)
  }
  if (target.has(name)) {
    throw new Error(`line ${lineNumber}: "${name}" is given more than once`)
  }
  target.set(name, { value, lineNumber })
}

// Opens [options] or [watch:<name>] and returns the section that receives following settings.
function openConfigurationSection(label, options, sections, state, lineNumber) {
  const words = label.trim()
  if (words.toLowerCase() === 'options') {
    if (state.optionsSeen) {
      throw new Error(`line ${lineNumber}: [options] is given more than once`)
    }
    state.optionsSeen = true
    return { kind: 'options', target: options }
  }
  const kind = words.slice(0, Math.max(words.indexOf(':'), 0))
  if (Object.hasOwn(SECTION_KEYS, kind)) {
    const name = words.slice(kind.length + 1)
    if (kind === 'viewer' ? !LOGIN_PATTERN.test(name) : !isValidSourceName(name)) {
      throw new Error(`line ${lineNumber}: ${kind} name must be 1 to 64 letters, digits, dots, underscores or hyphens, and not . or ..`)
    }
    if (sections[kind].has(name)) {
      throw new Error(`line ${lineNumber}: ${kind} "${name}" is given more than once`)
    }
    const target = new Map()
    sections[kind].set(name, target)
    return { kind, target, name }
  }
  throw new Error(`line ${lineNumber}: unknown section "[${words}]"`)
}

// Parses the file's text into raw option and watch maps without reading password files yet.
export function parseMonitorConfiguration(text) {
  const options = new Map()
  const sections = { watch: new Map(), server: new Map(), viewer: new Map() }
  const state = { optionsSeen: false }
  let section = null
  const lines = text.replace(/^\uFEFF/u, '').split(/\r?\n/u)
  for (let index = 0; index < lines.length; index += 1) {
    const lineNumber = index + 1
    const words = lines[index].trim()
    if (!words || words.startsWith('#') || words.startsWith(';')) {
      continue
    }
    if (words.startsWith('[') && words.endsWith(']')) {
      section = openConfigurationSection(words.slice(1, -1), options, sections, state, lineNumber)
      continue
    }
    if (!section) {
      throw new Error(`line ${lineNumber}: [options] is missing above this setting`)
    }
    let entry
    try {
      entry = splitConfigurationLine(words)
    } catch (error) {
      throw new Error(`line ${lineNumber}: ${error.message}`, { cause: error })
    }
    addConfigurationValue(section.target, section.kind, entry.name, entry.value, lineNumber)
  }
  if (!state.optionsSeen) {
    throw new Error('[options] is missing')
  }
  return { options, watches: sections.watch, servers: sections.server, viewers: sections.viewer }
}

// Reads a bounded positive integer setting and returns its default when absent.
function readIntegerSetting(settings, key, fallback, least, most) {
  const entry = settings.get(key)
  if (!entry) {
    return fallback
  }
  if (!/^\d+$/u.test(entry.value)) {
    throw new Error(`line ${entry.lineNumber}: ${key} must be a whole number`)
  }
  const number = Number(entry.value)
  if (!Number.isSafeInteger(number) || number < least || number > most) {
    throw new Error(`line ${entry.lineNumber}: ${key} must be between ${least} and ${most}`)
  }
  return number
}

// Reads a text setting, rejecting an empty value unless an empty string is meaningful.
function readTextSetting(settings, key, fallback, allowEmpty = false) {
  const entry = settings.get(key)
  if (!entry) {
    return fallback
  }
  if (!allowEmpty && entry.value === '') {
    throw new Error(`line ${entry.lineNumber}: ${key} must not be empty`)
  }
  return entry.value
}

// The words of a setting that holds several, a comma between them; none when it is left out.
function readListSetting(settings, key) {
  const text = settings.get(key)?.value
  return text ? text.split(',').map((word) => word.trim()) : []
}

// The proxies whose X-Forwarded-For is believed (addresses.mjs): nobody unless they are named.
function readProxies(settings) {
  try {
    return createProxyList(readListSetting(settings, 'proxy_from'))
  } catch (error) {
    throw new Error(`line ${settings.get('proxy_from').lineNumber}: proxy_from: ${error.message}`, { cause: error })
  }
}

// Applies option defaults and range checks to the parsed [options] section.
function readMonitorOptions(settings) {
  return {
    httpInterface: readTextSetting(settings, 'http_interface', DEFAULTS.httpInterface),
    httpPort: readIntegerSetting(settings, 'http_port', DEFAULTS.httpPort, 1, 65535),
    silentAfterSeconds: readIntegerSetting(settings, 'silent_after', DEFAULTS.silentAfterSeconds, 1, Number.MAX_SAFE_INTEGER),
    keepDays: readIntegerSetting(settings, 'keep_days', DEFAULTS.keepDays, 1, Number.MAX_SAFE_INTEGER),
    keepMegabytes: readIntegerSetting(settings, 'keep_megabytes', DEFAULTS.keepMegabytes, 1, 1000 * 1000),
    collectSeconds: readIntegerSetting(settings, 'collect_seconds', DEFAULTS.collectSeconds, 1, 86400),
    databaseSizeSeconds: readIntegerSetting(settings, 'database_size_seconds', DEFAULTS.databaseSizeSeconds, 1, 86400),
    dbHost: readTextSetting(settings, 'db_host', DEFAULTS.dbHost),
    dbPort: readIntegerSetting(settings, 'db_port', DEFAULTS.dbPort, 1, 65535),
    dbName: readTextSetting(settings, 'db_name', DEFAULTS.dbName),
    dbUser: readTextSetting(settings, 'db_user', DEFAULTS.dbUser),
    dbPassword: readTextSetting(settings, 'db_password', DEFAULTS.dbPassword, true),
    dbCaFile: readTextSetting(settings, 'db_ca_file', ''),
    tlsCertificate: readTextSetting(settings, 'tls_certificate', ''),
    tlsKey: readTextSetting(settings, 'tls_key', ''),
    proxies: readProxies(settings),
  }
}

// Reads a one-line secret from a file beside monitor.conf without changing spaces inside it and without showing it in errors.
function readSecretFile(where, settings, key, baseDirectory) {
  const fileSetting = settings.get(key)
  if (!fileSetting || !fileSetting.value) {
    throw new Error(`${where}: ${key} is required`)
  }
  let line
  try {
    line = readFileSync(resolve(baseDirectory, fileSetting.value), 'utf8').replace(/[\r\n]+$/u, '')
  } catch {
    throw new Error(`${where}: ${key} cannot be read`)
  }
  if (!line || /[\r\n]/u.test(line)) {
    throw new Error(`${where}: ${key} must contain one non-empty line`)
  }
  return line
}

// A watch's password, from its password_file.
function readWatchPassword(name, settings, baseDirectory) {
  return readSecretFile(`watch "${name}"`, settings, 'password_file', baseDirectory)
}

// The report key of a Strata server, from its key_file: the same text as monitor_key in that server's strata.conf.
function readServerKey(name, settings, baseDirectory) {
  const key = readSecretFile(`server "${name}"`, settings, 'key_file', baseDirectory)
  if (!isReportKey(key)) {
    throw new Error(`server "${name}": key_file must hold ${LEAST_KEY_LENGTH} to ${MOST_KEY_LENGTH} letters, digits or signs, no spaces`)
  }
  return key
}

// The name Strata reports a database under (ReportedName, src/server/MonitorReport.cpp): 64 characters at the most, for which
// the server's name is cut short.
export function reportedName(server, database) {
  const kept = database.slice(0, MOST_NAME_LENGTH - 2)
  return `${server.slice(0, MOST_NAME_LENGTH - 1 - kept.length)}.${kept}`
}

// Every name that may report, with its key: a server's own, and `<server>.<database>`, the name a Strata behind its front
// door reports each database under, for the databases written down.
function readReportKeys(servers, baseDirectory) {
  const reportKeys = new Map()
  for (const [server, settings] of servers) {
    const databases = readListSetting(settings, 'databases')
    if (databases.length > MOST_DATABASES) {
      throw new Error(`server "${server}": databases must be at most ${MOST_DATABASES}`)
    }
    const key = readServerKey(server, settings, baseDirectory)
    const wrong = databases.find((database) => !isValidSourceName(database))
    if (wrong !== undefined) {
      throw new Error(`server "${server}": database "${wrong}" must be 1 to 64 letters, digits, dots, underscores or hyphens`)
    }
    for (const name of [server, ...databases.map((database) => reportedName(server, database))]) {
      if (reportKeys.has(name)) {
        throw new Error(`server "${server}": "${name}" is given more than once`)
      }
      reportKeys.set(name, key)
    }
  }
  return reportKeys
}

// A viewer's password hash, as `node hub.mjs --hash-password` writes it.
function readViewerHash(login, settings) {
  const entry = settings.get('password_hash')
  if (!entry || !isPasswordHash(entry.value)) {
    throw new Error(`viewer "${login}": password_hash must be one that "node hub.mjs --hash-password" wrote`)
  }
  return entry.value
}

// Builds one watch connection description and resolves its password file beside monitor.conf.
function readWatchSettings(name, settings, baseDirectory) {
  const user = readTextSetting(settings, 'user', '')
  if (!user) {
    throw new Error(`watch "${name}": user is required`)
  }
  const host = readTextSetting(settings, 'host', 'localhost')
  const database = readTextSetting(settings, 'database', 'postgres')
  const port = readIntegerSetting(settings, 'port', 5432, 1, 65535)
  const caFile = readTextSetting(settings, 'ca_file', '')
  return { name, host, port, database, user, password: readWatchPassword(name, settings, baseDirectory), caFile: caFile && resolve(baseDirectory, caFile) }
}

// Reads and validates monitor.conf, loading every watch password from its password_file.
export function readMonitorConfiguration(configurationPath) {
  const absolutePath = resolve(configurationPath)
  let text
  try {
    text = readFileSync(absolutePath, 'utf8')
  } catch {
    throw new Error(`cannot read monitor configuration: ${configurationPath}`)
  }
  const parsed = parseMonitorConfiguration(text)
  const options = readMonitorOptions(parsed.options)
  const baseDirectory = dirname(absolutePath)
  const watches = [...parsed.watches].map(([name, settings]) => readWatchSettings(name, settings, baseDirectory))
  const reportKeys = readReportKeys(parsed.servers, baseDirectory)
  for (const watch of watches) {
    if (reportKeys.has(watch.name)) {
      throw new Error(`"${watch.name}" is both a watch and a server: give them different names`)
    }
  }
  const viewers = new Map([...parsed.viewers].map(([login, settings]) => [login, readViewerHash(login, settings)]))
  for (const key of ['tlsCertificate', 'tlsKey', 'dbCaFile']) {
    options[key] &&= resolve(baseDirectory, options[key])
  }
  return { ...options, watches, reportKeys, viewers }
}
