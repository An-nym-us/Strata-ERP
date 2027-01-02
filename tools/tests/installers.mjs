// Runs functions of the two installers one by one with everything that would change a computer replaced by a recorder. The
// installers themselves are never run: the Windows one is parsed and its functions taken out, and of the Linux one only the
// part before its "main" line is loaded.
import assert from 'node:assert/strict'
import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'

import { root } from '../lib.mjs'

export const windowsScript = join(root, 'installer', 'install.ps1')
export const linuxScript = join(root, 'installer', 'install.sh')

// Waits for a started program to end.
export function finished(child) {
  const run = { stdout: '', stderr: '', status: null }
  child.stdin?.end()
  for (const stream of ['stdout', 'stderr']) {
    child[stream].setEncoding('utf8').on('data', (text) => (run[stream] += text))
  }
  return new Promise((done, failed) => {
    child.on('error', failed)
    child.on('close', (status) => done({ ...run, status }))
  })
}

// The name of the database manager's own database, as ManagerDatabaseOf and NameForDatabase of the server make it.
export function managerDatabase(user) {
  const name = `strata manager ${user}`
  return name.length <= 63 ? name : `${name.slice(0, 54)}_${createHash('sha256').update(name).digest('hex').slice(0, 8)}`
}

export const onWindows = { skip: process.platform === 'win32' ? false : 'needs Windows PowerShell' }

// Whether this process runs with an administrator's rights or as the system (Windows says so by its level, 12288 or 16384).
// What such an account makes belongs to the administrators, and it may open folders closed to everybody else, so a test of
// what a normal user may not do can show nothing there: GitHub's Windows computers run everything so.
function runsAsAdministrator() {
  const { stdout } = spawnSync(join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'whoami.exe'), ['/groups'], { encoding: 'utf8' })
  return /S-1-16-(?:12288|16384)\b/u.test(stdout || '')
}
export const asNormalUser = onWindows.skip ? onWindows : { skip: runsAsAdministrator() ? 'needs an account that is no administrator' : false }

// Loads every function and plain value of the installer, then puts a recorder in the place of whatever changes a computer.
const WINDOWS_PRELUDE = `
param([string]$Installer, [string]$Folder)
$env:PSModulePath = [IO.Path]::Combine($PSHOME, 'Modules') # as the installer's own first line: started from PowerShell 7, Windows PowerShell would look in its folders and load none of its own modules
Set-StrictMode -Version 2.0
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
$ErrorActionPreference = 'Stop'
$Tokens = $null; $Errors = $null
$Tree = [Management.Automation.Language.Parser]::ParseFile($Installer, [ref]$Tokens, [ref]$Errors)
if ($Errors.Count) { throw "the installer does not parse: $($Errors[0].Message)" }
foreach ($Statement in $Tree.EndBlock.Statements) {
    if ($Statement -is [Management.Automation.Language.FunctionDefinitionAst]) {
        Set-Item ('function:script:' + $Statement.Name) $Statement.Body.GetScriptBlock()
    } elseif ($Statement -is [Management.Automation.Language.AssignmentStatementAst] -and $Statement.Left.Extent.Text -like '$Script:*') {
        try { Set-Variable -Scope Script -Name $Statement.Left.VariablePath.UserPath.Substring(7) -Value $Statement.Right.Expression.SafeGetValue() } catch { }
    }
}
$Script:Log = New-Object 'System.Collections.Generic.List[string]'
$Script:ChangeLog = New-Object 'System.Collections.Generic.List[string]'
$Script:BackupFiles = New-Object 'System.Collections.Generic.List[string]'
$Script:DryRun = $false
$Script:ProgramDir = Join-Path $Folder 'program'
$Script:StateRoot = Join-Path $Folder 'state'
$Script:ConfigPath = Join-Path $Script:StateRoot 'strata.conf'
$Script:BackupDir = Join-Path $Script:StateRoot 'backups'
# Puts another body in the place of one of Windows' own commands, with that command's parameters and all they refuse.
function Set-Pretended($Module, $Name, $Body) {
    $Real = New-Object Management.Automation.CommandMetadata (Get-Command "$Module\\$Name")
    Set-Item "function:script:$Name" ([scriptblock]::Create([Management.Automation.ProxyCommand]::GetCmdletBindingAttribute($Real) + ' param(' + [Management.Automation.ProxyCommand]::GetParamBlock($Real) + ') ' + $Body))
}
foreach ($Name in 'Set-Acl', 'New-LocalUser', 'Set-LocalUser', 'Remove-LocalUser', 'Add-LocalGroupMember', 'Register-ScheduledTask', 'Set-ScheduledTask',
    'Start-ScheduledTask', 'Stop-ScheduledTask', 'Unregister-ScheduledTask', 'New-NetFirewallRule', 'Set-NetFirewallRule', 'Remove-NetFirewallRule',
    'Restart-Service', 'Invoke-CapturedProcess', 'Set-HandleSecurity', 'Invoke-WebRequest', 'Start-Process') {
    Set-Item "function:script:$Name" ([scriptblock]::Create("throw 'the installer called $Name, which this test did not replace'"))
}
$Sid = 'S-1-5-21-1-2-3-1009'
function Refusal([scriptblock]$Act) { try { & $Act | Out-Null; 'nothing was refused' } catch { $_.Exception.Message } }
function Answer($Value) { [Console]::Out.WriteLine('ANSWER ' + (ConvertTo-Json -Compress -Depth 6 $Value)) }
`

// Runs cases in Windows PowerShell; each answers with one value.
// A folder of a test's own, by its whole name: Windows may give the temporary folder a short one (RUNNER~1), and the
// installers refuse a state folder with such a sign in its name.
const ownFolder = () => realpathSync.native(mkdtempSync(join(tmpdir(), 'strata-installer-')))

export function windowsInstaller() {
  const folder = ownFolder()
  let cases = 0
  const powershell = async (body) => {
    cases += 1
    const script = join(folder, `case-${cases}.ps1`)
    writeFileSync(script, `\ufeff${WINDOWS_PRELUDE}${body}`) // without the mark, Windows PowerShell reads letters with accents wrong
    const run = await finished(spawn('powershell', ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', script, windowsScript, folder]))
    const answer = /^ANSWER (.*)$/mu.exec(run.stdout)
    assert.ok(answer, run.stdout + run.stderr)
    return { value: JSON.parse(answer[1]), text: run.stdout }
  }
  return { folder, powershell, remove: () => rmSync(folder, { recursive: true, force: true }) }
}

// On Windows the bash of Git, never the one in System32, which is another computer's (WSL).
function findBash() {
  if (process.platform !== 'win32') {
    return 'bash'
  }
  const beside = resolve(execFileSync('git', ['--exec-path'], { encoding: 'utf8' }).trim(), '..', '..', '..', 'bin', 'bash.exe')
  return existsSync(beside) ? beside : ''
}
export const bash = findBash()
export const withBash = { skip: bash ? false : 'needs bash' }
// The installer needs Python; Windows has a placeholder of that name, which only says where to get one.
const countsWithPython = () => spawnSync(bash, ['-c', 'python3 -I -c "print(6 * 7)"'], { encoding: 'utf8' }).stdout?.trim() === '42'
export const withPython = { skip: withBash.skip || (countsWithPython() ? false : 'needs python3 for bash') }
export const forBash = (path) => path.replace(/^([A-Za-z]):/u, (_, drive) => `/${drive.toLowerCase()}`).replaceAll('\\', '/')

// Loads the installer's functions, moves its folders into a test's own, and puts a recorder in the place of every program
// that changes a computer: each writes its arguments on one line of $LOG.
const LINUX_PRELUDE = `
source "$1/installer.sh"
HERE=$2; LOG=$HERE/log; : > "$LOG"
PROGRAM_PARENT=$HERE/opt; PROGRAM_DIR=$PROGRAM_PARENT/program; CONFIG_DIR=$HERE/etc; CONFIG_PATH=$CONFIG_DIR/strata.conf
UNIT_PATH=$HERE/strata.service; BACKUP_DIR=$HERE/backups; REDIS_WORK_DIR=$HERE/work; REDIS_CONFIG=$HERE/redis/redis.conf; REDIS_ACL_FILE=$HERE/redis/strata-users.acl
mkdir -p "$PROGRAM_DIR" "$CONFIG_DIR" "$REDIS_WORK_DIR" "$HERE/redis" "$HERE/bin"
record() { printf '%s' "$1" >> "$LOG"; shift; printf ' %q' "$@" >> "$LOG"; printf '\\n' >> "$LOG"; }
for tool in systemctl useradd groupadd userdel groupdel usermod chown chmod install apt-get apt-cache redis-cli redis-server ufw runuser setsid sleep; do
  source /dev/stdin <<< "$tool() { record $tool \\"\\$@\\"; }"
done
finish_failure() { printf 'REFUSED %s\\n' "$2"; exit 9; }
warn() { printf 'WARNING %s\\n' "$1"; }
`

// Runs cases in bash, each in a folder of its own; `log` holds what was recorded.
export function linuxInstaller() {
  const folder = ownFolder()
  const [functions] = readFileSync(linuxScript, 'utf8').split('# ------------------------------ main ------------------------------\n')
  writeFileSync(join(folder, 'installer.sh'), functions)
  let cases = 0
  const run = async (body) => {
    cases += 1
    const here = join(folder, `case-${cases}`)
    mkdirSync(join(here, 'bin'), { recursive: true })
    writeFileSync(join(here, 'case.sh'), LINUX_PRELUDE + body)
    const done = await finished(spawn(bash, [forBash(join(here, 'case.sh')), forBash(folder), forBash(here)]))
    const read = (name) => (existsSync(join(here, name)) ? readFileSync(join(here, name), 'utf8') : '')
    return { ...done, here, log: read('log').split('\n').filter(Boolean), read }
  }
  return { run, remove: () => rmSync(folder, { recursive: true, force: true }) }
}
