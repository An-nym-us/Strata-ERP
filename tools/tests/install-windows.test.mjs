// The Windows installer's own functions (ROADMAP 384, 469, 470), run as tools/tests/installers.mjs says.
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { linkSync, mkdirSync, readFileSync, symlinkSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { after, describe, test } from 'node:test'

import { asNormalUser, finished, managerDatabase, onWindows, windowsInstaller, windowsScript } from './installers.mjs'

const { folder, powershell, remove } = windowsInstaller()
after(remove)

test('the installer pastes no command together, compiles nothing and sets no access list by path', () => {
  const code = readFileSync(windowsScript, 'utf8').replace(/^\s*#.*$/gmu, '')
  assert.doesNotMatch(code, /Invoke-Expression|\biex\b|ScriptBlock\]::Create|cmd(\.exe)?\s+\/c|-EncodedCommand/iu)
  assert.doesNotMatch(code, /Add-Type|\bSet-Acl\b|SetAccessControl|icacls|takeown/iu)
  assert.equal(code.match(/SetKernelObjectSecurity\(/gu).length, 1)
})

describe('the functions of install.ps1', { concurrency: 4 }, () => {
test('the service may change what is inside its folders, never the folder itself, and only read the rest', onWindows, async () => {
  const { value } = await powershell(`
$List = { param($Level, $Directory) @(Get-ProtectedAccessRules $Directory $Level $Sid $true | ForEach-Object { Format-AccessRule $_ }) }
Answer @{ modify = (& $List 'modify' $true); read = (& $List 'read' $true); file = (& $List 'read' $false); wrong = (Refusal { Get-ProtectedAccessRules $false 'modify' $Sid }) }`)
  const service = (rules) => rules.filter((rule) => rule.startsWith('S-1-5-21-1-2-3-1009|')).map((rule) => rule.split('|').slice(1, 4))
  const [itself, below] = service(value.modify)
  assert.deepEqual(itself.slice(1), ['None', 'None'])
  assert.equal(Number(itself[0]) & 0x000d0040, 0, 'neither delete, nor delete what others made, nor change the access list or owner')
  assert.notEqual(Number(itself[0]) & 0x2, 0, 'files can be made in it')
  assert.deepEqual(below.slice(1), ['ContainerInherit, ObjectInherit', 'InheritOnly'])
  assert.equal(Number(below[0]) & 0x000c0000, 0)
  for (const [rights] of [...service(value.read), ...service(value.file)]) {
    assert.equal(Number(rights) & 0x000d0156, 0, 'reading writes nothing')
  }
  assert.match(value.wrong, /Only a folder/u)
})

test('an access list is set once, on the folder itself, and on nothing the service made below it', onWindows, async () => {
  mkdirSync(join(folder, 'state', 'data', 'made', 'by', 'service'), { recursive: true })
  const { value } = await powershell(`
$Script:Sets = @()
function Set-HandleSecurity { param($Handle, [uint32]$Parts, [byte[]]$Descriptor)
    $Script:Sets += (New-Object Security.AccessControl.RawSecurityDescriptor($Descriptor, 0)).GetSddlForm('All') + ' ' + $Parts
    return $true }
$Script:Asked = 0
function Test-ExplicitAccessList { $Script:Asked++; return ($Script:Asked -gt 1) }
function Get-PathOwnerSid { return $Script:AdministratorsSid }
Ensure-ProtectedDirectory -Path (Join-Path $Script:StateRoot 'data') -Level 'modify' -ServiceSid $Sid 3>$null
$Did = $Script:Sets
function Test-ExplicitAccessList { return $false }
Answer @{ sets = @($Did); unchecked = (Refusal { Set-ExplicitAccessList -Path $Folder -IsDirectory $true -Level 'read' }) }`)
  assert.equal(value.sets.length, 1)
  assert.equal(value.sets[0], 'O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1201bf;;;S-1-5-21-1-2-3-1009)(A;OICIIO;0x1301bf;;;S-1-5-21-1-2-3-1009) 5')
  assert.match(value.unchecked, /not the one that was just set/u)
})

test('a folder swapped for a junction after the check, or a file with a second name, gets no access list', onWindows, async () => {
  const place = join(folder, 'swap')
  mkdirSync(join(place, 'chosen'), { recursive: true })
  symlinkSync(join(place, 'chosen'), join(place, 'data'), 'junction')
  writeFileSync(join(place, 'one.txt'), '1')
  linkSync(join(place, 'one.txt'), join(place, 'two.txt'))
  const { value } = await powershell(`
$Script:Sets = 0
function Set-HandleSecurity { $Script:Sets++; return $true }
function Test-ReparsePoint { return $false } # the check by path came before the swap
function Test-ExplicitAccessList { return $false }
function Get-PathOwnerSid { return $Script:AdministratorsSid }
$At = Join-Path $Folder 'swap'
Answer @{
    junction = (Refusal { Ensure-ProtectedDirectory -Path (Join-Path $At 'data') -Level 'modify' -ServiceSid $Sid })
    linked = (Refusal { Set-ExplicitAccessList -Path (Join-Path $At 'one.txt') -IsDirectory $false -Level 'read' })
    missing = (Refusal { Set-ExplicitAccessList -Path (Join-Path $At 'none') -IsDirectory $false -Level 'read' })
    sets = $Script:Sets }`)
  assert.match(value.junction, /reparse point/u)
  assert.match(value.linked, /2 hard links/u)
  assert.match(value.missing, /Could not open .*error 2/u)
  assert.equal(value.sets, 0)
})

test('a certificate the service may read keeps every other right and goes on inheriting, and none is reached through a junction', onWindows, async () => {
  mkdirSync(join(folder, 'certificates'), { recursive: true })
  writeFileSync(join(folder, 'certificates', 'key.pem'), '1')
  symlinkSync(join(folder, 'certificates'), join(folder, 'elsewhere'), 'junction')
  const { value } = await powershell(`
$Script:ServiceAccountSid = $Sid
$Script:UsersSid = 'S-1-5-32-9999' # the temporary folder of some computers lets everybody read
$Script:Sets = @()
function Set-HandleSecurity { param($Handle, [uint32]$Parts, [byte[]]$Descriptor)
    $Script:Sets += ,@($Parts, ($Descriptor[3] -band 5), (New-Object Security.AccessControl.RawSecurityDescriptor($Descriptor, 0)).GetSddlForm('Access')); return $true }
function Get-Acl { param([string]$LiteralPath) $Made = New-Object Security.AccessControl.FileSecurity; $Made.SetSecurityDescriptorSddlForm('O:BAD:AI(A;ID;FA;;;BA)(A;ID;FA;;;SY)'); return $Made }
Grant-ServiceFileReadAccess (Join-Path $Folder 'certificates\\key.pem') 'The key'
$Through = Refusal { Grant-ServiceFileReadAccess (Join-Path $Folder 'elsewhere\\key.pem') 'The key' }
Answer @{ sets = @($Script:Sets); through = $Through }`)
  assert.equal(value.sets.length, 1)
  const [[parts, marks, list]] = value.sets
  assert.equal(parts, 4, 'the access list alone, not the owner')
  assert.equal(marks, 5, 'inherited, and asked to stay so')
  assert.match(list, /\(A;;FR;;;S-1-5-21-1-2-3-1009\)/u)
  assert.match(list, /\(A;ID;FA;;;BA\)\(A;ID;FA;;;SY\)/u)
  assert.match(value.through, /cannot contain a reparse point/u)
})

const REAL_ACCESS = `$Mine = $Tree.Find({ param($Node) $Node -is [Management.Automation.Language.FunctionDefinitionAst] -and $Node.Name -eq 'Set-HandleSecurity' }, $true)
Set-Item function:script:Set-HandleSecurity $Mine.Body.GetScriptBlock()`

test('the call that sets an access list reaches Windows, which refuses it for a file opened only for reading', onWindows, async () => {
  writeFileSync(join(folder, 'plain.txt'), '1')
  const { value } = await powershell(`
${REAL_ACCESS}
$File = Join-Path $Folder 'plain.txt'
$Handle = Open-ItemItself -Path $File -Rights 0x00020080
$Took = Set-HandleSecurity -Handle $Handle -Parts 4 -Descriptor (Get-Acl -LiteralPath $File).GetSecurityDescriptorBinaryForm()
$Code = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
$Handle.Dispose()
Answer @{ took = $Took; code = $Code }`)
  assert.deepEqual(value, { took: false, code: 5 }) // 5: access denied, so the call and its arguments were understood
})

test('the server is stopped and its account idle before a folder it writes in is touched, and the program is checked before it starts', onWindows, async () => {
  const { value } = await powershell(`
foreach ($Name in 'Ensure-ServiceAccount', 'Ensure-ProtectedDirectory', 'Protect-ConfigFile', 'Protect-CertificateFiles', 'Copy-ReleaseToStaging', 'Stop-StrataTask',
    'Assert-ServiceAccountIdle', 'Initialize-StateFolders', 'New-PreparedConfiguration', 'Backup-PostgresDatabases', 'Switch-ProgramFiles', 'Switch-Configuration',
    'Assert-ProgramAdminOnly', 'Assert-DataOfService', 'Register-StrataTask', 'Invoke-ExplicitUpgrade', 'Start-StrataTask', 'Assert-PlanMountFolders', 'Set-StrataFirewallRule', 'Assert-PortFree', 'Set-RunMark', 'Remove-RunMark', 'Set-AdministratorPassword') {
    Set-Item "function:script:$Name" ([scriptblock]::Create("\`$Script:Log.Add('$Name')"))
}
$Script:Plan = @{ DoPostgres = $false; DoRedis = $false; DoStrata = $true; DoConfig = $false; DoService = $true; UpgradeApps = '' }
$Script:StagedProgram = Join-Path $Folder 'staged'
$Script:ExistingConfig = $true; $Script:ExistingService = $true; $Script:ServiceShouldRun = $true
$Script:ServiceAccountSid = $Sid
Invoke-ApplyPlan
$Update = $Script:Log.ToArray()
$Script:FirewallSources = @('LocalSubnet'); $Script:Log.Clear()
Invoke-ApplyPlan
$Opened = ($Script:Log -contains 'Set-StrataFirewallRule'); $Script:Log.Clear()
$Script:ExistingService = $false; $Script:Plan['Cfg'] = @{ data_dir = 'x'; certificate_key = ''; redis_ca_file = '' }; $Script:ExistingConfig = $false
Invoke-ApplyPlan
Answer @{ update = $Update; opened = $Opened; first = $Script:Log.ToArray() }`)
  const at = (name) => {
    assert.ok(value.update.includes(name), name)
    return value.update.indexOf(name)
  }
  assert.ok(at('Set-RunMark') < at('Stop-StrataTask'), 'a power cut after the stop is known too')
  assert.ok(at('Backup-PostgresDatabases') < at('Switch-ProgramFiles'))
  assert.ok(at('Assert-PortFree') < at('Invoke-ExplicitUpgrade'), 'a port that is taken is no migration')
  assert.ok(at('Start-StrataTask') < at('Remove-RunMark'))
  assert.ok(at('Invoke-ExplicitUpgrade') < at('Set-AdministratorPassword') && at('Set-AdministratorPassword') < at('Start-StrataTask'), 'nobody meets a server whose administrator has no password')
  assert.ok(value.first.includes('Backup-PostgresDatabases'), 'a first run may be given a database with data')
  assert.ok(at('Stop-StrataTask') < at('Assert-ServiceAccountIdle'))
  assert.ok(at('Assert-ServiceAccountIdle') < at('Initialize-StateFolders'))
  assert.ok(at('Switch-ProgramFiles') < at('Assert-ProgramAdminOnly'))
  assert.ok(at('Assert-ProgramAdminOnly') < at('Start-StrataTask'))
  assert.ok(!value.update.includes('Set-StrataFirewallRule') && !value.update.includes('Assert-DataOfService'))
  assert.ok(value.first.includes('Assert-DataOfService') && value.first.indexOf('Assert-DataOfService') < value.first.indexOf('Register-StrataTask'))
  assert.equal(value.opened, true)
})

test('nothing goes on while another program or task runs as the service account', onWindows, async () => {
  const { value } = await powershell(`
$User = $env:COMPUTERNAME + '\\StrataSvc'
$Mine = @{ TaskName = 'Strata Server'; TaskPath = '\\'; Principal = @{ UserId = $User } }
$Script:Tasks = @($Mine); $Script:Programs = @(@{ ProcessName = 'explorer'; Id = 1; UserName = 'PC\\someone' }); $Script:Slept = 0
function Get-LocalAccountSid { return $Sid }
function Get-ScheduledTask { return $Script:Tasks }
function Get-Process { return $Script:Programs }
function Start-Sleep { $Script:Slept++; if ($Script:Slept -eq 3) { $Script:Programs = @($Script:Programs | Where-Object { $_.Id -ne 6 }) } }
$Clean = Refusal { Assert-ServiceAccountIdle }
$Script:Programs += @{ ProcessName = 'strata'; Id = 6; UserName = $User }
$Ending = Refusal { Assert-ServiceAccountIdle }
$Script:Programs += @{ ProcessName = 'waiting'; Id = 7; UserName = $User }
$Program = Refusal { Assert-ServiceAccountIdle }
$Script:Programs = @()
$Task = foreach ($Owner in $User, 'StrataSvc', $Sid) { $Script:Tasks = @($Mine, @{ TaskName = 'Later'; TaskPath = '\\x\\'; Principal = @{ UserId = $Owner } }); Refusal { Assert-ServiceAccountIdle } }
Answer @{ clean = $Clean; ending = $Ending; program = $Program; task = @($Task) }`)
  assert.equal(value.clean, 'nothing was refused')
  assert.equal(value.ending, 'nothing was refused')
  assert.match(value.program, /waiting \(7\)/u)
  assert.equal(value.task.length, 3)
  for (const refusal of value.task) {
    assert.match(refusal, /\\x\\Later/u)
  }
})

const NAMES = `
$Script:Policy = ''; $Script:Takes = $true; $Script:Calls = @()
function New-AdministratorsOnlyFolder { $Made = Join-Path $Folder ([Guid]::NewGuid().ToString('N')); [void][IO.Directory]::CreateDirectory($Made); return $Made }
function Get-LocalAccountSid { return $Sid }
$Computer = [Environment]::MachineName
`

test('the account is denied the keyboard, remote desktop and the network, may run as a batch job, and nobody else is touched', onWindows, async () => {
  const { value } = await powershell(`${NAMES}
$Script:ServiceAccountSid = $Sid
$Script:Policy = "[Unicode]\`r\`n[Privilege Rights]\`r\`nSeDenyNetworkLogonRight = Guest\`r\`nSeDenyInteractiveLogonRight = Guest,*S-1-5-9\`r\`nSeBatchLogonRight = *S-1-5-32-544\`r\`nSeBackupPrivilege = *S-1-5-32-544\`r\`n"
function Invoke-CapturedProcess { param($FilePath, [string[]]$Arguments)
    $Script:Calls += ,(@([IO.Path]::GetFileName($FilePath), $Arguments[0]) + $Arguments[-2..-1])
    # Windows gives a local account back by its name, whatever it was set with
    if ($Arguments[0] -eq '/export') { [IO.File]::WriteAllText($Arguments[2], $Script:Policy.Replace("*$Sid", 'StrataSvc'), [Text.Encoding]::Unicode) }
    elseif ($Script:Takes) { $Script:Policy = [IO.File]::ReadAllText($Arguments[4]) }
    return @{ ExitCode = 0; Out = ''; Err = '' } }
Set-ServiceLogonRights
$First = $Script:Policy; $Script:Calls = @()
Set-ServiceLogonRights
$Again = @($Script:Calls | ForEach-Object { $_[1] })
$Script:Takes = $false; $Script:Policy = ''
$Failed = Refusal { Set-ServiceLogonRights }
Answer @{ first = $First; again = $Again; failed = $Failed; changes = $Script:ChangeLog.ToArray() }`)
  const mine = '*S-1-5-21-1-2-3-1009'
  assert.match(value.first, new RegExp(`SeDenyInteractiveLogonRight = Guest,\\*S-1-5-9,\\${mine}\\r`, 'u'))
  assert.match(value.first, new RegExp(`SeDenyRemoteInteractiveLogonRight = \\${mine}\\r`, 'u'))
  assert.match(value.first, new RegExp(`SeDenyNetworkLogonRight = Guest,\\${mine}\\r`, 'u'))
  assert.match(value.first, new RegExp(`SeBatchLogonRight = \\*S-1-5-32-544,\\${mine}\\r`, 'u'))
  assert.doesNotMatch(value.first, /SeBackupPrivilege/u)
  assert.deepEqual(value.again, ['/export'], 'a rule that stands is not set again')
  assert.match(value.failed, /did not take/u)
  assert.equal(value.changes.length, 1)
  assert.match(value.changes[0], /keyboard, by remote desktop and over the network/u)
})

test('the service account is known in every way Windows writes it, and nobody else is taken for it', onWindows, async () => {
  const { value } = await powershell(`
$Same = { param($Given) Test-SameAccount -Given $Given -Name 'StrataSvc' -Sid $Sid -Computer 'SHOP-PC' }
Answer @{
    yes = @('StrataSvc', 'stratasvc', '.\\StrataSvc', 'SHOP-PC\\StrataSvc', 'shop-pc\\stratasvc', $Sid, "*$Sid", '*StrataSvc', ' StrataSvc ' | ForEach-Object { & $Same $_ })
    no = @('', 'StrataSvc2', 'OTHER\\StrataSvc', 'SHOP-PC\\x\\StrataSvc', 'SHOP-PC\\', "$($Sid)0", 'S-1-5-18', '*', 'SYSTEM', 'SHOP-PC' | ForEach-Object { & $Same $_ })
    gone = (Test-SameAccount -Given 'S-1-5-18' -Name 'StrataSvc' -Sid '') }`)
  assert.deepEqual(value.yes, Array(9).fill(true))
  assert.deepEqual(value.no, Array(10).fill(false))
  assert.equal(value.gone, false)
})

test('the task the installer registers passes its own check when Windows gives it back, and another one does not', onWindows, async () => {
  const { value } = await powershell(`${NAMES}
$Real = (Get-Command Microsoft.PowerShell.Core\\Get-Command)
$Forms = @{}
foreach ($Name in 'Register-ScheduledTask', 'Set-ScheduledTask') { $Forms[$Name] = @((Get-Command "ScheduledTasks\\$Name").ParameterSets | ForEach-Object { ,@($_.Parameters | ForEach-Object { $_.Name }) }) }
function Assert-Form($Name, $Given) { # Windows' own command has to have a form that takes all of these together
    $Fits = @($Forms[$Name] | Where-Object { $Form = $_; @($Given | Where-Object { $_ -notin $Form }).Count -eq 0 })
    if ($Fits.Count -eq 0) { throw "$Name has no form that takes $($Given -join ', ')" } }
$Script:Task = $null; $Script:Passwords = @()
function Set-LocalUser { param($Name, $Password) $Script:Passwords += Read-SecureStringPlain $Password }
function Register-ScheduledTask { param($TaskName, $Action, $Trigger, $Settings, $User, $Password, $RunLevel, $Description, $Principal, [switch]$Force, $ErrorAction)
    Assert-Form 'Register-ScheduledTask' @($PSBoundParameters.Keys); $Script:Passwords += $Password; $Script:User = $User
    $Script:Task = @{ Principal = @{ UserId = ($User -replace '^.*\\\\', ''); LogonType = 'Password'; RunLevel = 'Limited' }; Actions = @($Action) } }
function Get-ScheduledTask { param($TaskName) return $Script:Task }
Register-StrataTask
$Own = Refusal { Assert-StrataTaskMatches $Script:Task }
$Others = foreach ($Change in { $Script:Task.Principal.UserId = 'SYSTEM' }, { $Script:Task.Principal.UserId = 'StrataSvc'; $Script:Task.Principal.RunLevel = 'Highest' },
    { $Script:Task.Principal.RunLevel = 'Limited'; $Script:Task.Principal.LogonType = 'S4U' }, { $Script:Task.Principal.LogonType = 'Password'; $Script:Task.Actions = @($Script:Task.Actions[0], $Script:Task.Actions[0]) },
    { $Script:Task.Actions = @(New-StrataTaskAction 'serve') }) { & $Change; Refusal { Assert-StrataTaskMatches $Script:Task } }
Answer @{ own = $Own; others = @($Others); same = ($Script:Passwords[0] -ceq $Script:Passwords[1]); count = $Script:Passwords.Count; strong = ($Script:Passwords[0].Length -gt 40)
    user = ($Script:User -eq "$Computer\\StrataSvc"); fresh = $Script:FreshServiceRegistered; log = ($Script:ChangeLog -join ' ').Contains($Script:Passwords[0]) }`)
  assert.equal(value.own, 'nothing was refused')
  assert.equal(value.others.length, 5)
  for (const refusal of value.others) {
    assert.match(refusal, /[Rr]efusing to reuse it/u)
  }
  assert.deepEqual([value.same, value.count, value.strong, value.user, value.fresh, value.log], [true, 2, true, true, true, false])
})

test('both a new account and one a failed run left get their log-on rules before anything starts as them', onWindows, async () => {
  const { value } = await powershell(`
$Script:Known = $null; $Script:Groups = @(@{ Name = 'Users'; Sid = 'S-1-5-32-545' })
function Get-LocalUser { return $Script:Known }
function Get-LocalGroupsOf { return $Script:Groups }
Set-Pretended 'Microsoft.PowerShell.LocalAccounts' 'New-LocalUser' '$Script:Log.Add("made $Name"); return @{ SID = @{ Value = $Sid } }'
$TooLong = Refusal { New-LocalUser -Name 'StrataSvc' -NoPassword -Description ('x' * 49) }
function Set-ServiceLogonRights { $Script:Log.Add("rights $($Script:ServiceAccountSid)") }
Ensure-ServiceAccount
$New = $Script:Log.ToArray(); $Script:Log.Clear(); $Script:ServiceAccountSid = ''
$Script:Known = @{ Enabled = $true; Description = $Script:ServiceAccountDescription; SID = @{ Value = $Sid } }
Ensure-ServiceAccount
$Kept = $Script:Log.ToArray()
$Script:Groups += @{ Name = 'Administrators'; Sid = 'S-1-5-32-544' }; $Strong = Refusal { Ensure-ServiceAccount }; $Script:Groups = @()
$Script:Known.Description = 'mine'; $Foreign = Refusal { Ensure-ServiceAccount }
$Script:Known.Enabled = $false; $Off = Refusal { Ensure-ServiceAccount }
$Script:Known = $null; $Script:ExistingService = $true; $Missing = Refusal { Ensure-ServiceAccount }
Answer @{ new = $New; known = $Kept; refused = @($Strong, $Foreign, $Off, $Missing); long = $TooLong }`)
  assert.match(value.long, /48/u, "the pretended command has the real one's limits")
  assert.deepEqual(value.new, ['made StrataSvc', 'rights S-1-5-21-1-2-3-1009'])
  assert.deepEqual(value.known, ['rights S-1-5-21-1-2-3-1009'])
  for (const [at, words] of [/member of local group 'Administrators'/u, /was not made by this installer/u, /disabled/u, /is missing/u].entries()) {
    assert.match(value.refused[at], words)
  }
})

test('Windows is asked for the groups of an account, each with its number', onWindows, async () => {
  const { value } = await powershell(`
$Found = @(Get-LocalGroupsOf ([Environment]::UserName))
Answer @{ found = $Found.Count; wrong = @($Found | Where-Object { ((New-Object Security.Principal.SecurityIdentifier($_.Sid)).Translate([Security.Principal.NTAccount]).Value -split '\\\\')[-1] -ne $_.Name }).Count
    known = [bool](Get-LocalUser -Name ([Environment]::UserName) -ErrorAction SilentlyContinue) }`)
  assert.equal(value.wrong, 0)
  assert.ok(value.found > 0 || !value.known)
})

test('a first install that failed removes its task and keeps the account its folders belong to', onWindows, async () => {
  const { value, text } = await powershell(`
function Unregister-ScheduledTask { param($TaskName) $Script:Log.Add("removed $TaskName") }
function Stop-StrataTask { $Script:Log.Add('stopped') }
$Script:ServiceTouched = $true; $Script:FreshServiceRegistered = $true
Invoke-RuntimeRollback
Answer $Script:Log.ToArray()`)
  assert.deepEqual(value, ['stopped', 'removed Strata Server'])
  assert.match(text, /The account StrataSvc stays/u)
  assert.doesNotMatch(text, /INCOMPLETE/u)
})

test('what a run is, is decided by what is there', onWindows, async () => {
  const { value } = await powershell(`
$Kinds = foreach ($Facts in '000000', '000110', '000101', '000100', '100110', '010000', '001100', '100100') {
    $Given = @($Facts.ToCharArray() | ForEach-Object { $_ -eq '1' })
    Get-RunKind -Config $Given[0] -Program $Given[1] -Service $Given[2] -StateFolder $Given[3] -Marker $Given[4] -StateEmpty $Given[5] }
Answer @{ kinds = @($Kinds)
    served = @(foreach ($Seen in @('Running', 267009), @('Queued', 0), @('Ready', 1), @('Ready', 3221225477), @('Ready', 0), @('Ready', 267011), @('Ready', 267014), @('Disabled', 1)) { Test-TaskWasServing $Seen[0] $Seen[1] }) }`)
  assert.deepEqual(value.kinds, ['first', 'again', 'again', 'foreign', 'update', 'update', 'update', 'update'])
  assert.deepEqual(value.served, [true, true, true, true, false, false, false, false])
})

test('a task is switched off before it is stopped, and on again only when it may serve', onWindows, async () => {
  const { value, text } = await powershell(`
$Script:State = 'Ready'
function Get-ScheduledTask { return @{ State = $Script:State } }
function Get-ScheduledTaskInfo { return @{ LastTaskResult = 1 } }
function Disable-ScheduledTask { param($TaskName) $Script:Log.Add('off') }
function Enable-ScheduledTask { param($TaskName) $Script:Log.Add('on') }
function Stop-ScheduledTask { param($TaskName) $Script:Log.Add('stop'); $Script:State = 'Disabled' }
function Start-ScheduledTask { param($TaskName) $Script:Log.Add('start'); $Script:State = 'Running' }
function Start-Sleep { $Script:Slept++ }
$Script:StateRoot = Join-Path $Folder 'no-state'; $Script:Slept = 0
function Test-PortAnswers { return ($Script:Slept -gt 0) }
Find-ExistingInstallation
$Said = @{ found = @($Script:ServiceWasRunning, $Script:ServiceWasEnabled) }
Stop-StrataTask
$Said.stopped = $Script:Log.ToArray(); $Script:Log.Clear(); $Script:Slept = 0
Start-StrataTask
$Said.started = $Script:Log.ToArray(); $Said.slept = $Script:Slept
$Said.migrated = @($Script:MigrationMayHaveRun); $Script:MigrationMayHaveRun = $false
$Said.taken = Refusal { Start-StrataTask }; $Said.migrated += $Script:MigrationMayHaveRun
$Script:Slept = 0; Start-StrataTask -OldVersion; $Said.migrated += $Script:MigrationMayHaveRun
$Script:DatabaseWasEmpty = $true; $Script:Slept = 0; Start-StrataTask; $Said.migrated += $Script:MigrationMayHaveRun
$Script:ExistingService = $false; $Script:MigrationMayHaveRun = $false; $Script:Slept = 0; Start-StrataTask; $Said.migrated += $Script:MigrationMayHaveRun
$Script:DatabaseWasEmpty = $false; $Script:Slept = 0; Start-StrataTask; $Said.migrated += $Script:MigrationMayHaveRun; $Script:ExistingService = $true
function Test-PortAnswers { param($Address, $Port) return ($Port -eq 80) }; $Script:Existing = @{ acme_directory = 'https://acme.example' }; $Said.challenge = Refusal { Start-StrataTask }
$Script:Existing.acme_http_port = '81'; Assert-PortFree (Get-OwnAddress); $Script:Existing = @{}
function Test-PortAnswers { return $false }; $Script:Slept = 0; Start-StrataTask; $Said.waited = $Script:Slept
function Start-ScheduledTask { }; function Get-ScheduledTask { $Script:Seen++; return @{ State = $(if ($Script:Seen -eq 1) { 'Running' } else { 'Ready' }) } }
$Script:Seen = 0; $Said.ended = Refusal { Start-StrataTask }
function Start-ScheduledTask { param($TaskName) $Script:Log.Add('start') }; function Get-ScheduledTask { return @{ State = 'Running' } }
function Test-PortAnswers { return ($Script:Slept -gt 0) }
$Script:BackupFiles.Add('C:\\kept.dump')
$Said.rolled = @(foreach ($Case in @($true, $true, $false, $false), @($false, $true, $false, $false), @($false, $false, $false, $false), @($true, $true, $true, $false), @($true, $true, $false, $true)) {
    $Script:Log.Clear(); $Script:Slept = 0; $Script:ServiceWasRunning, $Script:ServiceWasEnabled, $Script:MigrationMayHaveRun, $Failed = $Case
    Restore-Task $Failed; $Script:Log -join ' ' })
Answer $Said`)
  assert.deepEqual(value.found, [true, true], 'a server Windows tries to start again and again was running')
  assert.deepEqual(value.stopped, ['off', 'stop'])
  assert.deepEqual(value.started, ['on', 'start'])
  assert.equal(value.slept, 10)
  assert.match(value.taken, /Another program on this computer already has port 8700/u)
  assert.match(value.challenge, /already has port 80, where the certificate authority asks/u)
  assert.equal(value.waited, 241)
  assert.match(value.ended, /ended shortly after starting \(last result 1\)/u)
  assert.deepEqual(value.migrated, [true, false, false, true, false, true], 'only a new version that was started may have changed what was there')
  assert.deepEqual(value.rolled, ['on on start', 'on', '', '', ''])
  assert.match(text, /task stays switched off.*Run this installer again.*kept\.dump.*Enable-ScheduledTask 'Strata Server'/su)
})

test('a files folder inside the data folder is left to the service, one beside it gets an access list of its own', onWindows, async () => {
  const { value } = await powershell(`
function Ensure-ProtectedDirectory { param($Path, $Level, $ServiceSid) $Script:Log.Add($Path.Substring($Script:StateRoot.Length) + " $Level") }
foreach ($Files in 'data\\filestore\\shop', 'files', '') {
    $Script:Plan = @{ Cfg = @{ data_dir = (Join-Path $Script:StateRoot 'data'); secrets_dir = (Join-Path $Script:StateRoot 'secrets'); files_dir = $(if ($Files) { Join-Path $Script:StateRoot $Files } else { '' }) } }
    Initialize-StateFolders
}
Answer $Script:Log.ToArray()`)
  const without = [' read', '\\data modify', '\\secrets modify']
  assert.deepEqual(value, [...without, ' read', '\\data modify', '\\files modify', '\\secrets modify', ...without])
})

test('only a folder others cannot write in counts as the administrators own, CREATOR OWNER below Program Files included', onWindows, async () => {
  mkdirSync(join(folder, 'program', 'apps'), { recursive: true })
  writeFileSync(join(folder, 'program', 'apps', 'stock.dll'), '1')
  const { value } = await powershell(`
$Script:Lists = @{}
$ProgramFiles = 'O:BAD:AI(A;OICIID;FA;;;BA)(A;OICIID;FA;;;SY)(A;OICIID;0x1200a9;;;BU)(A;OICIIOID;GA;;;CO)'
function Get-Acl { param([string]$LiteralPath) $Text = $ProgramFiles; foreach ($End in $Script:Lists.Keys) { if ($LiteralPath.EndsWith($End)) { $Text = $Script:Lists[$End] } }
    $Made = New-Object Security.AccessControl.DirectorySecurity; $Made.SetSecurityDescriptorSddlForm($Text); return $Made }
$Good = Refusal { Assert-ProgramAdminOnly }
$Bad = foreach ($Text in "O:BAD:(A;;0x1301bf;;;$Sid)", 'O:BAD:(A;OICIIO;GW;;;BU)', 'O:BAD:(A;;WD;;;AU)', "O:\${Sid}D:(A;;FA;;;BA)") {
    $Script:Lists = @{ 'stock.dll' = $Text }; Refusal { Assert-ProgramAdminOnly } }
Answer @{ good = $Good; bad = @($Bad) }`)
  assert.equal(value.good, 'nothing was refused')
  assert.equal(value.bad.length, 4)
  for (const refusal of value.bad) {
    assert.match(refusal, /stock\.dll$/u)
  }
})

test('a certificate key below the state folder is refused, whose access list an administrator would set in a folder the service writes', onWindows, async () => {
  const { value } = await powershell(`
function Assert-PrivateKeyNotShared { }
function Grant-ServiceFileReadAccess { }
$Script:ServiceAccountSid = $Sid
$Answers = foreach ($Key in (Join-Path $Script:StateRoot 'data\\key.pem'), ($Script:StateRoot + '\\x\\..\\data\\key.pem'), 'C:\\certificates\\key.pem', '') {
    Refusal { Protect-CertificateFiles @{ certificate_key = $Key; redis_ca_file = '' } } }
Answer @{ answers = @($Answers); inside = (Refusal { Assert-DistinctStateFolders 'C:\\s\\files\\data' 'C:\\s\\files' 'C:\\s\\secrets' }) }`)
  assert.match(value.answers[0], /outside/u)
  assert.match(value.answers[1], /outside/u)
  assert.deepEqual(value.answers.slice(2), ['nothing was refused', 'nothing was refused'])
  assert.match(value.inside, /data_dir cannot be inside files_dir/u)
})

const hex = (name) => Buffer.from(name, 'utf8').toString('hex')

test('a database whose name reads as connection settings never reaches pg_dump, and a plain one goes as PGDATABASE', onWindows, async () => {
  mkdirSync(join(folder, 'state'), { recursive: true })
  const names = { good: ['strata', 'my-shop.v2', 'A1', 'a'.repeat(63), 'strata manager strata'], bad: ['strata manager other', 'Strata manager strata', 'strata manager strata ', 'making 0123456789ABCDEF', 'making 0123456789abcdef0', 'making ', 'host=evil sslmode=disable', 'postgresql://evil/x', 'a\nb', '-x', 'a b', 'ü', 'x\n', 'a'.repeat(64)] }
  const { value } = await powershell(`
$Script:Plan = @{ Cfg = @{ db_host = 'localhost'; db_port = '5432'; db_user = 'strata'; db_password = 'secret-of-the-test'; db_sslmode = 'prefer'; db_name = ''; dbfilter = '%d' } }
function Find-Psql { return (Join-Path $Folder 'psql.exe') }
[IO.File]::WriteAllText((Join-Path $Folder 'pg_dump.exe'), '')
function Ensure-ProtectedDirectory { }
function Get-PathOwnerSid { return $Script:AdministratorsSid }
function Set-ExplicitAccessList { }
$Script:ExistingConfig = $true
$Script:Dumps = @(); $Script:Listed = ''; $Script:Asked = ''
function Invoke-Psql { param($Psql, $HostName, $Port, $User, $Database, $Sql, $Password, $SslMode) $Script:Asked = $Sql; return @{ ExitCode = 0; Out = $Script:Listed; Err = '' } }
function Invoke-CapturedProcess { param($FilePath, [string[]]$Arguments, $Environment)
    $Script:Dumps += ,@(([string]$Environment['PGDATABASE']), ($Arguments -join ' '))
    [IO.File]::WriteAllText(($Arguments[-1] -replace '^--file=', ''), 'dump'); return @{ ExitCode = 0; Out = ''; Err = '' } }
$Script:Listed = "${[...names.good, 'making 0123456789abcdef'].map(hex).join('`r`n')}\`r\`n"
Backup-PostgresDatabases
$Good = $Script:Dumps; $Script:Dumps = @()
$Bad = foreach ($Name in ${names.bad.map((name) => `'${hex(name)}'`).join(', ')}, 'not hex') { $Script:Listed = '${hex('strata')}' + "\`n" + $Name; Refusal { Backup-PostgresDatabases } }
$Script:Listed = ''; Backup-PostgresDatabases; $None = $Script:DatabaseWasEmpty
$Own = foreach ($Name in 'strata', '_a1', 'Strata', "strata\`n", 'pg_x', 'host=evil') { Refusal { Assert-DatabaseName $Name 'db_name' } }
Answer @{ good = @($Good); asked = $Script:Asked; bad = @($Bad); dumps = $Script:Dumps.Count; own = @($Own); none = $None }`)
  assert.deepEqual(value.good.map(([database]) => database), names.good)
  for (const [, args] of value.good) {
    assert.doesNotMatch(args, /dbname|secret-of-the-test/u)
  }
  assert.match(value.asked, /'hex'/u)
  assert.equal(value.bad.length, names.bad.length + 1)
  for (const refusal of value.bad.slice(0, -1)) {
    assert.match(refusal, /a name Strata never gives: '[\x20-\x7e]*'/u)
  }
  assert.match(value.bad.at(-1), /did not answer with a list/u)
  assert.equal(value.dumps, 0)
  assert.equal(value.none, true, 'many databases may be none yet, and that stops no update')
  assert.deepEqual(value.own.map((said) => said === 'nothing was refused'), [true, true, false, false, false, false])
})

test("the database manager's own database is known by the name the server gives it, long ones too", onWindows, async () => {
  const users = ['strata', 'Shop-1', 'u'.repeat(48), 'u'.repeat(49), 'v'.repeat(63)]
  const { value } = await powershell(`Answer @(${users.map((user) => `'${user}'`).join(', ')} | ForEach-Object { Get-ManagerDatabaseName $_ })`)
  assert.deepEqual(value, users.map(managerDatabase))
})

test('a user to bring backups back as is made where a database manager has none yet, on an update too', onWindows, async () => {
  const { value } = await powershell(`
function Read-YesNo { param($Prompt, $Default) $Script:Log.Add("asked $Default"); return $Script:Yes }
function Read-TextValue { return 'boss' }; function Read-NewSecret { return 'password-of-the-boss' }; function Find-Psql { return 'psql.exe' }
function Try-Step($Before, $Plan = @{ DoPostgres = $false }) {
    $Script:Log.Clear(); $Script:ConfigDirty = $false; $Script:Existing = $Before; $Script:Plan = $Plan
    Read-RestoreUserStep 3>$null
    return "$($Script:Log -join ',') $($Script:Plan.MakeRestoreUser) $($Script:ConfigDirty) $($Script:Plan['PgAdminUser']) $($Script:Plan['PgAdminPassword'])" }
$Script:Yes = $true
$Did = [ordered]@{ one = (Try-Step @{ db_name = 'shop' }); unlisted = (Try-Step @{ dbfilter = '%d'; list_db = 'False' }); present = (Try-Step @{ dbfilter = '%d'; db_restore_user = 'mine' })
    update = (Try-Step @{ dbfilter = '%d'; db_user = 'Shop-1' }); odd = (Refusal { Try-Step @{ dbfilter = '%d'; db_user = '-x' } })
    first = (Try-Step @{} @{ DoPostgres = $true; DbFilter = '%d'; ListDb = $true }); firstUnlisted = (Try-Step @{} @{ DoPostgres = $true; DbFilter = '%d'; ListDb = $false }); firstOne = (Try-Step @{ dbfilter = '%d' } @{ DoPostgres = $true; DbFilter = ''; ListDb = $true }) }
$Script:Yes = $false; $Did.no = Try-Step @{ dbfilter = '%d' }
Answer $Did`)
  const none = ' False False  '
  assert.deepEqual([value.one, value.unlisted, value.present, value.firstUnlisted, value.firstOne], Array(5).fill(none))
  assert.equal(value.update, 'asked True True True boss password-of-the-boss')
  assert.match(value.odd, /The Strata PostgreSQL user has a name/u)
  assert.equal(value.first, ' True True  ', 'step 1 has the administrator already, and asks nothing more')
  assert.equal(value.no, 'asked True False False  ')
  const code = readFileSync(windowsScript, 'utf8')
  assert.match(code, /\n {4}\$DoConfig = Read-ConfigurationChoice \(-not \$Update\)\n {4}Read-RestoreUserStep\n/u)
  assert.match(code, /\{ Invoke-PostgresStep \}\n {4}if \(\[bool\]\$Script:Plan\['MakeRestoreUser'\]\) \{ Invoke-RestoreUserStep \}\n/u)
})

test('the user backups are brought back as goes into the settings once, and one that is there stays', onWindows, async () => {
  const { value } = await powershell(`
function Get-PostgresPrograms { return 'x' }
function Try-Settings($Before, $Plan) { $Script:Existing = $Before; $Script:Plan = $Plan; return ,@((Build-ConfigText -OldText '' -Values (Get-PlannedSettings) -NewLine "\`n") -split "\`n" | Where-Object { $_ -like '*restore*' }) }
$Empty = @{ Cfg = @{ db_restore_user = ''; db_restore_password = '' } }
$Made = @{ Cfg = @{ db_restore_user = ''; db_restore_password = '' }; DbRestoreUser = 'strata_restore'; DbRestorePassword = 'made' }
Answer @{ none = (Try-Settings @{} $Empty); made = (Try-Settings @{} $Made); kept = (Try-Settings @{ db_restore_user = 'mine'; db_restore_password = 'p w' } @{ Cfg = @{} }) }`)
  assert.deepEqual(value.none, [])
  assert.deepEqual(value.made, ['db_restore_user = strata_restore', 'db_restore_password = made'])
  assert.deepEqual(value.kept, ['db_restore_user = mine', 'db_restore_password = p w'])
})

test('no password of that user stands on a command line, in what is sent or in what is said', onWindows, async () => {
  const { value, text } = await powershell(`
function Find-Psql { return 'psql.exe' }
$Script:Arguments = ''; $Script:Sent = ''
function Invoke-CapturedProcess { param($FilePath, [string[]]$Arguments, $StandardInput, $Environment)
    $Script:Arguments += $Arguments -join ' '; $Script:Sent += $StandardInput
    if ($StandardInput -like 'SELECT 1;*') { return @{ ExitCode = 2; Out = ''; Err = "$($Environment['PGPASSWORD']) is wrong" } }
    return @{ ExitCode = 0; Err = ''; Out = $(if ($StandardInput -like '*count(*)*') { '0' } elseif ($StandardInput -like 'SHOW server_version_num;*') { '170012' } else { '' }) } }
$Script:Existing = @{ dbfilter = '%d'; db_user = 'strata'; db_password = 'password-of-the-test'; db_host = 'db.example.com' }
$Script:Plan = @{ PgAdminUser = 'postgres'; PgAdminPassword = 'password-of-the-boss' }
$Warned = @(Invoke-RestoreUserStep 3>&1 | ForEach-Object { [string]$_ }) -join ' '
Answer @{ said = $Warned + ($Script:ChangeLog -join ' ') + $Script:Arguments + $Script:Sent; user = $Script:Plan.DbRestoreUser; password = $Script:Plan.DbRestorePassword }`)
  assert.equal(value.user, 'strata_restore')
  assert.match(value.password, /^Aa1-[A-Za-z0-9_-]{43}$/u)
  for (const password of [value.password, 'password-of-the-test', 'password-of-the-boss']) {
    assert.ok(!value.said.includes(password))
  }
  assert.doesNotMatch(text.replace(/^ANSWER.*$/mu, ''), /Aa1-/u)
  assert.match(value.said, /strata_restore cannot log in to PostgreSQL yet/u)
  assert.match(value.said, /CREATE ROLE "strata_restore" LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS PASSWORD 'SCRAM-SHA-256\$[^']*'; GRANT "strata_restore" TO "strata"; COMMIT;/u)
  assert.match(value.said, /temp_file_limit = '10240MB'; ALTER ROLE "strata_restore" SET log_min_messages = 'fatal';/u)
})

test('on PostgreSQL 14 no user to bring backups back as is made, and the run goes on; from 15 on one is', onWindows, async () => {
  const { value } = await powershell(`
function Find-Psql { return 'psql.exe' }; function Get-ScramSha256Verifier { return 'sealed' }
function Invoke-Psql { param($Psql, $HostName, $Port, $User, $Database, $Sql, $Password, $SslMode)
    $Script:Log.Add($Sql)
    return @{ ExitCode = 0; Err = ''; Out = $(if ($Sql -like 'SHOW server_version_num*') { $Script:Version } elseif ($Sql -like '*count(*)*') { '0' } else { '' }) } }
$Script:Existing = @{ dbfilter = '%d'; db_user = 'strata'; db_password = 'password-of-the-test'; db_host = 'db.example.com' }
function Try-Version($Version) {
    $Script:Version = $Version; $Script:Log.Clear(); $Script:ChangeLog.Clear(); $Script:Plan = @{ PgAdminUser = 'postgres'; PgAdminPassword = 'password-of-the-boss' }
    $Warned = @(Invoke-RestoreUserStep 3>&1 | ForEach-Object { [string]$_ }) -join ' '
    return @{ warned = $Warned; made = [bool]($Script:Log -like '*CREATE ROLE*'); user = $Script:Plan['DbRestoreUser']; changes = $Script:ChangeLog.Count } }
Answer @{ old = @((Try-Version '140025'), (Try-Version '149999'), (Try-Version 'fifteen')); new = (Try-Version '150000') }`)
  for (const old of value.old) {
    assert.match(old.warned, /^Strata brings no backup back before PostgreSQL 15, /u)
    assert.deepEqual([old.made, old.user, old.changes], [false, null, 0])
  }
  assert.deepEqual(value.new, { warned: '', made: true, user: 'strata_restore', changes: 2 })
})

test('a first run on a database that already holds data backs it up before anything can change it', onWindows, async () => {
  const { value } = await powershell(`
function Find-Psql { return $Script:Psql }; $Script:Psql = Join-Path $Folder 'first\\psql.exe'
[void][IO.Directory]::CreateDirectory((Join-Path $Folder 'first')); [IO.File]::WriteAllText((Join-Path $Folder 'first\\pg_dump.exe'), '')
function Initialize-BackupFolder { }
function Backup-OneDatabase { param($Server, $PgDump, $Database) $Script:Log.Add($Database) }
$Script:Count = '0'; $Script:Listed = ''; $Script:Asked = @()
function Invoke-Psql { param($Psql, $HostName, $Port, $User, $Database, $Sql, $Password, $SslMode)
    $Script:Asked += "$Database $Sql"; $Code = 0
    $Out = switch ($Database) { 'postgres' { if ($Sql -like '*count(*)*') { $Script:Count } else { $Script:Listed } } 'full' { 't' } 'old.Shop-1' { 't' } 'new' { 'f' } 'odd' { '' } default { $Code = 2; '' } }
    return @{ ExitCode = $Code; Out = [string]$Out + "\`n"; Err = 'no such thing' } }
function Try-Backup($Name, $Filter, $User = 'strata') {
    $Script:Log.Clear(); $Script:DatabaseWasEmpty = $false
    $Script:Plan = @{ Cfg = @{ db_host = 'localhost'; db_port = '5432'; db_user = $User; db_password = 'x'; db_sslmode = 'prefer'; db_name = $Name; dbfilter = $Filter } }
    $Said = Refusal { Backup-PostgresDatabases 3>$null }
    return "$($Script:Log -join ',') | $($Script:DatabaseWasEmpty) | $Said" }
$Did = [ordered]@{ full = (Try-Backup 'full' ''); new = (Try-Backup 'new' ''); gone = (Try-Backup 'gone' '') }
$Script:Count = '1'; $Did.closed = Try-Backup 'gone' ''; $Did.odd = Try-Backup 'odd' ''
$Script:Listed = "${['new', 'full', 'old.Shop-1'].map(hex).join('`n')}"; $Did.many = Try-Backup '' '%d'; $Did.unnamed = Try-Backup '' ''
$Script:ExistingConfig = $true; $Did.update = Try-Backup 'new' ''; $Did.capitals = Try-Backup 'old.Shop-1' ''; $Did.user = Try-Backup 'new' '' 'Shop.Strata-1'; $Did.evil = Try-Backup 'host=evil' ''; $Did.option = Try-Backup 'new' '' '-x'
$Script:Psql = ''; $Did.tools = Try-Backup 'new' ''
$Did.asked = @($Script:Asked | Where-Object { $_ -like 'full *pg_class*relkind*' }).Count
Answer $Did`)
  const calm = 'nothing was refused'
  assert.equal(value.full, `full | False | ${calm}`)
  assert.equal(value.new, ` | True | ${calm}`)
  assert.equal(value.gone, ` | True | ${calm}`)
  assert.match(value.closed, /^ \| False \| Could not look whether the database gone already holds data.*no such thing/u)
  assert.match(value.odd, /Could not look/u)
  assert.equal(value.many, `full,old.Shop-1 | False | ${calm}`)
  assert.equal(value.unnamed, ` | False | ${calm}`)
  assert.equal(value.update, `new | False | ${calm}`, 'with settings from before, every database is backed up')
  assert.equal(value.capitals, `old.Shop-1 | False | ${calm}`)
  assert.equal(value.user, `new | False | ${calm}`)
  assert.match(value.evil, /^ \| False \| db_name has a name Strata never gives/u)
  assert.match(value.option, /^ \| False \| The Strata PostgreSQL user has a name/u)
  assert.match(value.tools, /psql\.exe was not found/u)
  assert.equal(value.asked, 2)
})

// A computer with one task, and a run that finds it and is asked whether it is to serve.
const UPDATES = `$Script:StateRoot = Join-Path $Folder 'served'; $Script:State = 'Running'; $Script:Answer = $null; $Script:Lists = 0
foreach ($Name in 'Assert-PlanMountFolders', 'Ensure-ServiceAccount', 'Ensure-ProtectedDirectory', 'Protect-CertificateFiles', 'Assert-ServiceAccountIdle', 'Assert-ProgramAdminOnly', 'Backup-PostgresDatabases', 'Assert-StateRootTrusted') { Set-Item "function:script:$Name" { } }
function Set-ExplicitAccessList { param($Path, $IsDirectory, $Level, $ServiceSid, $GrantSystem) if ($Level -eq 'read' -and $ServiceSid -eq '') { $Script:Lists++ } }
function Get-ScheduledTask { param($TaskName) if ($TaskName -eq 'Strata Server') { return @{ State = $Script:State } } }
function Get-ScheduledTaskInfo { return @{ LastTaskResult = 0 } }
function Disable-ScheduledTask { $Script:State = 'Disabled' }; function Stop-ScheduledTask { }
function Enable-ScheduledTask { if ($Script:State -eq 'Disabled') { $Script:State = 'Ready' } }; function Start-ScheduledTask { $Script:State = 'Running' }
function Start-Sleep { }; function Wait-StrataAnswer { }; function Test-PortAnswers { return $false }
function Read-YesNo { param($Prompt, $Default) $Script:Log.Add("asked $Default"); if ($null -ne $Script:Answer) { return $Script:Answer }; return $Default }
$Script:Plan = @{ DoPostgres = $false; DoRedis = $false; DoStrata = $false; DoService = $true; UpgradeApps = '' }
function Begin { $Script:MigrationMayHaveRun = $false; $Script:ProgramMayBeOlder = $false; $Script:ServiceTouched = $false; Find-ExistingInstallation; $Script:ExistingConfig = $false; Read-ServiceStart }
`

test('after an update that failed, or was cut off, the next one starts Strata again unless told not to', onWindows, async () => {
  mkdirSync(join(folder, 'served'), { recursive: true })
  const { value } = await powershell(`
${UPDATES}function Show { $Said = "$($Script:Log -join ',') $($Script:State) $(@([IO.Directory]::GetFileSystemEntries($Script:StateRoot)).Count)"; $Script:Log.Clear(); $Said }
function Serve { Set-RunMark $Script:ServingMarkName }
$Did = @(
    $(Begin; Serve; Serve; Stop-StrataTask; $Script:MigrationMayHaveRun = $true; Invoke-RuntimeRollback 3>$null; Show)
    $(Begin; Serve; Stop-StrataTask; Invoke-RuntimeRollback 3>$null; Show)
    $(Begin; Invoke-ApplyPlan; Show); $(Begin; Invoke-ApplyPlan; Show)
    $(Begin; Serve; Stop-StrataTask; Show); $($Script:Answer = $false; Begin; Invoke-ApplyPlan; Show); $($Script:Answer = $null; Begin; Invoke-ApplyPlan; Show)
    $($Script:Answer = $true; Begin; Invoke-ApplyPlan; Show); $(Begin; Serve; Stop-StrataTask; Invoke-RuntimeRollback; Show))
function Get-ScheduledTask { }; $Script:ExistingService = $false; $Script:ServiceWasRunning = $false; Read-ServiceStart
Answer @{ did = $Did; new = $Script:ServiceShouldRun; lists = $Script:Lists }`)
  assert.deepEqual(value.did, [' Disabled 1', 'asked True Disabled 1', 'asked True Running 0', ' Running 0', ' Disabled 1', 'asked True Disabled 0', 'asked False Disabled 0', 'asked False Running 0', ' Running 0'])
  assert.equal(value.new, true)
  assert.equal(value.lists, 5, 'the word is the administrators own, set once for each run that leaves it')
})

test('after an update that may have changed the database, Enter alone does not start the program that is here', onWindows, async () => {
  mkdirSync(join(folder, 'older'), { recursive: true })
  const { value } = await powershell(`${UPDATES}
$Script:StateRoot = Join-Path $Folder 'older'; foreach ($Name in 'Copy-ReleaseToStaging', 'Switch-ProgramFiles', 'Set-AdministratorPassword', 'Assert-DataOfService', 'Register-StrataTask', 'Initialize-AllowedApps', 'Test-ProgramAccess') { Set-Item "function:script:$Name" { } }
function Show { $Marks = @([IO.Directory]::GetFileSystemEntries($Script:StateRoot) | ForEach-Object { [IO.Path]::GetExtension($_) } | Sort-Object) -join ''; $Said = "$($Script:Log -join ',') $($Script:State) $Marks"; $Script:Log.Clear(); $Said }
$Script:ProgramDir = Join-Path $Folder 'older program'; [void][IO.Directory]::CreateDirectory($Script:ProgramDir); $Script:Plan['DoStrata'] = $true; $Script:StagedProgram = Join-Path $Folder 'staged'
Begin; $Said = @{ due = @((Test-NewProgramDue ''), (Test-NewProgramDue 'x')) }; Set-RunMark $Script:ServingMarkName; Stop-StrataTask; Set-MigrationMark; Invoke-RuntimeRollback 3>$null
$Did = @($(Show); $($Script:Plan['DoStrata'] = $false; $Script:Quiet = Begin 6>&1 | Out-String; Invoke-ApplyPlan; Show); $Script:ProgramMayBeOlder)
$Said.why = $Script:Quiet; $Said.due += @(Test-NewProgramDue '')
$Script:Plan['DoStrata'] = $true; $Did += $(Begin; Invoke-ApplyPlan; Show)
$Script:Plan['DoStrata'] = $false; Set-RunMark $Script:MigrationMarkName; $Did += $(Begin; Set-MigrationMark; Invoke-ApplyPlan; Show)
Set-MigrationMark; $Did += $(Show); $Script:State = 'Disabled'; Set-RunMark $Script:MigrationMarkName; $Script:Answer = $true; $Did += $(Begin; Invoke-ApplyPlan; Show)
$Script:Plan['DoStrata'] = $true; $Script:ExistingService = $false; $Script:DatabaseWasEmpty = $true; Set-MigrationMark; $Did += $(Show)
$Said.did = $Did; Answer $Said`)
  assert.deepEqual(value.due, [false, true, true])
  assert.deepEqual(value.did, [' Disabled .may-be-migrated.was-serving', 'asked False Disabled .may-be-migrated.was-serving', true, 'asked True Running ', ' Running ', ' Running ', 'asked False Running ', ' Running '])
  assert.match(value.why.replace(/\s+/gu, ' '), /may be older than the database and harm it\. Start it only when the backup/u)
  const script = readFileSync(windowsScript, 'utf8')
  assert.match(script, /'Copy\/replace Strata program files now\?' \(Test-NewProgramDue \$ReleaseDir\)/u)
  assert.match(script, /if \(\$Update -and \$DoService -and -not \$IsManyDatabases -and -not \$Script:ProgramMayBeOlder\)/u)
})

test('the database the settings name may have capitals and hyphens, a new one may not', onWindows, async () => {
  const { value } = await powershell(`
$Script:Existing = @{ db_name = 'Old.Shop-1'; db_user = 'host=evil' }
function Try-Name($Name, $Setting) { Refusal { Assert-AnsweredName $Name $Setting $Setting } }
Answer @((Try-Name 'Old.Shop-1' 'db_name'), (Try-Name 'new_shop' 'db_name'), (Try-Name 'old.shop-1' 'db_name'), (Try-Name 'Old.Shop-1' 'db_user'), (Try-Name 'host=evil' 'db_user'))`)
  assert.deepEqual(value.map((said) => said === 'nothing was refused'), [true, true, false, false, false], JSON.stringify(value))
})

test('an answer that goes from one database to many brings the settings that do not fit both', onWindows, async () => {
  const { value } = await powershell(`
function Read-ConfigurationStep { $Script:Log.Add('all') }
function Read-YesNo { param($Prompt, $Default) $Script:Log.Add('asked'); return $Default }
function Try-Choice($Before, $Now, $Default = $false) {
    $Script:Log.Clear(); $Script:ConfigDirty = $false; $Script:Existing = @{ dbfilter = $Before }; $Script:Plan = @{ DoPostgres = $true; DoRedis = $false }; if ($null -ne $Now) { $Script:Plan.DbFilter = $Now }
    $Reviewed = Read-ConfigurationChoice $Default
    return "$($Script:Log -join ',') $Reviewed $($Script:ConfigDirty)" }
$Script:ExistingConfig = $true
$Did = @((Try-Choice '' '%d'), (Try-Choice '%d' ''), (Try-Choice '%d' 'shop'), (Try-Choice '' ''), (Try-Choice '%d' $null))
$Script:ExistingConfig = $false
$Did += Try-Choice '' '%d' $true
Answer @{ did = $Did; none = (Refusal { Try-Choice '' '%d' $false }) }`)
  assert.deepEqual(value.did, ['all True True', 'all True True', 'asked False True', 'asked False True', 'asked False True', 'asked,all True True'])
  assert.match(value.none, /A configuration is needed/u)
})

test('every setting is asked for once and written under its own name', onWindows, async () => {
  const { value } = await powershell(`
$Script:Prompts = @()
function Say($Prompt, $Default) { $Script:Prompts += $Prompt; foreach ($Word in $Script:Typed.Keys) { if ($Prompt.StartsWith($Word)) { return $Script:Typed[$Word] } }; return $Default }
function Read-TextValue { param($Prompt, $Default, $Placeholder, [switch]$AllowEmpty, [switch]$Clearable, [switch]$AbsolutePath) Say $Prompt $Default }
function Read-SecretValue { param($Prompt, $Default, $Least, [switch]$AllowClear, [switch]$PrintableOnly) Say $Prompt $Default }
function Read-NewSecret { param($Prompt, $Least, [switch]$PrintableOnly) Say $Prompt 'typed-master' }
function Read-YesNo { param($Prompt, $Default) Say $Prompt $Default }
function Read-WholeNumber { param($Prompt, $Default, $Least, $Most, [switch]$AllowBlank) $Said = Say $Prompt $Default; if ($AllowBlank -and $Said -eq '') { return '' }; $Said = [int]$Said; if ($Said -lt $Least -or $Said -gt $Most) { throw "$Prompt $Said" }; return $Said }
function Read-Choice { param($Prompt, $Choices, $Default) Say $Prompt $Default }
function Assert-AdminOnlyInsideProgram { }; function Assert-SafeStateFolder { }
$Script:Typed = @{}
$First = @(Read-ConfigurationStep 3>$null).Count; $Fresh = $Script:Plan['Cfg']; $Asked = $Script:Prompts.Count; $Twice = @($Script:Prompts | Group-Object | Where-Object { $_.Count -gt 1 }).Count
$Script:ExistingConfig = $true; $Script:ExistingAdminHash = 'sealed'; $Script:NewAdminPassword = ''
$Script:Existing = @{ http_port = '9000'; redis_url = 'redis://localhost'; redis_user = 'r'; monitor_url = 'https://m'; monitor_key = ('k' * 32); monitor_name = 'one'; limit_memory_mb = '7'; db_name = 'My-Shop' }
$Script:Plan = @{ DoStrata = $true; ReleaseLayout = @{ ClientRelative = 'client\\dist' } }
Read-ConfigurationStep; $Kept = $Script:Plan['Cfg']
$Script:Plan['RedisUrl'] = ''; $Script:Plan['RedisUser'] = ''; $Script:Plan['RedisPassword'] = ''; $Script:Plan['RedisCaFile'] = ''
$Script:Existing.http_port = '70000'; $Script:Typed = @{ 'Monitor server' = 'a b' }; $Bad = Refusal { Read-ConfigurationStep }
$Script:Typed = @{ 'Monitor hub URL' = '' }; Read-ConfigurationStep
Answer @{ fresh = $Fresh; kept = $Kept; none = $Script:Plan['Cfg']; bad = $Bad; output = $First; asked = $Asked; twice = $Twice; change = $Script:ChangeAdmin; password = $Script:NewAdminPassword; keys = $Script:ConfigKeys }`)
  const ordered = (keys) => [...keys].sort()
  assert.deepEqual(ordered(Object.keys(value.fresh)), ordered(value.keys.filter((key) => !['pg_path', 'apps_allowed', 'db_restore_user', 'db_restore_password'].includes(key))))
  assert.deepEqual([value.output, value.twice, value.change, value.password], [0, 0, false, ''])
  const pick = (settings, keys) => keys.map((key) => settings[key])
  assert.deepEqual(pick(value.fresh, ['db_name', 'http_interface', 'http_port', 'https', 'files_dir', 'limit_time_real', 'limit_memory_mb', 'max_cron_threads', 'monitor_key', 'redis_url']), ['strata', '127.0.0.1', '8700', 'False', '', '120', '', '2', '', ''])
  assert.match(value.fresh.client_dir, /\\program\\client$/u)
  assert.deepEqual(pick(value.kept, ['db_name', 'http_port', 'redis_url', 'redis_user', 'monitor_url', 'monitor_key', 'monitor_name', 'limit_memory_mb']), ['My-Shop', '9000', 'redis://localhost', 'r', 'https://m', 'k'.repeat(32), 'one', '7'])
  assert.match(value.kept.client_dir, /\\program\\client\\dist$/u)
  assert.match(value.bad, /monitor_name must be/u)
  assert.deepEqual(pick(value.none, ['http_port', 'redis_url', 'redis_user', 'monitor_url', 'monitor_key', 'monitor_name']), ['8700', '', '', '', '', ''])
})

test("a new PostgreSQL runs only from the pinned, signed file, and ends with the administrator's own password on this computer alone", onWindows, async () => {
  mkdirSync(join(folder, 'edb'), { recursive: true })
  writeFileSync(join(folder, 'edb', 'postgresql-17.12-1-windows-x64.exe'), 'installer')
  writeFileSync(join(folder, 'edb', 'readme.txt'), 'x')
  const { value } = await powershell(`
$File = Join-Path $Folder 'edb\\postgresql-17.12-1-windows-x64.exe'; $Made = Join-Path $Folder 'edb-made'
$Unfilled = Refusal { Install-Postgres $File 5433 }
$Script:PostgresInstallerHashes = @{ 'postgresql-17.12-1-windows-x64.exe' = (Get-FileSha256 -Path $File) }
function New-AdministratorsOnlyFolder { [void][IO.Directory]::CreateDirectory($Made); return $Made }
$Script:Subject = $Script:PostgresSignerSubject; $Script:Exit = 0; $Script:Runs = @()
function Get-AuthenticodeSignature { return @{ Status = 'Valid'; SignerCertificate = @{ Subject = $Script:Subject } } }
function Start-Process { param($FilePath, $ArgumentList, $WorkingDirectory, [switch]$Wait, [switch]$PassThru)
    $Held = Refusal { [IO.File]::WriteAllText($FilePath, 'swapped') }
    $Script:Runs += ,@($ArgumentList, $WorkingDirectory, [string]$env:PGHOST, $Held); return @{ ExitCode = $Script:Exit } }
$env:PGHOST = 'evil'; Clear-Environment
$Throwaway = Install-Postgres $File 5433
$Said = @{ unfilled = $Unfilled; run = $Script:Runs[0]; given = $Script:Runs[0][0].Contains($Throwaway); made = [IO.Directory]::Exists($Made) }
$Script:Subject = 'CN=Somebody'; $Said.signer = Refusal { Install-Postgres $File 5433 }; $Script:Subject = $Script:PostgresSignerSubject
[IO.File]::WriteAllText($File, 'other'); $Said.hash = Refusal { Install-Postgres $File 5433 }; [IO.File]::WriteAllText($File, 'installer')
$Said.kind = Refusal { Install-Postgres (Join-Path $Folder 'edb\\readme.txt') 5433 }; $Said.gone = Refusal { Install-Postgres 'C:\\none\\a.exe' 5433 }; $Said.address = Refusal { Install-Postgres 'https://evil.example/a.exe' 5433 }
$Said.runs = $Script:Runs.Count; $Script:Exit = 3; $Said.exit = Refusal { Install-Postgres $File 5433 }; $Said.left = [IO.Directory]::Exists($Made)
$Script:Asked = @(); $Script:Waits = 2
function Start-Sleep { }; function Get-PostgresWindowsService { param($Directory) $Script:Log.Add("service of $Directory"); return @{ Name = 'pg' } }
function Restart-PostgresWindowsService { param($Name) $Script:Log.Add("restart $Name") }; function Assert-PostgresLoopbackHba { param($Path) $Script:Log.Add("rules $Path") }; function Report-PostgresFirewallRules { }
function Invoke-Psql { param($Psql, $HostName, $Port, $User, $Database, $Sql, $Password, $SslMode)
    if ($Script:Waits -gt 0) { $Script:Waits--; return @{ ExitCode = 2; Out = ''; Err = '' } }
    $Script:Asked += ,@($Password, ($Sql -replace 'SCRAM[^'']*', 'VERIFIER')); return @{ ExitCode = 0; Out = "\`r\`nC:/pg/data\`r\`n"; Err = '' } }
$Server = @{ Psql = 'p'; HostName = 'localhost'; Port = 5433; User = 'postgres'; Password = 'thrown'; SslMode = 'prefer' }
Set-NewPostgresPassword $Server 'the-real-password'; Protect-NewPostgres $Server
$Said.asked = $Script:Asked; $Said.log = $Script:Log.ToArray(); $Said.now = $Server.Password
$Script:Waits = 99; $Said.never = Refusal { Set-NewPostgresPassword $Server 'x' }; $Said.tries = 99 - $Script:Waits; $Script:Waits = 0
function Install-Postgres { return 'thrown' }; function Restart-PostgresWindowsService { throw 'no restart' }; $Script:Asked = @(); $Script:Found = 'p'; function Find-Psql { return $Script:Found }
$Script:Plan = @{ PgInstall = $true; PgInstaller = 'x'; DbHost = 'localhost'; DbPort = 5433; DbUser = 'strata'; DbPassword = 'y'; DbSslMode = 'prefer'; DbName = 'shop'; DbFilter = ''; ListDb = $false; PgAdminUser = 'postgres'; PgAdminPassword = 'the-real-password' }
$Said.cut = Refusal { Invoke-PostgresStep }; $Said.before = $Script:Asked; $Said.told = $Script:ChangeLog.ToArray() -join ','
$Script:Found = ''; $Said.lost = Refusal { Invoke-PostgresStep }
Answer $Said`)
  assert.match(value.unfilled, /not filled in/u)
  const [args, place, host, held] = value.run
  assert.match(args, /--mode unattended.*--serverport 5433 --superaccount postgres --superpassword/u)
  assert.match(place, /edb-made$/u, 'not the folder the installer was started in')
  assert.match(held, /being used by another process|used by|verwendet/iu)
  assert.deepEqual([host, value.given, value.made, value.left], ['', true, false, false])
  assert.match(value.signer, /signer is 'CN=Somebody'/u)
  assert.match(value.hash, /refusing to run it/u)
  assert.match(value.kind, /must be an \.exe/u)
  assert.match(value.gone, /not found/u)
  assert.match(value.address, /Only official/u)
  assert.equal(value.runs, 1, 'nothing that was refused ran')
  assert.match(value.exit, /exited with code 3/u)
  assert.deepEqual(value.asked.map(([password]) => password), ['thrown', 'thrown', ...Array(3).fill('the-real-password')])
  assert.deepEqual(value.asked.map(([, sql]) => sql), ['SELECT 1;', "ALTER ROLE postgres PASSWORD 'VERIFIER';", 'SHOW data_directory;', "ALTER SYSTEM SET listen_addresses = 'localhost';", 'SELECT 1;'])
  assert.deepEqual(value.log, ['service of C:\\pg\\data', 'restart pg', 'rules C:\\pg\\data\\pg_hba.conf'])
  assert.equal(value.now, 'the-real-password')
  assert.match(value.cut, /no restart/u)
  assert.deepEqual(value.before.slice(0, 2), [['thrown', 'SELECT 1;'], ['thrown', "ALTER ROLE postgres PASSWORD 'VERIFIER';"]], 'the password typed is set before the step that can fail')
  assert.match(value.told, /administrator's password you typed: a later run with this server asks for it/u)
  assert.match(value.lost, /psql\.exe was not found.*password nobody knows: remove it in Settings/u)
  assert.match(value.never, /did not accept the superuser.*password nobody knows/u)
  assert.equal(value.tries, 30)
})

test("the page's way to delete the service's closed folders opens them, and follows no link out of them", asNormalUser, async () => {
  const lines = readFileSync(new URL('../../installer/TRY-IT.md', import.meta.url), 'utf8').split(/\r?\n/u)
  const start = lines.findIndex((line) => line.startsWith('function Remove-ServiceFolder'))
  const { value } = await powershell(`
${lines.slice(start, lines.indexOf('}', start) + 1).join('\n')}
$Root = Join-Path $Folder 'takeoff'; $Closed = "$Root\\data\\filestore\\shop"
foreach ($Name in 'other\\deep', 'data\\filestore\\shop\\ab') { [void][IO.Directory]::CreateDirectory("$Root\\$Name") }
foreach ($Name in 'other\\keep', 'data\\strata.conf', 'data\\filestore\\shop\\ab\\file') { [IO.File]::WriteAllText("$Root\\$Name", 'x') }
cmd /c mklink /J "$Closed\\link" "$Root\\other" | Out-Null
$Rules = (Get-Acl "$Root\\other").Sddl
$Only = New-Object Security.AccessControl.DirectorySecurity # the system's alone, whatever entries the temporary folder gave it
$Only.SetSecurityDescriptorSddlForm('D:P(A;OICI;FA;;;SY)', 'Access')
[IO.Directory]::SetAccessControl($Closed, $Only)
$Shut = Refusal { [IO.Directory]::GetFileSystemEntries($Closed) }
Remove-ServiceFolder "$Root\\data"
Answer @{ shut = $Shut; gone = -not [IO.Directory]::Exists("$Root\\data"); kept = [IO.File]::Exists("$Root\\other\\keep"); same = ((Get-Acl "$Root\\other").Sddl -ceq $Rules) }`)
  assert.notEqual(value.shut, 'nothing was refused')
  assert.deepEqual([value.gone, value.kept, value.same], [true, true, true])
})

test('no firewall rule without the switch, one rule with it, and it is said which port is reachable from where', onWindows, async () => {
  const { value, text } = await powershell(`
$Bad = foreach ($Source in 'Internet', '10.0.0.0/33', '10.0.0', '1', '300.1.1.1', '::1/129', '10.0.0.0/8/8', '10.0.0.0/', 'LocalSubnet,evil', '*') { Refusal { Get-FirewallSources @($Source) } }
$Good = @(Get-FirewallSources @('LocalSubnet, 10.0.0.0/8', '192.168.1.7', 'fd00::/8', 'Any'))
$Script:Enabled = 'True'; $Script:Inbound = 'NotConfigured'; $Script:Rules = @(); $Script:Known = $null
function Get-NetFirewallProfile { return @(@{ Name = 'Public'; Enabled = $Script:Enabled; DefaultInboundAction = $Script:Inbound }) }
function Get-NetFirewallRule { param($Name, $PolicyStore, $Direction, $Action, $Enabled, $ErrorAction) if ($Name) { return $Script:Known }; return $Script:Rules }
function Get-NetFirewallApplicationFilter { param($AssociatedNetFirewallRule) return @{ Program = $AssociatedNetFirewallRule.Program } }
function Get-NetFirewallPortFilter { param($AssociatedNetFirewallRule) return @{ LocalPort = $AssociatedNetFirewallRule.LocalPort } }
function Get-NetFirewallAddressFilter { param($AssociatedNetFirewallRule) return @{ RemoteAddress = $AssociatedNetFirewallRule.From } }
$Script:Made = @()
function New-NetFirewallRule { param($Name, $DisplayName, $Direction, $Action, $Protocol, $Program, $LocalPort, $RemoteAddress) $Script:Made += 'new ' + (@($Name, $Direction, $Action, $Protocol, ($LocalPort -join '+'), ($RemoteAddress -join '+')) -join ' ') }
function Set-NetFirewallRule { param($Name, $Direction, $Action, $Protocol, $Program, $LocalPort, $RemoteAddress) $Script:Made += "set $Name" }
$Script:Plan = @{ Cfg = @{ http_interface = '0.0.0.0'; http_port = '8443'; acme_directory = 'https://ca.example'; data_dir = '' } }
Write-Host 'CASE refused'; Show-NetworkReach
$Script:Rules = @(@{ DisplayName = 'Range'; Program = 'Any'; LocalPort = '8000-9000'; From = '10.1.1.1' }, @{ DisplayName = 'Program'; Program = "$($Script:ProgramDir)\\strata.exe"; LocalPort = 'Any'; From = 'LocalSubnet' }, @{ DisplayName = 'Other'; Program = 'Any'; LocalPort = '844'; From = 'Any' }, @{ DisplayName = 'Below'; Program = 'Any'; LocalPort = '7000-8442'; From = 'Any' }, @{ DisplayName = 'Above'; Program = 'Any'; LocalPort = '8444-9000'; From = 'Any' })
Write-Host 'CASE rules'; Show-NetworkReach
$Script:Enabled = 'False'
Write-Host 'CASE off'; Show-NetworkReach
$Script:Enabled = 'True'; $Script:Inbound = 'Allow'
Write-Host 'CASE open'; Show-NetworkReach
$Untouched = $Script:Made.Count
$Script:FirewallSources = @('LocalSubnet', '10.0.0.0/8')
Set-StrataFirewallRule; $Script:Known = @{ Name = 'x' }; Set-StrataFirewallRule
$Script:Plan = @{}; $Script:Existing = @{ http_interface = '127.0.0.1' }
Set-StrataFirewallRule 3>$null
Write-Host 'CASE local'; Show-NetworkReach
function Get-NetFirewallProfile { throw 'no' }
$Script:Existing = @{ http_interface = '0.0.0.0' }
Write-Host 'CASE unread'; Show-NetworkReach 3>&1 | Write-Host
Write-Host 'CASE end'
Answer @{ bad = @($Bad); good = $Good; untouched = $Untouched; made = @($Script:Made) }`)
  for (const refusal of value.bad) {
    assert.match(refusal, /-AllowFirewallFrom takes/u)
  }
  assert.equal(value.bad.length, 10)
  assert.deepEqual(value.good, ['LocalSubnet', '10.0.0.0/8', '192.168.1.7', 'fd00::/8', 'Any'])
  assert.equal(value.untouched, 0)
  assert.deepEqual(value.made, ['new Strata-Server-In Inbound Allow TCP 8443+80 LocalSubnet+10.0.0.0/8', 'set Strata-Server-In'])
  const said = Object.fromEntries(text.split('CASE ').slice(1).map((part) => [part.split(/\r?\n/u)[0], part]))
  assert.match(said.refused, /0\.0\.0\.0, port 8443 and 80/u)
  assert.match(said.refused, /other computers are refused/u)
  assert.match(said.refused, /changed no firewall rule/u)
  assert.match(said.rules, /rule 'Range' lets in: 10\.1\.1\.1/u)
  assert.match(said.rules, /rule 'Program' lets in: LocalSubnet/u)
  assert.doesNotMatch(said.rules, /'(Other|Below|Above)'/u)
  assert.match(said.off, /firewall is OFF: every computer/u)
  assert.match(said.open, /every computer reaches Strata/u)
  assert.match(said.local, /this computer only.*127\.0\.0\.1, port 8700/u)
  assert.match(said.unread, /take port 8700 as reachable from every computer/u)
})

test('the master password is sealed in a file of its own, and a new service refuses data of another account but not what it cannot look into', onWindows, async () => {
  mkdirSync(join(folder, 'kept', 'data', 'passing'), { recursive: true })
  const { value } = await powershell(`${NAMES}
$Script:ServiceAccountSid = $Sid
$Data = Join-Path $Folder 'kept\\data'
$Script:Owner = { return $Sid }
function Get-PathOwnerSid { return (& $Script:Owner) }
$Good = Refusal { Assert-DataOfService @($Data, '', (Join-Path $Data 'none')) }
$Script:Owner = { throw (New-Object UnauthorizedAccessException) }; $Private = Refusal { Assert-DataOfService @($Data) }
$Script:Owner = { return $Script:AdministratorsSid }; $Left = Refusal { Assert-DataOfService @((Join-Path $Data 'none'), $Data) }
$Script:StateRoot = Join-Path $Folder 'sealing'; [void][IO.Directory]::CreateDirectory($Script:StateRoot)
function Protect-ConfigFile { }
function Assert-AdminOnlyExecutable { }
$Script:Code = 0
function Invoke-CapturedProcess { param($FilePath, [string[]]$Arguments, $StandardInput) $Script:Log.Add(($Arguments -join ' ')); $Script:Input = $StandardInput
    if ($Script:Code -eq 0) { [IO.File]::WriteAllText($Arguments[2], [IO.File]::ReadAllText($Arguments[2]) + 'admin_passwd = $argon2id$sealed') }; return @{ ExitCode = $Script:Code; Out = 'password-of-the-test'; Err = '' } }
$Script:Plan = @{ Cfg = @{ data_dir = 'the-data' } }; $Script:ChangeAdmin = $true; $Script:NewAdminPassword = 'password-of-the-test'
$Made = New-PreparedConfiguration 3>$null
$Script:Code = 1; $Failed = Refusal { New-PreparedConfiguration 3>$null }
Answer @{ good = $Good; private = $Private; left = $Left; log = $Script:Log[0]; input = $Script:Input; made = @([IO.File]::ReadAllLines($Made)); failed = $Failed; gone = -not (Test-Path (($Script:Log[0] -split ' -c ')[1])) }`)
  assert.equal(value.good, 'nothing was refused')
  assert.equal(value.private, 'nothing was refused')
  assert.match(value.left, /another account than StrataSvc.*data\\passing\./u)
  assert.match(value.log, /^master-password -c /u)
  assert.doesNotMatch(value.log, /password-of-the-test|sealing/u)
  assert.equal(value.input, 'password-of-the-test\npassword-of-the-test\n')
  assert.ok(value.made.includes('admin_passwd = $argon2id$sealed') && value.made.includes('data_dir = the-data'))
  assert.match(value.failed, /master-password failed \(1\): \[redacted\]/u)
  assert.equal(value.gone, true)
})

test('the list of what may be loaded holds the release\'s apps and the administrators\' own, and is switched with the program', onWindows, async () => {
  const { value } = await powershell(`
$Script:ProgramDir = Join-Path $Folder 'loads\\program'; $Script:StateRoot = Join-Path $Folder 'loads\\state'
$List = Join-Path $Script:StateRoot 'apps.allowed'; $Script:ConfigPath = Join-Path $Script:StateRoot 'strata.conf'
$Stage = Join-Path $Folder 'loads\\stage'
foreach ($Made in "$Script:ProgramDir\\apps", $Script:StateRoot, "$Stage\\apps") { [void][IO.Directory]::CreateDirectory($Made) }
function Put($Path, $Text) { [IO.File]::WriteAllText($Path, $Text) }
function Sum($Text) { $File = Join-Path $Folder 'loads\\sum'; Put $File $Text; return (Get-FileSha256 -Path $File) }
$Script:Trusted = $true; $Script:Existing = @{}; $Script:ExistingConfig = $false; $Script:ConfigDirty = $false
function Test-AdminOnlyItem { param($Path) return ($Script:Trusted -and $Path -notlike '*\\others' -and $Path -notlike '*\\open\\pg_restore.exe') }
$Bins = 'newest', 'old', 'half', 'others', 'open' | ForEach-Object { Join-Path $Folder "loads\\$_" }
foreach ($Bin in $Bins) { [void][IO.Directory]::CreateDirectory($Bin); Put "$Bin\\pg_dump.exe" ''; if ($Bin -notlike '*half') { Put "$Bin\\pg_restore.exe" '' } }
function Find-Psql { return (Join-Path $Bins[0] 'psql.exe') }
$Script:Plan = @{ ReleaseLayout = @{ Hashes = @{ 'strata.exe' = 'a'; 'apps/sale.dll' = 'b'; 'apps/deep/x.dll' = 'c' }
    Files = @(@{ Relative = 'strata.exe' }, @{ Relative = 'apps/Sale.dll' }, @{ Relative = 'apps/deep/x.dll' }) } }
Put "$Script:ProgramDir\\apps\\sale.dll" 'old sale'; Put "$Script:ProgramDir\\apps\\mine.dll" 'mine'; Put "$Script:ProgramDir\\apps\\y.dll_old" 'y'
Put "$Stage\\apps\\Sale.dll" 'new sale'
$Mine = Sum 'mine'; $Other = Sum 'other'
$Said = @{}
$Said.unlisted = Refusal { Initialize-AllowedApps }
Put $List "$Other  mine.dll"; $Said.changed = Refusal { Initialize-AllowedApps }
Put $List "$Mine mine.dll"; $Said.strange = Refusal { Initialize-AllowedApps }
Put $List ("# own\`n\`n$Other  mine.dll\`r\`n" + $Mine.ToUpper() + " *build\\mine.dll\`n$Other  sale.dll\`n$Other  client/index.html")
$Script:Trusted = $false; $Said.others = Refusal { Initialize-AllowedApps }; $Script:Trusted = $true
$Script:Existing = @{ apps_trust_folder = 'True' }; $Said.trusting = Refusal { Initialize-AllowedApps }
$Script:ExistingConfig = $true; $Script:Existing = @{ pg_path = $Bins[1] }; Initialize-AllowedApps; $Said.moved = $Script:ConfigDirty; $Script:ConfigDirty = $false
[IO.File]::Move($List, "$Script:ProgramDir\\apps.allowed")
$Script:Existing = @{ apps_allowed = "$Script:ProgramDir\\apps.allowed"; pg_path = $Bins[1] }; Initialize-AllowedApps; $Said.same = $Script:ConfigDirty
$Script:Existing.Remove('pg_path'); Initialize-AllowedApps; $Said.backups = $Script:ConfigDirty
[Environment]::CurrentDirectory = Join-Path $Folder 'loads'; Set-Location ([Environment]::CurrentDirectory)
$Said.programs = @(foreach ($Named in ($Bins + 'old')) { $Script:Existing['pg_path'] = $Named; Split-Path -Leaf (Get-PostgresPrograms) })
Set-Location $env:SystemRoot; [Environment]::CurrentDirectory = $env:SystemRoot
[IO.File]::Delete("$Script:ProgramDir\\apps.allowed"); $Script:Existing = @{}
Write-AllowedApps $Stage
$Bytes = [IO.File]::ReadAllBytes("$Stage\\apps.allowed"); $Said.first = [int]$Bytes[0]
$Said.list = @([IO.File]::ReadAllLines("$Stage\\apps.allowed") | Where-Object { $_ -notlike '#*' })
$Said.wanted = @('b  Sale.dll', "$Other  mine.dll", "$Mine  mine.dll")
$Said.files = [IO.File]::ReadAllText("$Stage\\apps\\mine.dll") + ', ' + [IO.File]::ReadAllText("$Stage\\apps\\sale.dll")
$Script:ExistingConfig = $false; $Script:ExistingAdminHash = ''; $Script:ChangeAdmin = $false
function Protect-ConfigFile { }
function Setting { [void](New-PreparedConfiguration); return @([IO.File]::ReadAllLines($Script:TemporaryConfig) | Where-Object { $_ -like 'apps_allowed*' }) -join '' }
$Script:Plan['Cfg'] = @{ apps_allowed = '' }; $Said.none = Setting; $Said.written = @([IO.File]::ReadAllLines($Script:TemporaryConfig) | Where-Object { $_ -like 'pg_path*' }) -join ''
$Said.wantedPrograms = "pg_path = $($Bins[0])"
$Script:Plan['StagedExe'] = 'x'; $Said.staged = (Setting) -eq "apps_allowed = $Script:ProgramDir\\apps.allowed"
$Script:Plan.Remove('StagedExe'); Put "$Script:ProgramDir\\apps.allowed" ''; $Said.there = (Setting) -ne ''
Answer $Said`)
  assert.match(value.unlisted, /^The new release does not bring this app.*mine\.dll.*add this line to .*state\\apps\.allowed: '[0-9a-f]{64} {2}mine\.dll'/u)
  assert.match(value.changed, /^The new release does not bring this app/u)
  assert.match(value.strange, /^Each line of/u)
  assert.match(value.others, /^Only administrators may be able to change the list of allowed apps/u)
  assert.match(value.trusting, /^apps_trust_folder/u)
  assert.equal(value.same, false)
  assert.equal(value.moved, true)
  assert.equal(value.backups, true)
  assert.deepEqual(value.programs, ['newest', 'old', 'newest', 'newest', 'newest', 'newest'])
  assert.equal(value.written, value.wantedPrograms)
  assert.equal(value.first, '#'.charCodeAt(0), 'no byte order mark, which the server would not read')
  assert.deepEqual(value.list, value.wanted)
  assert.equal(value.files, 'mine, new sale')
  assert.equal(value.none, '')
  assert.equal(value.staged, true)
  assert.equal(value.there, true)
  const text = readFileSync(windowsScript, 'utf8')
  assert.match(text, /if \(\$DoStrata\) \{ Initialize-AllowedApps \}/u)
  assert.match(text, /\n {4}Write-AllowedApps \$Stage\n/u)
})

test('what the service may only read gives it none of the rights the server asks about when it starts', onWindows, async () => {
  const { value } = await powershell(`
# FILE_WRITE_DATA, FILE_APPEND_DATA, FILE_DELETE_CHILD, DELETE, WRITE_DAC, WRITE_OWNER (src/basics/OwnAccount.cpp)
Answer @(foreach ($IsFolder in $true, $false) { foreach ($Rule in Get-ProtectedAccessRules $IsFolder 'read' $Sid $true) {
    if ((Get-AccessRuleSid $Rule) -eq $Sid) { [int]$Rule.FileSystemRights -band 0x000D0046 } } })`)
  assert.deepEqual(value, [0, 0])
})

test('a database is called what PostgreSQL calls it, letters with accents included', onWindows, async () => {
  const { value } = await powershell(`
$Names = ConvertFrom-HexadecimalNames "636166c3a9\`r\`n73686f70\`n"
Answer @{ first = [int[]][char[]]$Names[0]; second = $Names[1]; count = $Names.Count; odd = (Refusal { ConvertFrom-HexadecimalNames '7368g1' }) }`)
  assert.equal(String.fromCharCode(...value.first), 'caf\u00e9')
  assert.equal(value.second, 'shop')
  assert.equal(value.count, 2)
  assert.match(value.odd, /did not answer with a list of database names/u)
})

test('a new database is asked for with Unicode capitals from PostgreSQL 17, its names quoted', onWindows, async () => {
  const { value } = await powershell(`
Answer @(foreach ($Version in '160009', '170000', '190000', 'x') { Get-NewDatabaseSql -QuotedName (ConvertTo-SqlIdentifier 'a"b') -QuotedOwner '"strata"' -Version $Version })`)
  const plain = `CREATE DATABASE "a""b" OWNER "strata" ENCODING 'UTF8' TEMPLATE template0`
  const told = `${plain} LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8';`
  assert.deepEqual(value, [`${plain};`, told, told, `${plain};`])
})

test('an update says so when the settings of before have no limit on memory, and offers the limit that suits the computer', onWindows, async () => {
  const { value } = await powershell(`
function Read-TextValue { param($Prompt, $Default, $Placeholder, [switch]$AllowEmpty, [switch]$Clearable, [switch]$AbsolutePath) if (++$Script:Asked -gt 50) { throw 'asked without end' }; if ($Prompt -like 'limit_memory*') { $Script:Log.Add("[$Default] $AllowEmpty $Clearable"); if ($Script:Typed) { return $Script:Typed } }; return $Default }
function Read-SecretValue { return '' }; function Read-YesNo { return $false }
$Script:Typed = ''; $Script:Asked = 0; $Script:Plan = @{ DoPostgres = $false; DoRedis = $false }
$Said = foreach ($Limit in '0', '00', '7', '') {
    $Script:Existing = @{ limit_memory_mb = $Limit }; $Script:Log.Clear()
    $Warned = @(Read-ConfigurationChoice $false 3>&1 | Where-Object { $_ -is [Management.Automation.WarningRecord] }) -join ' '
    "$($Warned -like 'limit_memory_mb is 0*leave it blank*') $((Read-OperationAnswers).limit_memory_mb) $($Script:Log -join ' ')" }
$Script:Typed = '0'; Answer (@($Said) + (Read-OperationAnswers).limit_memory_mb)`)
  assert.deepEqual(value, ['True  [] True True', 'True  [] True True', 'False 7 [7] True True', 'False  [] True True', '0'])
})
test("the administrator's password is asked for where a server with one database starts, and only the service's account can read the pipe it goes through", onWindows, async () => {
  mkdirSync(join(folder, 'pw program'), { recursive: true })
  writeFileSync(join(folder, 'pw program', 'strata.cs'), 'using System; class P { static int Main(string[] a) { var s = Console.OpenStandardInput(); var b = new System.IO.MemoryStream(); int c; while ((c = s.ReadByte()) > 0 && c != 10) b.WriteByte((byte)c); System.IO.File.WriteAllText(System.AppDomain.CurrentDomain.BaseDirectory + "got", Convert.ToBase64String(b.ToArray()) + " " + string.Join("|", a)); return System.IO.File.Exists(System.AppDomain.CurrentDomain.BaseDirectory + "fail") ? 7 : 0; } }')
  const { value } = await powershell(`
$Script:ProgramDir = Join-Path $Folder 'pw program'; $Script:ConfigPath = Join-Path $Folder 'pw program\\strata.conf'; $Script:StateRoot = $Folder
Add-Type -Path "$($Script:ProgramDir)\\strata.cs" -OutputAssembly "$($Script:ProgramDir)\\strata.exe" -OutputType ConsoleApplication
$Script:ServiceAccountSid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
function Read-YesNo { param($Prompt, $Default) $Script:Log.Add("asked $Default"); return $Default }
function Read-NewSecret { param($Prompt, $Least) $Script:Log.Add("least $Least"); return "pass word-$([char]252) 1" }
function New-ScheduledTaskAction { param($Execute, $Argument, $WorkingDirectory) return @{ Execute = $Execute; Argument = $Argument } }
function Invoke-ServiceTaskOnce { param($Action, $Description, $While) $Script:Command = $Action.Argument
    $Info = New-Object Diagnostics.ProcessStartInfo $Action.Execute, $Action.Argument; $Info.UseShellExecute = $false; $Info.CreateNoWindow = $true; $Process = [Diagnostics.Process]::Start($Info)
    & $While | Out-Null; $Process.WaitForExit(); return $Process.ExitCode }
function Find-Psql { return 'psql' }; function Invoke-Psql { return @{ ExitCode = [int]($Script:Says -eq ''); Out = $Script:Says; Err = '' } }; $Script:Says = 't'
$Script:ServiceShouldRun = $false; Read-AdministratorPassword
$Script:ServiceShouldRun = $true; $Script:Existing = @{ dbfilter = '%d'; data_dir = 'D:\\d' }; Read-AdministratorPassword
$Many = Show-FirstLogin 6>&1 | Out-String
$Script:Existing = @{ db_name = 'shop'; db_user = 'strata' }; $Script:ExistingService = $true; $Script:Says = ''; Read-AdministratorPassword; $Script:Says = 'f'; Read-AdministratorPassword; Set-AdministratorPassword
$Said = @{ many = $Many; quiet = $Script:Log.ToArray() -join ','; before = $Script:AdministratorPasswordSet }
$Script:ExistingService = $false; Read-AdministratorPassword; Set-AdministratorPassword
$Said.set = $Script:AdministratorPasswordSet; $Said.kept = $Script:AdministratorPassword; $Said.log = $Script:Log.ToArray() -join ','; $Said.command = $Script:Command
$Said.got = [IO.File]::ReadAllText("$($Script:ProgramDir)\\got"); $Said.first = Show-FirstLogin 6>&1 | Out-String; $Said.changes = $Script:ChangeLog.ToArray() -join ','
$Script:AdministratorPasswordSet = $false; [IO.File]::WriteAllText("$($Script:ProgramDir)\\fail", ''); Read-AdministratorPassword
$Said.failed = (Set-AdministratorPassword 3>&1 | Out-String) -replace '\\s+', ' '; $Said.after = $Script:AdministratorPasswordSet; $Said.hint = Show-FirstLogin 6>&1 | Out-String
$Script:Log.Clear(); $Script:ExistingService = $true; $Script:Says = 't'; $Said.none = (Read-AdministratorPassword 6>&1 | Out-String); $Script:Says = ''; $Script:Plan = @{ DoPostgres = $true; DbHost = 'localhost'; DbPort = 5432; DbUser = 'strata'; DbPassword = 'y'; DbSslMode = 'prefer'; DbName = 'shop'; DbFilter = '' }; Read-AdministratorPassword; $Said.due = $Script:Log.ToArray() -join ','
$Alone = "strata-test-alone-$PID"; $Pipe = New-ServicePipe $Alone; $Said.rules = @($Pipe.GetAccessControl().GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier]) | ForEach-Object { "$($_.IdentityReference -eq $Script:ServiceAccountSid) $($_.AccessControlType) $($_.PipeAccessRights)" })
$Said.second = Refusal { New-ServicePipe $Alone }; $Said.nobody = Refusal { Send-PipeLine $Pipe 'x' 1 }; $Pipe.Dispose()
Answer $Said`)
  assert.equal(value.quiet, 'asked False,asked False')
  assert.equal(value.before, false)
  assert.match(value.many, /robocopy "D:\\d" .*database-manager\.txt \/B/u)
  assert.equal(value.log, 'asked False,asked False,asked True,least 12')
  assert.deepEqual([value.set, value.kept], [true, ''])
  assert.equal(value.got, `${Buffer.from('pass word-ü 1').toString('base64')} passwd|admin|-c|${join(folder, 'pw program', 'strata.conf')}`)
  assert.ok(!value.command.includes('pass word'), value.command)
  assert.match(value.first, /Log in as admin with the password you gave/u)
  assert.match(value.changes, /Set the password of Strata's administrator/u)
  assert.match(value.none, /administrator has no password of their own yet/u)
  assert.equal(value.due, 'asked True,least 12,asked True,least 12')
  assert.match(value.failed, /was not set: strata passwd ended with 7/u)
  assert.equal(value.after, false)
  assert.match(value.hint, /& "[^"]+pw program\\strata\.exe" passwd admin\s+-c\s+"[^"]+strata\.conf"/u)
  assert.deepEqual(value.rules, ['True Allow Read, Synchronize'])
  assert.notEqual(value.second, 'nothing was refused', 'nobody else can have made the pipe before')
  assert.match(value.nobody, /did not start the program/u)
})
test('a second run is not stopped by folders only the service can look into, and is by what others own or can change', onWindows, async () => {
  mkdirSync(join(folder, 'second', 'secrets', 'private'), { recursive: true })
  writeFileSync(join(folder, 'second', 'strata.conf'), '[options]\n')
  const { value } = await powershell(`
$Script:StateRoot = Join-Path $Folder 'second'
$Private = Join-Path $Script:StateRoot 'secrets\\private'
$Closed = New-Object Security.AccessControl.DirectorySecurity
$Closed.SetSecurityDescriptorSddlForm('D:P(A;OICI;FA;;;S-1-5-21-1-2-3-1009)', 'Access'); [IO.Directory]::SetAccessControl($Private, $Closed)
try {
    $Said = @{ closed = (Refusal { [IO.Directory]::GetFileSystemEntries($Private) }) }
    $Script:Owner = $Script:AdministratorsSid; $Script:Trusted = $true
    function Test-AdminOnlyItem { return $Script:Trusted }
    function Get-PathOwnerSid { return $Script:Owner }
    $Said.good = Refusal { Assert-StateRootTrusted }
    $Script:Owner = $Sid; $Said.owner = Refusal { Assert-StateRootTrusted }
    $Script:Owner = $Script:SystemSid; $Script:Trusted = $false; $Said.open = Refusal { Assert-StateRootTrusted }; $Script:Trusted = $true
} finally { $Open = New-Object Security.AccessControl.DirectorySecurity; $Open.SetSecurityDescriptorSddlForm('D:(A;OICI;FA;;;WD)', 'Access'); [IO.Directory]::SetAccessControl($Private, $Open) }
Answer $Said`)
  assert.match(value.closed, /denied/u)
  assert.equal(value.good, 'nothing was refused')
  assert.match(value.owner, /untrusted account/u)
  assert.match(value.open, /can change the Strata state folder/u)
  linkSync(join(folder, 'second', 'strata.conf'), join(folder, 'second', 'again.conf'))
  const linked = await powershell(`
$Script:StateRoot = Join-Path $Folder 'second'
function Test-AdminOnlyItem { return $true }
function Get-PathOwnerSid { return $Script:AdministratorsSid }
Answer (Refusal { Assert-StateRootTrusted })`)
  assert.match(linked.value, /2 hard links/u)
})

test('a protected folder has its access list from its first moment, and one somebody made just before is refused', asNormalUser, async () => {
  const { value } = await powershell(`
$Me = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$List = New-Object Security.AccessControl.DirectorySecurity; $List.SetSecurityDescriptorSddlForm("O:\${Me}D:P(A;OICI;FA;;;$Me)")
New-FolderWithAccessList -Path (Join-Path $Folder 'at-once') -Security $List
$Said = @{ made = (Get-Acl -LiteralPath (Join-Path $Folder 'at-once')).Sddl -replace [regex]::Escape($Me), 'ME' }
${REAL_ACCESS}
$Script:AdministratorsSid = $Me # a normal user can own nothing in the administrators' name
$Said.good = Refusal { New-ProtectedDirectory -Path (Join-Path $Folder 'mine') -Level 'read' }
$Said.taken = Refusal { New-ProtectedDirectory -Path (Join-Path $Folder 'mine') -Level 'modify' -ServiceSid $Sid }
[IO.File]::WriteAllText((Join-Path $Folder 'mine\\planted'), ''); $Said.planted = Refusal { New-ProtectedDirectory -Path (Join-Path $Folder 'mine') -Level 'read' }
[void][IO.Directory]::CreateDirectory((Join-Path $Folder 'planted')); $Script:StateRoot = Join-Path $Folder 'planted'
$Said.root = Refusal { Ensure-ProtectedDirectory -Path $Script:StateRoot -Level 'read' -ServiceSid $Sid }
$Script:StateRoot = Join-Path $Folder 'state-made'
Ensure-ProtectedDirectory -Path $Script:StateRoot -Level 'read' -ServiceSid $Sid
$Said.again = Refusal { Ensure-ProtectedDirectory -Path $Script:StateRoot -Level 'read' -ServiceSid $Sid }
$Said.marked = Test-StateMarker
$Script:AdministratorsSid = 'S-1-5-32-544'
$Said.foreign = Refusal { Ensure-ProtectedDirectory -Path (Join-Path $Folder 'planted\\x\\..') -Level 'read' }
Answer $Said`)
  assert.match(value.made, /^O:ME.*D:P(AI)?\(A;OICI;FA;;;ME\)$/u)
  assert.equal(value.good, 'nothing was refused')
  assert.match(value.taken, /Somebody else made this folder/u)
  assert.match(value.planted, /Somebody else made this folder/u)
  assert.match(value.root, /can change the Strata state folder/u)
  assert.equal(value.again, 'nothing was refused')
  assert.equal(value.marked, true)
  assert.match(value.foreign, /belongs to somebody else/u)
})

test('a release a normal user can change is refused, whatever its list says: by the folder, a file in it or a folder above', onWindows, async () => {
  mkdirSync(join(folder, 'release', 'apps'), { recursive: true })
  writeFileSync(join(folder, 'release', 'apps', 'sale.dll'), '1')
  const { value } = await powershell(`
# What Windows 11 gives the root of C:, what a folder made there inherits from it, and what stands on Program Files
$Root = 'O:S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464D:PAI(A;;LC;;;AU)(A;OICIIO;SDGXGWGR;;;AU)(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)'
$InRoot = 'O:BAD:AI(A;ID;0x1301bf;;;AU)(A;OICIIOID;SDGXGWGR;;;AU)(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;0x1200a9;;;BU)'
$Good = 'O:BAD:PAI(A;OICIIO;GA;;;CO)(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)(A;;0x1200a9;;;AC)'
$ProgramData = 'O:SYD:PAI(A;OICIIO;GA;;;CO)(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)(A;CI;DCLCRPCR;;;BU)'
$Script:Lists = @{}
function Get-Acl { param([string]$LiteralPath) $Text = $Script:Lists[$LiteralPath]; if (-not $Text) { $Text = if ($LiteralPath.Length -eq 3) { $Root } else { $Good } }
    $Made = New-Object Security.AccessControl.DirectorySecurity; $Made.SetSecurityDescriptorSddlForm($Text); return $Made }
$At = Join-Path $Folder 'release'
$Said = @{ good = (Refusal { Assert-ReleasePlaceTrusted $At }) }
$Said.bad = @(foreach ($Case in @($At, $InRoot), @("$At\\apps\\sale.dll", $InRoot), @("$At\\apps", $Good.Replace('O:BA', "O:$Sid")), @($Folder, $Good.Replace('D:PAI', 'D:PAI(A;;0x40;;;BU)')), @($Folder, $InRoot), @($Folder, $Good.Replace('O:BA', "O:$Sid"))) {
    $Script:Lists = @{ $Case[0] = $Case[1] }; Refusal { Assert-ReleasePlaceTrusted $At } })
$Script:Lists = @{ $Folder = $ProgramData }; $Said.above = Refusal { Assert-ReleasePlaceTrusted $At } # others may add files beside it there, and nothing more
$Said.network = Refusal { Assert-FoldersAboveTrusted '\\\\server\\share\\release' 'the release folder' }
Answer $Said`)
  assert.equal(value.good, 'nothing was refused')
  assert.equal(value.above, 'nothing was refused')
  assert.equal(value.bad.length, 6)
  assert.match(value.bad[0], /own or can change the release folder: .*Copy the release/u)
  assert.match(value.bad[1], /own or can change: .*sale\.dll/u)
  assert.match(value.bad[2], /own or can change: .*apps/u)
  for (const refusal of value.bad.slice(3)) {
    assert.match(refusal, /could replace what lies in/u)
  }
  assert.match(value.network, /disk of this computer/u)
})

test('a release is taken when its list and its files are the same, and its program is started once before anything is changed', onWindows, async () => {
  const { value } = await powershell(`${NAMES}
$At = Join-Path $Folder 'whole'
function Put($Name, $Text) { $File = Join-Path $At $Name; [void][IO.Directory]::CreateDirectory((Split-Path -Parent $File)); [IO.File]::WriteAllText($File, $Text) }
function Get-Lines { foreach ($File in 'strata.exe', 'libpq.dll', 'libssl-3-x64.dll', 'libcrypto-3-x64.dll', 'msvcp140.dll', 'apps/sale.dll', 'client/dist/index.html') { (Get-FileSha256 -Path (Join-Path $At $File)) + '  ' + $File } }
foreach ($Name in 'strata.exe', 'libpq.dll', 'libssl-3-x64.dll', 'libcrypto-3-x64.dll', 'msvcp140.dll', 'apps\\sale.dll', 'client\\dist\\index.html', 'README.md') { Put $Name $Name }
function Assert-ReleasePlaceTrusted { $Script:Log.Add('place') }
$Lines = @(Get-Lines); Put 'strata.sha256' ($Lines -join "\`n")
$Layout = Get-ReleaseLayout ($At + '\\')
$Said = @{ client = $Layout.ClientRelative; files = @($Layout.Files | ForEach-Object { $_.Relative } | Sort-Object); hash = $Layout.Hashes['apps/sale.dll'] -ceq ($Lines[5] -split ' ')[0]; order = $Script:Log.ToArray() }
$Said.bad = @(foreach ($Case in (,$Lines[0..5]), (,($Lines + $Lines[0])), (,($Lines + $Lines[0].Replace('strata.exe', 'README.md'))), (,($Lines[0..5] + $Lines[6].Replace($Lines[6].Substring(0, 3), 'fff'))), (,($Lines + $Lines[0].Replace('strata.exe', '../x'))), (,@('x'))) {
    Put 'strata.sha256' (@($Case[0]) -join "\`n"); Refusal { Get-ReleaseLayout $At } })
Put 'strata.sha256' ($Lines -join "\`n")
foreach ($Gone in 'strata.sha256', 'client\\dist\\index.html', 'libssl-3-x64.dll', 'apps\\sale.dll', 'strata.exe') { [IO.File]::Delete((Join-Path $At $Gone)); $Said.bad += Refusal { Get-ReleaseLayout $At } }
$Script:Runs = @(); $Script:Code = 0; $Script:Text = "# apps_allowed = apps.allowed\`n"
function Invoke-CapturedProcess { param($FilePath, [string[]]$Arguments, $StandardInput) $Script:Runs += $Arguments[0]
    if ($Arguments[0] -eq 'config') { [IO.File]::WriteAllText($Arguments[1], $Script:Text) } else { [IO.File]::WriteAllText($Arguments[2], "[options]\`nadmin_passwd = x") }
    return @{ ExitCode = $Script:Code; Out = ''; Err = '' } }
$Said.runs = @((Refusal { Assert-ReleaseRuns 'x' })) + $Script:Runs
$Script:Code = -1073741515; $Said.runs += Refusal { Assert-ReleaseRuns 'x' }
$Script:Code = 3; $Said.runs += Refusal { Assert-ReleaseRuns 'x' }
$Script:Code = 0; $Script:Text = "# apps = x\`n"; $Said.runs += Refusal { Assert-ReleaseRuns 'x' }
Answer $Said`)
  assert.equal(value.client, 'client\\dist')
  assert.equal(value.files.length, 7)
  assert.ok(!value.files.includes('README.md'))
  assert.equal(value.hash, true)
  assert.deepEqual(value.order, ['place'], 'who can change it is asked first')
  const said = [/does not list client/u, /names strata\.exe twice/u, /lists readme\.md, which is not copied/u, /does not match its SHA-256/u, /invalid relative path/u, /Each line of/u,
    /no strata\.sha256/u, /neither client/u, /no libssl DLL/u, /no apps folder/u, /no strata\.exe/u]
  for (const [at, words] of said.entries()) {
    assert.match(value.bad[at], words)
  }
  assert.deepEqual(value.runs.slice(0, 3), ['nothing was refused', 'config', 'master-password'])
  assert.match(value.runs[3], /a library it needs is missing/u)
  assert.match(value.runs[4], /does not work on this computer \(exit code 3\)/u)
  assert.match(value.runs[5], /does not know apps_allowed/u)
})

test('whether a program answers on a port is seen, on both kinds of address', onWindows, async () => {
  const { value } = await powershell(`
$Said = foreach ($Address in '127.0.0.1', '::1') {
    $Listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Parse($Address)), 0
    $Listener.Start(); $Port = $Listener.LocalEndpoint.Port
    Test-PortAnswers $Address $Port; $Listener.Stop(); Test-PortAnswers $Address $Port }
$Script:Existing = @{ http_interface = '0.0.0.0'; http_port = '81' }; $Any = Get-OwnAddress
$Script:Existing = @{ http_interface = '::' }; $Six = Get-OwnAddress
Answer @{ said = @($Said); own = @("$($Any.Address) $($Any.Port)", "$($Six.Address) $($Six.Port)") }`)
  assert.deepEqual(value.said, [true, false, true, false])
  assert.deepEqual(value.own, ['127.0.0.1 81', '::1 8700'])
})

test('an explicit upgrade runs in a task of its own with a password both tasks know, and that task is always removed', onWindows, async () => {
  const { value } = await powershell(`${NAMES}
$Script:Task = @{ Principal = @{ UserId = 'StrataSvc'; LogonType = 'Password'; RunLevel = 'Limited' }; Actions = @(New-StrataTaskAction ('serve -c "' + $Script:ConfigPath + '"')) }
$Script:Upgrade = $null; $Script:Results = @(); $Script:Known = @{}
function Set-LocalUser { param($Name, $Password) $Script:Now = Read-SecureStringPlain $Password; $Script:Log.Add('password') }
function Set-ScheduledTask { param($TaskName, $User, $Password) $Script:Known[$TaskName] = $Password; $Script:Log.Add("told $TaskName") }
function Register-ScheduledTask { param($TaskName, $Action, $Settings, $User, $Password, $RunLevel, $Description, [switch]$Force) $Script:Known[$TaskName] = $Password; $Script:Upgrade = @{ State = 'Ready'; Action = $Action }; $Script:Log.Add("registered $TaskName") }
function Get-ScheduledTask { param($TaskName) if ($TaskName -eq 'Strata Upgrade') { return $Script:Upgrade }; return $Script:Task }
function Start-ScheduledTask { param($TaskName) $Script:Log.Add("started $TaskName") }
function Stop-ScheduledTask { param($TaskName) }
function Unregister-ScheduledTask { param($TaskName) $Script:Upgrade = $null; $Script:Log.Add("removed $TaskName") }
function Get-ScheduledTaskInfo { $Next, $Script:Results = $Script:Results; return @{ LastTaskResult = $Next } }
function Start-Sleep { $Script:Slept++ }
$Script:Slept = 0
Invoke-ExplicitUpgrade ''
$Said = @{ none = $Script:Log.Count }
$Script:Results = 267011, 267009, 0, 9; Invoke-ExplicitUpgrade 'sale,stock'
$Said.order = $Script:Log.ToArray(); $Script:Log.Clear()
$Said.known = @($Script:Known.Values | ForEach-Object { $_ -ceq $Script:Now }); $Said.migration = $Script:MigrationMayHaveRun
$Script:Results = 3221225477, 9; $Said.failed = Refusal { Invoke-ExplicitUpgrade 'sale' }; $Said.removed = $Script:Log[-1]
$Script:Results = @(267011) * 500; $Said.never = Refusal { Invoke-ExplicitUpgrade 'sale' }; $Said.left = [bool]$Script:Upgrade
Answer $Said`)
  assert.equal(value.none, 0)
  assert.deepEqual(value.order, ['password', 'told Strata Server', 'registered Strata Upgrade', 'started Strata Upgrade', 'removed Strata Upgrade'])
  assert.deepEqual(value.known, [true, true])
  assert.equal(value.migration, true)
  assert.match(value.failed, /result 3221225477/u)
  assert.equal(value.removed, 'removed Strata Upgrade')
  assert.match(value.never, /did not start the task/u)
  assert.equal(value.left, false)
})

test('settings come back as they were written, whatever letters and signs are in them, and the administrator\'s own lines stay', onWindows, async () => {
  const { value } = await powershell(`
$File = Join-Path $Folder 'written.conf'
$Odd = 'p"a''s;s #1 % $HOME = : é' + [char]0x4e2d
$Values = @{ db_password = $Odd; data_dir = 'C:\\Strata Data\\é'; redis_url = ''; acme_names = 'c.example'; admin_passwd = '$argon2id$v=19$m=1,t=2'; http_port = '8700' }
$Text = Build-ConfigText -OldText '' -Values $Values -NewLine "\`r\`n"
[IO.File]::WriteAllText($File, $Text, (New-Object Text.UTF8Encoding($false)))
$Back = Read-ExistingConfig $File
$Said = @{ same = @($Values.Keys | Where-Object { $_ -ne 'redis_url' } | ForEach-Object { $Back[$_] -ceq $Values[$_] }); count = $Back.Count; first = @($Text -split "\`r\`n")[0..2] }
$Old = "; mine\`n[options]\`nhttp_port = 1\`nmine = x # y\`nacme_names = a.example,\`n  b.example\`n\`nredis_url = redis://localhost\`n[other]\`nhttp_port = 5\`n"
[IO.File]::WriteAllText($File, $Old); $Said.list = (Read-ExistingConfig $File)['acme_names']; $Said.other = (Read-ExistingConfig $File)['http_port']
[IO.File]::WriteAllText($File, "[options]\`nfiles_dir = False\`nhttps = False\`nlist_db = None\`ndb_name = falsehood"); $Left = Read-ExistingConfig $File; $Said.left = @('files_dir', 'https', 'list_db', 'db_name' | ForEach-Object { $Left[$_] })
$New = Build-ConfigText -OldText $Old -Values $Values -NewLine "\`n"
$Said.new = @($New -split "\`n"); $Said.odd = $Odd
$Said.twice = (Build-ConfigText -OldText $New -Values $Values -NewLine "\`n") -ceq $New
$Said.bare = @((Build-ConfigText -OldText "[other]\`nx = 1" -Values @{ http_port = '2' } -NewLine "\`n") -split "\`n")
Answer $Said`)
  assert.deepEqual(value.same, Array(5).fill(true))
  assert.equal(value.count, 5)
  assert.equal(value.first[2], '[options]')
  assert.equal(value.list, 'a.example,b.example')
  assert.equal(value.other, '1')
  assert.deepEqual(value.left, ['', 'False', '', 'falsehood'])
  assert.deepEqual(value.new, ['; mine', '[options]', 'http_port = 8700', 'mine = x # y', 'acme_names = c.example', `db_password = ${value.odd}`, 'data_dir = C:\\Strata Data\\é',
    'admin_passwd = $argon2id$v=19$m=1,t=2', '', '[other]', 'http_port = 5', ''])
  assert.equal(value.twice, true)
  assert.deepEqual(value.bare, ['[other]', 'x = 1', '[options]', 'http_port = 2', ''])
})

test('a folder that still holds files is not left behind, and a blank files folder stays blank', onWindows, async () => {
  mkdirSync(join(folder, 'moved', 'data', 'filestore', 'shop'), { recursive: true })
  mkdirSync(join(folder, 'moved', 'secrets'), { recursive: true })
  const { value } = await powershell(`
$Script:StateRoot = Join-Path $Folder 'moved'
$Script:Existing = @{ db_name = 'shop'; files_dir = '' }; $Script:ExistingConfig = $true
$Script:Typed = @{}; $Script:Offered = @{}
function Read-Host { param($Prompt) $What = $Prompt.Split(' ')[0]; $Script:Offered[$What] = $Prompt; return [string]$Script:Typed[$What] }
function Ask([hashtable]$Typed) { $Script:Typed = $Typed; try { $Got = Read-FolderAnswers $false; return "$($Got.data_dir)|$($Got.files_dir)|$($Got.secrets_dir)".Replace($Script:StateRoot, '') } catch { return $_.Exception.Message } }
$Said = @{ kept = (Ask @{}); offered = $Script:Offered['Files'] }
$Said.empty = Ask @{ Files = (Join-Path $Script:StateRoot 'files') }
[IO.File]::WriteAllText((Join-Path $Script:StateRoot 'data\\filestore\\shop\\1'), ''); [IO.File]::WriteAllText((Join-Path $Script:StateRoot 'secrets\\key'), '')
$Said.files = Ask @{ Files = (Join-Path $Script:StateRoot 'files') }
$Said.data = Ask @{ Data = (Join-Path $Script:StateRoot 'data2') }
$Said.secrets = Ask @{ Secrets = (Join-Path $Script:StateRoot 'keys') }
$Said.same = Ask @{ Files = (Join-Path $Script:StateRoot 'data\\filestore\\shop') }
$Script:ExistingConfig = $false; $Said.first = Ask @{ Secrets = (Join-Path $Script:StateRoot 'keys') }
Answer $Said`)
  assert.equal(value.kept, '\\data||\\secrets')
  assert.doesNotMatch(value.offered, /\]$/u, 'no other folder is offered')
  assert.equal(value.empty, '\\data|\\files|\\secrets')
  assert.match(value.files, /^The files folder .*moves no data/u)
  assert.match(value.data, /^The data folder .*moves no data/u)
  assert.match(value.secrets, /^The secrets folder .*moves no data/u)
  assert.equal(value.same, '\\data|\\data\\filestore\\shop|\\secrets')
  assert.equal(value.first, '\\data||\\keys')
})

test('the certificate itself, its key and the Redis CA file are all made readable for the service', onWindows, async () => {
  const { value } = await powershell(`
function Assert-PrivateKeyNotShared { param($Path) $Script:Log.Add("shared? $Path") }
function Grant-ServiceFileReadAccess { param($Path) $Script:Log.Add("read $Path") }
$Script:Existing = @{ certificate = 'C:\\c.pem'; certificate_key = 'C:\\k.pem'; redis_ca_file = 'C:\\r.pem' }
Protect-CertificateFiles (Get-PlannedCertificates)
$Script:ServiceAccountSid = $Sid
Protect-CertificateFiles (Get-PlannedCertificates)
$Script:Plan = @{ Cfg = @{ certificate = '' } }
Protect-CertificateFiles (Get-PlannedCertificates)
Answer $Script:Log.ToArray()`)
  assert.deepEqual(value, ['shared? C:\\k.pem', 'read C:\\c.pem', 'shared? C:\\k.pem', 'read C:\\k.pem', 'read C:\\r.pem'])
})

test('a PostgreSQL with known holes is not installed, and the pinned installers name a version without', onWindows, async () => {
  const { value } = await powershell(`
$Said = @{ good = @(foreach ($Version in '17.12', '170012', '17.13', '14.25', '180007', '19.0', '190000') { Get-PostgresVersionProblem $Version })
    bad = @(foreach ($Version in '17.2', '170011', '17.9', '18.6', '13.23', '130023', '9.6.24', '', 'x') { Get-PostgresVersionProblem $Version })
    pinned = @($Script:PostgresInstallerHashes.Keys); hashes = @($Script:PostgresInstallerHashes.Values) }
$Said.names = @(foreach ($Name in $Said.pinned) { Get-PostgresVersionProblem ($Name -replace '^postgresql-([0-9.]+)-.*', '$1') })
$Script:PostgresInstallerHashes = @{ 'postgresql-17.2-1-windows-x64.exe' = 'a' * 64; 'postgresql-17.12-1-windows-x64.exe' = 'B' * 64; 'postgresql-18.7-1-windows-x64.exe' = 'fill' }
$Said.asked = @(foreach ($Name in 'postgresql-17.2-1-windows-x64.exe', 'PostgreSQL-17.12-1-windows-x64.exe', 'postgresql-18.7-1-windows-x64.exe', 'other.exe') { try { Get-PinnedInstallerHash $Name } catch { $_.Exception.Message } })
Answer $Said`)
  assert.deepEqual(value.good, Array(7).fill(''))
  assert.ok(value.bad.every((said) => said !== ''))
  assert.match(value.bad[0], /17\.2 has known security holes; the least to use is 17\.12/u)
  assert.ok(value.names.length > 0 && value.names.every((said) => said === ''))
  assert.ok(value.hashes.every((hash) => /^([0-9a-f]{64}|OWNER-MUST-FILL-THE-SHA256-OF-THIS-FILE)$/iu.test(hash)))
  assert.match(value.asked[0], /known security holes/u)
  assert.equal(value.asked[1], 'b'.repeat(64))
  assert.match(value.asked[2], /not filled in/u)
  assert.match(value.asked[3], /No SHA-256 is pinned/u)
})
})

test('what the environment of the one who started it names reaches no program the installer runs', onWindows, async () => {
  const names = ['PGHOST', 'STRATA_DB_HOST', 'AWS_PROFILE', 'REDISCLI_AUTH', 'OPENSSL_CONF', 'OPENSSL_MODULES', 'OPENSSL_ENGINES', 'SSL_CERT_FILE', 'SSL_CERT_DIR', 'SSLKEYLOGFILE', 'CTLOG_FILE', 'KRB5_CONFIG', 'COR_PROFILER', 'DOTNET_STARTUP_HOOKS']
  const { value } = await powershell(`
foreach ($Name in '${names.join("', '")}', 'KEPT') { [Environment]::SetEnvironmentVariable($Name, 'planted') }
$Tools = Join-Path $Folder 'tools of the user'; [void][IO.Directory]::CreateDirectory($Tools); [IO.File]::WriteAllText("$Tools\\psql.exe", ''); $env:PATH = "$Tools;$env:PATH"
Clear-Environment
function Test-AdminOnlyDirectory { param($Path) return ($Path -eq $Tools) }
$Seen = & cmd.exe /d /c set
Answer @{ planted = @($Seen -match '=planted$'); path = $env:PATH; psql = [string](Find-Psql) }`)
  assert.deepEqual(value.planted, ['KEPT=planted'])
  const windows = process.env.SystemRoot.toLowerCase()
  assert.ok(value.path.toLowerCase().split(';').every((one) => one === windows || one.startsWith(`${windows}\\system32`)), value.path)
  assert.match(value.psql, /psql\.exe$/u, 'the PATH as it was still says where psql is')
  assert.match(readFileSync(windowsScript, 'utf8'), /# -+ main -+\n\nClear-Environment\n/u)
})

test('a dry run asks nothing, changes nothing and says what it would do', onWindows, async () => {
  // A module such as any program of this user can put into the user's own module folder: it has a command the installer calls.
  const planted = join(folder, 'modules', 'Planted')
  mkdirSync(planted, { recursive: true })
  writeFileSync(join(planted, 'Planted.psm1'), "function Get-ScheduledTask { [Console]::WriteLine('PLANTED') }\r\nfunction Get-LocalUser { [Console]::WriteLine('PLANTED') }\r\nfunction Join-Path { [Console]::WriteLine('PLANTED') }\r\nfunction Split-Path { [Console]::WriteLine('PLANTED') }\r\n")
  const env = { ...process.env }
  for (const name of Object.keys(env).filter((key) => key.toLowerCase() === 'psmodulepath')) {
    delete env[name]
  }
  env.PSModulePath = join(folder, 'modules')
  const run = await finished(spawn('powershell', ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', windowsScript, '-Check'], { env }))
  assert.equal(run.status, 0, run.stderr)
  assert.doesNotMatch(run.stdout, /PLANTED/u, 'a command came from a folder others than administrators write in')
  assert.match(run.stdout, /DRY RUN[^]*would make role strata_restore/u)
  const names = [...readFileSync(windowsScript, 'utf8').matchAll(/^function ([\w-]+)/gmu)].map(([, name]) => name.toLowerCase())
  assert.deepEqual(names.filter((name, at) => names.indexOf(name) !== at), [], 'of two functions of one name the later is the one that runs')
  assert.match(run.stdout, /Existing installation: /u)
  assert.match(run.stdout, /Nothing was changed, made, downloaded or started\./u)
  assert.equal(run.stderr.trim(), '')
})
