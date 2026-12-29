// The PostgreSQL step of both installers against a real PostgreSQL that was set up without a language (ROADMAP 384). It is a
// server of this test's own, in the temporary folder and on a free port of this computer alone. Needs STRATA_PG_ROOT.
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { after, before, test } from 'node:test'
import { setTimeout as wait } from 'node:timers/promises'

import { untilGiven } from '../../client/src/shared/in-turn.js'
import { root } from '../lib.mjs'
import { bash, finished, forBash, linuxInstaller, linuxScript, onWindows, windowsInstaller, windowsScript } from './installers.mjs'

const pgRoot = process.env.STRATA_PG_ROOT || ''
const postgres = { skip: pgRoot ? false : 'needs STRATA_PG_ROOT' }
const tool = (name) => join(pgRoot, 'bin', process.platform === 'win32' ? `${name}.exe` : name)
const calm = Object.fromEntries(Object.entries(process.env).filter(([name]) => !/^PG/iu.test(name)))
let place = ''
let port = 0
let server = null
const clean = []

const ask = async (database, sql) => {
  const run = await finished(spawn(tool('psql'), ['-X', '-w', '-A', '-t', '-h', '127.0.0.1', '-p', String(port), '-U', 'postgres', '-d', database, '-c', sql], { env: calm }))
  return run.status === 0 ? run.stdout.trim() : `failed: ${run.stderr}`
}

before(async () => {
  if (postgres.skip) {
    return
  }
  place = mkdtempSync(join(tmpdir(), 'strata-installer-pg-'))
  const made = await finished(spawn(tool('initdb'), ['-D', join(place, 'data'), '-U', 'postgres', '-A', 'trust', '-E', 'UTF8', '--no-locale', '--no-sync'], { env: calm }))
  assert.equal(made.status, 0, made.stderr)
  // Everybody of this computer comes in without a password, but for those whose password a test is about.
  const trusted = readFileSync(join(place, 'data', 'pg_hba.conf'), 'utf8')
  writeFileSync(join(place, 'data', 'pg_hba.conf'), `host all shell_restore,shell2_restore,windows_restore,windows2_restore 127.0.0.1/32 scram-sha-256\n${trusted}`)
  port = await new Promise((done) => {
    const probe = createServer().listen(0, '127.0.0.1', () => {
      const free = probe.address().port
      probe.close(() => done(free))
    })
  })
  server = spawn(tool('postgres'), ['-D', join(place, 'data'), '-p', String(port), '-c', 'listen_addresses=127.0.0.1', '-c', 'unix_socket_directories=', '-c', 'fsync=off'], { env: calm, stdio: 'ignore' })
  await untilGiven(async () => {
    if ((await ask('postgres', 'SELECT 1')) === '1') {
      return true
    }
    assert.equal(server.exitCode, null, 'the PostgreSQL of this test ended')
    return wait(200)
  })
})

after(async () => {
  if (server) {
    await finished(spawn(tool('pg_ctl'), ['-D', join(place, 'data'), '-m', 'fast', '-w', 'stop'], { env: calm }))
  }
  if (place) {
    // Windows lets go of a stopped server's files only a while later on a busy computer: each try waits 0.2 s longer.
    rmSync(place, { recursive: true, force: true, maxRetries: 60, retryDelay: 200 })
  }
  clean.forEach((remove) => remove())
})

// The server knows no language; the database the installer made has to know Unicode's capitals all the same.
async function knowsCapitals(name) {
  assert.equal(await ask('postgres', "SELECT lower(U&'\\00C9') = U&'\\00E9'"), 'f', 'the server itself was set up without a language')
  assert.equal(await ask('postgres', `SELECT datlocprovider, datlocale, pg_get_userbyid(datdba) FROM pg_database WHERE datname = '${name}'`), 'b|C.UTF-8|strata')
  assert.equal(await ask(name, "SELECT U&'Caf\\00E9' ILIKE U&'CAF\\00C9'"), 't')
}

test('the database install.sh makes finds a word with an accent written in capitals', { skip: postgres.skip || (bash ? false : 'needs bash') }, async () => {
  const { run, remove } = linuxInstaller()
  clean.push(remove)
  const ran = await run(`
PATH="${forBash(join(pgRoot, 'bin'))}:$PATH"
make_scram_verifier() { REPLY_VALUE=$1; } # any password will do for a server that trusts this computer
DB_HOST=127.0.0.1; DB_PORT=${port}; DB_USER=strata; DB_PASSWORD=password-of-the-test; DB_SSLMODE=prefer; DB_NAME=made_by_sh; PG_ADMIN_USER=postgres
invoke_postgres_step
invoke_postgres_step`)
  assert.equal(ran.status, 0, ran.stdout + ran.stderr)
  await knowsCapitals('made_by_sh')
})

// The question is the same words in both installers; here it is put to a database as Strata leaves it.
test('a database says whether its administrator has a password of their own', { skip: postgres.skip || (bash ? false : 'needs bash') }, async () => {
  const { run, remove } = linuxInstaller()
  clean.push(remove)
  const ran = await run(`
PATH="${forBash(join(pgRoot, 'bin'))}:$PATH"
EXISTING=([db_host]=127.0.0.1 [db_port]=${port} [db_user]=postgres [db_name]=asked [db_sslmode]=prefer); find_psql
say() { if administrator_has_no_password; then printf 'none '; else printf 'has '; fi; }
tell() { run_psql postgres '' "$1" "$2" prefer 127.0.0.1 ${port}; }
say; DO_POSTGRES=1; say; DO_POSTGRES=0
tell postgres 'CREATE DATABASE asked;'; say
tell asked "CREATE TABLE res_users (id int, must_change_password bool); CREATE TABLE ir_model_data (module text, name text, res_id int); INSERT INTO res_users VALUES (1, true), (2, true);"; say
tell asked "INSERT INTO ir_model_data VALUES ('base', 'user_admin', 2);"; say
tell asked 'UPDATE res_users SET must_change_password = false WHERE id = 2;'; say
printf '\n%s\n' "$ADMINISTRATOR_QUESTION"`)
  assert.equal(ran.status, 0, ran.stdout + ran.stderr)
  const [said, ...question] = ran.stdout.trim().split('\n')
  assert.equal(said, 'has none none has none has ')
  const [, windows] = /AdministratorQuestion = "(.*)"\n/u.exec(readFileSync(windowsScript, 'utf8'))
  assert.equal(windows.replaceAll('`n', '\n'), question.join('\n'))
})

test('both installers ask about the user backups are brought back as in the words of the server', () => {
  const source = readFileSync(join(root, 'src', 'storage', 'PostgresRestoring.cpp'), 'utf8')
  const [, asked] = /RunPrepared\(("SELECT CASE WHEN current_setting\('server_version_num[^]*?),\s*(?:Named|FParams|Core)/u.exec(source)
  const question = [...asked.matchAll(/"([^"]*)"/gu)].map(([, part]) => part).join('')
  assert.match(question, /WHERE rolname = \$1$/u)
  for (const [file, sign] of [[linuxScript, /^RESTORE_USER_QUESTION="(.*)"$/mu], [windowsScript, /^\$Script:RestoreUserQuestion = "(.*)"$/mu]]) {
    assert.equal(`${sign.exec(readFileSync(file, 'utf8'))[1]}$1`, question)
  }
})

// A user that may log in and nothing else, is a member of nothing and has a member in Strata's own, with a bound on its files and on what it logs.
async function bringsBackupsBack(user, password, limit) {
  const name = `${user}_restore`
  const about = `SELECT rolcanlogin, rolsuper, rolcreatedb, rolcreaterole, rolreplication, rolbypassrls, rolconfig, (SELECT count(*) FROM pg_auth_members WHERE member = r.oid), (SELECT string_agg(pg_get_userbyid(member)::text, ',') FROM pg_auth_members WHERE roleid = r.oid) FROM pg_roles r WHERE rolname = '${name}'`
  const [rights, config, ...members] = (await ask('postgres', about)).split(/\|?(\{.*\}|\|\|)\|?/u).filter((part, at) => at !== 1 || part)
  assert.equal(rights, 't|f|f|f|f|f')
  assert.match(config, limit)
  assert.equal(members.join(''), `0|${user}`)
  const login = (given) => finished(spawn(tool('psql'), ['-X', '-w', '-A', '-t', '-h', '127.0.0.1', '-p', String(port), '-U', name, '-d', 'postgres', '-c', 'SELECT current_user, current_setting(\'temp_file_limit\')'], { env: { ...calm, PGPASSWORD: given } }))
  const right = await login(password)
  assert.match(right.stdout, new RegExp(`^${name}\\|`, 'u'), right.stderr)
  assert.notEqual((await login(`${password}x`)).status, 0)
}
const verifierOf = (name) => ask('postgres', `SELECT rolpassword FROM pg_authid WHERE rolname = '${name}'`)

// What both installers are put through: made, taken over after a run that failed, and left alone when others use it.
async function foreignUsers() {
  await ask('postgres', "CREATE ROLE member1; CREATE ROLE taken LOGIN; CREATE ROLE taken_restore LOGIN PASSWORD 'theirs'; GRANT taken_restore TO taken, member1; CREATE ROLE strong LOGIN; CREATE ROLE strong_restore LOGIN CREATEDB PASSWORD 'theirs'; GRANT strong_restore TO strong; CREATE ROLE loose LOGIN; CREATE ROLE loose_restore LOGIN PASSWORD 'theirs'; CREATE ROLE hosted LOGIN CREATEROLE")
  return Promise.all(['taken_restore', 'strong_restore', 'loose_restore'].map(verifierOf))
}
const FOREIGN = [/taken_restore .*: another role is a member of it\. It was left unchanged/u, /strong_restore .*: it has more rights than to log in/u, /loose_restore .*: the user Strata works as is no member of it/u]

test('install.sh makes the user backups are brought back as, takes over one it left, and leaves one of others alone', { skip: postgres.skip || (bash ? false : 'needs bash') }, async () => {
  const { run, remove } = linuxInstaller()
  clean.push(remove)
  const untouched = await foreignUsers()
  const ran = await run(`
PATH="${forBash(join(pgRoot, 'bin'))}:$PATH"
python3() { command python3 "$@" | tr -d '\\r'; }
DB_HOST=127.0.0.1; DB_PORT=${port}; DB_USER=shell; DB_PASSWORD=password-of-the-test; DB_SSLMODE=prefer; DB_FILTER=%d; LIST_DB=1; PG_ADMIN_USER=postgres
restore() { DB_USER=$1; CHANGE_LOG=(); invoke_restore_user_step; printf 'MADE [%s] [%s]\\n' "$RESTORE_USER" "$RESTORE_PASSWORD"; print_changes; }
restore_disk_limit() { REPLY_VALUE=4321; }
invoke_postgres_step; restore shell; restore shell
for user in taken strong loose; do restore $user; done
PG_ADMIN_USER=hosted; run_psql postgres '' postgres 'CREATE ROLE shell2 LOGIN; GRANT shell2 TO hosted WITH ADMIN OPTION;'; restore shell2; restore shell2`)
  assert.equal(ran.status, 0, ran.stdout + ran.stderr)
  const made = [...ran.stdout.matchAll(/^MADE \[(.*)\] \[(.*)\]$/gmu)].map(([, user, password]) => [user, password])
  assert.deepEqual(made.map(([user]) => user), ['shell_restore', 'shell_restore', '', '', '', 'shell2_restore', 'shell2_restore'])
  assert.notEqual(made[0][1], made[1][1])
  assert.match(ran.stdout, /Created PostgreSQL role shell_restore [^]*to 4321 MB[^]*Took over PostgreSQL role shell_restore [^]*to 4321 MB/u)
  await bringsBackupsBack('shell', made[1][1], /^\{temp_file_limit=4321MB,log_min_messages=fatal\}$/u)
  FOREIGN.forEach((said) => assert.match(ran.stdout, said))
  assert.deepEqual(await Promise.all(['taken_restore', 'strong_restore', 'loose_restore'].map(verifierOf)), untouched)
  assert.match(ran.stdout, /WARNING What shell2_restore may take of PostgreSQL's disk while it works is not bounded: .*permission denied[^]*A superuser of PostgreSQL can: ALTER ROLE "shell2_restore" SET temp_file_limit = '4321MB'; ALTER ROLE "shell2_restore" SET log_min_messages = 'fatal';/u)
  assert.match(ran.stdout, /Created PostgreSQL role shell2_restore [^]*Took over PostgreSQL role shell2_restore /u)
})

test('install.ps1 makes the user backups are brought back as, takes over one it left, and leaves one of others alone', { skip: postgres.skip || onWindows.skip }, async () => {
  const { powershell, remove } = windowsInstaller()
  clean.push(remove)
  await foreignUsers() // made by the test before; without bash, now
  const untouched = await Promise.all(['taken_restore', 'strong_restore', 'loose_restore'].map(verifierOf))
  const { value } = await powershell(`
$Real = $Tree.Find({ param($Node) $Node -is [Management.Automation.Language.FunctionDefinitionAst] -and $Node.Name -eq 'Invoke-CapturedProcess' }, $true)
Set-Item function:script:Invoke-CapturedProcess $Real.Body.GetScriptBlock()
function Find-Psql { return '${tool('psql')}' }
$Script:Plan = @{ PgInstall = $false; DbHost = '127.0.0.1'; DbPort = ${port}; DbUser = 'windows'; DbPassword = 'password-of-the-test'; DbSslMode = 'prefer'; DbFilter = '%d'; DbName = ''; ListDb = $true; PgAdminUser = 'postgres'; PgAdminPassword = '' }
function Restore($User) { $Script:Plan.DbUser = $User; $Script:Plan.Remove('DbRestoreUser'); $Script:Plan.Remove('DbRestorePassword'); $Script:ChangeLog.Clear()
    $Warned = @(Invoke-RestoreUserStep 3>&1 | ForEach-Object { [string]$_ }) -join ' '
    return @{ user = [string]$Script:Plan['DbRestoreUser']; password = [string]$Script:Plan['DbRestorePassword']; said = $Warned + ' ' + ($Script:ChangeLog -join ' ') } }
Invoke-PostgresStep
$Did = @((Restore 'windows'), (Restore 'windows'), (Restore 'taken'), (Restore 'strong'), (Restore 'loose'))
$Server = @{ Psql = (Find-Psql); HostName = '127.0.0.1'; Port = ${port}; User = 'postgres'; Password = ''; SslMode = 'prefer' }
[void](Invoke-ServerSql $Server 'CREATE ROLE windows2 LOGIN; GRANT windows2 TO hosted WITH ADMIN OPTION;' 'x')
$Free = [Math]::Floor((New-Object IO.DriveInfo '${place.slice(0, 1)}').AvailableFreeSpace / 1MB / 4); $Limit = Get-RestoreDiskLimit $Server
$Script:Plan.PgAdminUser = 'hosted'; $Did += Restore 'windows2'; $Did += Restore 'windows2'
Answer @{ did = $Did; limit = $Limit; free = $Free }`)
  const { did } = value
  assert.deepEqual(did.map(({ user }) => user), ['windows_restore', 'windows_restore', '', '', '', 'windows2_restore', 'windows2_restore'])
  assert.notEqual(did[0].password, did[1].password)
  assert.match(did[0].said, /^ Created PostgreSQL role windows_restore .*Bounded the temporary files/u)
  assert.match(did[1].said, /^ Took over PostgreSQL role windows_restore .*Bounded the temporary files/u)
  await bringsBackupsBack('windows', did[1].password, /^\{temp_file_limit=\d+MB,log_min_messages=fatal\}$/u)
  assert.ok(value.limit === 51200 || value.limit === 100 || Math.abs(value.limit - value.free) < 1024, 'a quarter of what is free where PostgreSQL has its data')
  FOREIGN.forEach((said, at) => assert.match(did[at + 2].said, said))
  assert.deepEqual(await Promise.all(['taken_restore', 'strong_restore', 'loose_restore'].map(verifierOf)), untouched)
  assert.match(did[5].said, /What windows2_restore may take .* is not bounded: .*permission denied/su)
  assert.match(did[6].said, /Took over PostgreSQL role windows2_restore/u)
})

test('the database install.ps1 makes finds a word with an accent written in capitals', { skip: postgres.skip || onWindows.skip }, async () => {
  const { powershell, remove } = windowsInstaller()
  clean.push(remove)
  const { value } = await powershell(`
$Real = $Tree.Find({ param($Node) $Node -is [Management.Automation.Language.FunctionDefinitionAst] -and $Node.Name -eq 'Invoke-CapturedProcess' }, $true)
Set-Item function:script:Invoke-CapturedProcess $Real.Body.GetScriptBlock()
function Find-Psql { return '${tool('psql')}' }
$Script:Plan = @{ PgInstall = $false; DbHost = '127.0.0.1'; DbPort = ${port}; DbUser = 'strata'; DbPassword = 'password-of-the-test'; DbSslMode = 'prefer'
    DbName = 'made_by_ps1'; DbFilter = ''; ListDb = $false; PgAdminUser = 'postgres'; PgAdminPassword = '' }
Invoke-PostgresStep
Invoke-PostgresStep
$Script:Plan.DbName = 'made_by_other'; $Script:Plan.DbUser = 'other'; Invoke-PostgresStep
$Script:Plan.DbName = 'made_by_ps1'; $Taken = Refusal { Invoke-PostgresStep }
$Script:Plan.DbFilter = '%d'; $Few = Refusal { Invoke-PostgresStep }
$Script:Plan.DbFilter = ''; $Script:Plan.DbName = 'made_by_manager'; $Script:Plan.DbUser = 'manager'; $Script:Plan.ListDb = $true; Invoke-PostgresStep; Invoke-PostgresStep
$Server = @{ Psql = (Find-Psql); HostName = '127.0.0.1'; Port = ${port}; User = 'postgres'; Password = ''; SslMode = 'prefer' }
[void](Invoke-ServerSql $Server 'GRANT pg_read_all_data TO manager;' 'x'); $Member = Refusal { Invoke-PostgresStep }
Answer @($Taken, $Few, $Member)`)
  await knowsCapitals('made_by_ps1')
  assert.match(value[0], /made_by_ps1 already exists and is owned by strata, not other/u)
  assert.match(value[1], /other already exists but is not LOGIN with CREATEDB needed/u)
  assert.match(value[2], /member of privileged or predefined role\(s\): pg_read_all_data/u)
  assert.equal(await ask('postgres', "SELECT string_agg(rolname || rolcreatedb || rolsuper || rolcreaterole, ',' ORDER BY rolname) FROM pg_roles WHERE rolname IN ('other', 'manager')"), 'managertruefalsefalse,otherfalsefalsefalse')
})
