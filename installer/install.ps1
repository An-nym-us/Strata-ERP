#requires -Version 5.1
<#
.SYNOPSIS
Installs or updates Strata on Windows, asking before each step.

.DESCRIPTION
Run from an elevated Windows PowerShell 5.1 window that was started with -NoProfile. Pass -WhatIf (or -Check) to print
the plan without asking or changing anything, or -ReleaseDir to name the built release folder.
.PARAMETER AllowFirewallFrom
Who may reach Strata through Windows Firewall: LocalSubnet, Any, an address or a network such as 10.0.0.0/8, several
with commas between them. Without it no firewall rule is made or changed, and the installer says what is reachable.
#>
[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [string]$ReleaseDir = '',
    [string[]]$AllowFirewallFrom = @(),
    [switch]$Check
)

# Windows looks for commands in the modules of the user's own Documents folder first, where every program that user runs can
# put one; as administrator only Windows' own are taken. Before anything else and with no command, for that would come from there.
$env:PSModulePath = [IO.Path]::Combine($PSHOME, 'Modules')
Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$Script:DryRun = [bool]($WhatIfPreference -or $Check)
$Script:ProgramDir = Join-Path $env:ProgramFiles 'Strata\program'
$Script:ProgramParent = Split-Path -Parent $Script:ProgramDir
$Script:StateRoot = Join-Path $env:ProgramData 'Strata'
$Script:ConfigPath = Join-Path $Script:StateRoot 'strata.conf'
$Script:TaskName = 'Strata Server'
$Script:UpgradeTaskName = 'Strata Upgrade'
$Script:ServiceAccountName = 'StrataSvc'
$Script:ServiceAccountDescription = 'Runs the Strata server with few rights' # Windows takes 48 characters
$Script:ChangeLog = New-Object 'System.Collections.Generic.List[string]'
$Script:StateMarkerName = '.installer-owned'
# What an unfinished run leaves in the state folder for the next one (Set-RunMark), and what that one says of the second.
$Script:ServingMarkName = '.was-serving'
$Script:MigrationMarkName = '.may-be-migrated'
$Script:OlderProgram = 'An update before this one did not finish and may have changed the database, so the program that is here may be older than the database and harm it.'
# Variables of whoever started this that no program started here may take: what redirects PostgreSQL, Strata or Redis or holds
# their secrets, and the settings of OpenSSL, Kerberos and .NET, which can name a library to load.
$Script:ForeignVariables = '^(?i:PG|STRATA_|AWS_|REDISCLI_|OPENSSL|SSL|CTLOG_FILE|KRB5|GSS|COR_|CORECLR_|COMPLUS_|DOTNET_)'
$Script:GivenPath = ''
# Asks a database whether its administrator (base.user_admin) still has to choose a password; so has one Strata never opened.
$Script:AdministratorQuestion = "SELECT to_regclass('res_users') IS NULL AS nobody_yet \gset`n\if :nobody_yet`nSELECT true;`n\else`nSELECT COALESCE((SELECT u.must_change_password FROM res_users u JOIN ir_model_data d ON d.res_id = u.id WHERE d.module = 'base' AND d.name = 'user_admin'), false);`n\endif"
$Script:BackupDir = Join-Path $Script:StateRoot 'backups'
$Script:AdministratorsSid = 'S-1-5-32-544'
$Script:SystemSid = 'S-1-5-18'
$Script:TrustedInstallerSid = 'S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464'
$Script:UsersSid = 'S-1-5-32-545'

# SHA-256 hashes of the official EDB PostgreSQL for Windows installer files this script may run.
# Key: the exact installer file name from the HTTPS URL or local path. Value: 64 hexadecimal digits.
# OWNER MUST FILL: replace the placeholder with the SHA-256 of the exact installer version you will use.
# Until it is filled, every download or local installer is refused, and so is a version older than the least below.
$Script:PostgresInstallerHashes = @{
    'postgresql-17.12-1-windows-x64.exe' = 'OWNER-MUST-FILL-THE-SHA256-OF-THIS-FILE'
}
# The least release of each PostgreSQL series without a security hole known on 2026-12-22 (the releases of 2026-11-12).
$Script:PostgresLeastReleases = @{ 18 = 7; 17 = 12; 16 = 16; 15 = 20; 14 = 25 }
$Script:PostgresSignerSubject = 'CN=EnterpriseDB Corporation, O=EnterpriseDB Corporation, L=Bedford, S=Massachusetts, C=US'

$Script:Committed = $false
$Script:TransactionStarted = $false
$Script:RollbackDone = $false
$Script:MigrationMayHaveRun = $false
$Script:BackupFiles = New-Object 'System.Collections.Generic.List[string]'
$Script:UpgradeTaskMade = $false

$Script:ConfigKeys = @(
    'db_host', 'db_port', 'db_user', 'db_password', 'db_sslmode',
    'db_name', 'dbfilter', 'list_db', 'db_restore_user', 'db_restore_password', 'pg_path',
    'redis_url', 'redis_user', 'redis_password', 'redis_ca_file',
    'http_interface', 'http_port', 'https',
    'certificate', 'certificate_key',
    'acme_directory', 'acme_names', 'acme_email', 'acme_agree_terms',
    'data_dir', 'files_dir', 'secrets_dir', 'addons_path', 'apps_allowed', 'client_dir',
    'limit_time_real', 'limit_memory_mb', 'max_cron_threads',
    'sentry_dsn', 'monitor_url', 'monitor_key', 'monitor_name'
)
# The question Strata's server asks before each restore about the user a backup is brought back as (WhyNotRestoreAs in
# src/storage/PostgresRestoring.cpp), word for word; the quoted name goes behind it. An empty answer: that user will do.
$Script:RestoreUserQuestion = "SELECT CASE WHEN current_setting('server_version_num')::integer < 150000 THEN 'PostgreSQL 14 lets it take itself away from the user Strata works as, and keep a password the backup gave it: from version 15 on one can be brought back' WHEN rolname = current_user THEN 'it is the user Strata works as' WHEN NOT rolcanlogin THEN 'it may not log in' WHEN rolsuper OR rolcreatedb OR rolcreaterole OR rolreplication OR rolbypassrls OR EXISTS (SELECT 1 FROM pg_catalog.pg_auth_members WHERE member = r.oid) THEN 'it has more rights than to log in' WHEN NOT pg_catalog.pg_has_role(current_user, oid, 'USAGE') THEN 'the user Strata works as is no member of it' WHEN EXISTS (SELECT 1 FROM pg_catalog.pg_shdepend WHERE refclassid = 'pg_catalog.pg_authid'::pg_catalog.regclass AND refobjid = r.oid) THEN 'it owns something, or was given rights to something' ELSE '' END FROM pg_catalog.pg_roles r WHERE rolname = "
$Script:Plan = @{}
$Script:Existing = @{}
$Script:ExistingAdminHash = ''
$Script:ExistingConfig = $false
$Script:ExistingProgram = $false
$Script:ExistingService = $false
$Script:RunKind = ''
$Script:ConfigDirty = $false
$Script:ChangeAdmin = $false
$Script:NewAdminPassword = ''
$Script:TemporaryConfig = ''
$Script:RestoreConfigPath = ''
$Script:StagedProgram = ''
$Script:ProgramSwitch = $null
$Script:ConfigApplied = $false
$Script:OldConfigText = $null
$Script:HadOldConfig = $false
$Script:FreshServiceRegistered = $false
$Script:ServiceAccountSid = ''
$Script:ServiceTouched = $false
$Script:ServiceWasRunning = $false
$Script:ServiceWasEnabled = $false
$Script:ServiceLeftOff = $false
$Script:MigrationLeft = $false
$Script:ProgramMayBeOlder = $false
$Script:ServiceShouldRun = $false
$Script:AdministratorPassword = ''
$Script:AdministratorPasswordSet = $false
$Script:DatabaseWasEmpty = $false
$Script:PostgresRoleCreated = $false
$Script:PostgresDatabaseCreated = $false
$Script:AclLogged = @{}
$Script:HandleCalls = $null
$Script:FirewallSources = @()
$Script:FirewallRuleName = 'Strata-Server-In'
# The rules for logging on the service account needs: never at the keyboard, by remote desktop or over the network, and
# allowed as a batch job, which is what a scheduled task is (Windows does not always add that one by itself).
$Script:ServiceLogonRights = @('SeDenyInteractiveLogonRight', 'SeDenyRemoteInteractiveLogonRight', 'SeDenyNetworkLogonRight', 'SeBatchLogonRight')

# Writes one line to the change summary.
function Add-Change {
    param([string]$Text)
    $Script:ChangeLog.Add($Text) | Out-Null
}

# Prints the changes made during this run.
function Show-Changes {
    Write-Host ''
    Write-Host 'Changes made by this run:'
    if ($Script:ChangeLog.Count -eq 0) {
        Write-Host '  (none)'
    } else {
        foreach ($Item in $Script:ChangeLog) {
            Write-Host "  - $Item"
        }
    }
}

# Converts a SecureString to a plain string without showing or logging it.
function Read-SecureStringPlain {
    param([Security.SecureString]$Secure)
    $Pointer = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($Secure)
    try {
        return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($Pointer)
    } finally {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($Pointer)
    }
}

# Whether a value holds only the printable ASCII characters 0x21 to 0x7E, without spaces.
function Test-PrintableAscii {
    param([string]$Text)
    return ($Text -match '^[\x21-\x7E]+$')
}

# Makes a SCRAM-SHA-256 password verifier with .NET's PBKDF2-HMAC-SHA-256 and HMAC-SHA-256.
function Get-ScramSha256Verifier {
    param([string]$Password, [byte[]]$Salt = $null, [int]$Iterations = 4096)
    if (-not (Test-PrintableAscii $Password)) {
        throw 'Database passwords must use only printable ASCII characters without spaces (0x21 to 0x7E): PostgreSQL normalizes other characters before hashing, so the SCRAM-SHA-256 verifier would not match.'
    }
    $SaltBytes = $Salt
    if ($null -eq $SaltBytes) {
        $SaltBytes = New-Object byte[] 16
        $Rng = [Security.Cryptography.RandomNumberGenerator]::Create()
        try { $Rng.GetBytes($SaltBytes) } finally { $Rng.Dispose() }
    }
    $Kdf = [Security.Cryptography.Rfc2898DeriveBytes]::new(
        $Password, [byte[]]$SaltBytes, $Iterations, [Security.Cryptography.HashAlgorithmName]::SHA256)
    try { $SaltedPassword = $Kdf.GetBytes(32) } finally { $Kdf.Dispose() }
    $Hmac = [Security.Cryptography.HMACSHA256]::new()
    $Hmac.Key = [byte[]]$SaltedPassword
    try { $ClientKey = $Hmac.ComputeHash([Text.Encoding]::UTF8.GetBytes('Client Key')) } finally { $Hmac.Dispose() }
    $Sha = [Security.Cryptography.SHA256]::Create()
    try { $StoredKey = $Sha.ComputeHash([byte[]]$ClientKey) } finally { $Sha.Dispose() }
    $ServerHmac = [Security.Cryptography.HMACSHA256]::new()
    $ServerHmac.Key = [byte[]]$SaltedPassword
    try { $ServerKey = $ServerHmac.ComputeHash([Text.Encoding]::UTF8.GetBytes('Server Key')) } finally { $ServerHmac.Dispose() }
    return ('SCRAM-SHA-256$' + [string]$Iterations + ':' + [Convert]::ToBase64String($SaltBytes) + '$' +
        [Convert]::ToBase64String($StoredKey) + ':' + [Convert]::ToBase64String($ServerKey))
}

# Refuses to continue unless the verifier matches the RFC 7677 example vector.
function Assert-ScramSelfCheck {
    $Salt = [Convert]::FromBase64String('W22ZaJ0SNY7soEsUEjb6gQ==')
    $Got = Get-ScramSha256Verifier -Password 'pencil' -Salt $Salt -Iterations 4096
    $Expected = 'SCRAM-SHA-256$4096:W22ZaJ0SNY7soEsUEjb6gQ==$WG5d8oPm3OtcPnkdi4Uo7BkeZkBFzpcXkuLmtbsT4qY=:wfPLwcE6nTWhTAmQ7tl2KeoiWGPlZqQxSrmfPwDl2dU='
    if ($Got -cne $Expected) {
        throw 'The PostgreSQL SCRAM-SHA-256 verifier self-check did not match RFC 7677; refusing to continue.'
    }
}

# Makes a random password from 32 random bytes as base64url, with a fixed prefix that supplies the upper-case,
# lower-case, digit and symbol Windows local accounts require.
function New-RandomPassword {
    $Bytes = New-Object byte[] 32
    $Rng = [Security.Cryptography.RandomNumberGenerator]::Create()
    try { $Rng.GetBytes($Bytes) } finally { $Rng.Dispose() }
    $Text = [Convert]::ToBase64String($Bytes).Replace('+', '-').Replace('/', '_').TrimEnd('=')
    return 'Aa1-' + $Text
}

# Reads one hidden line.
function Read-HiddenLine {
    param([string]$Prompt)
    $Secure = Read-Host -Prompt $Prompt -AsSecureString
    return (Read-SecureStringPlain $Secure)
}

# Reads a new secret twice, hidden, and checks its basic shape before accepting it.
function Read-NewSecret {
    param(
        [string]$Prompt,
        [int]$Minimum = 1,
        [switch]$PrintableOnly
    )
    while ($true) {
        $First = Read-HiddenLine $Prompt
        if ([string]::IsNullOrEmpty($First)) {
            Write-Warning 'A value is needed.'
            continue
        }
        if ($First.Length -lt $Minimum) {
            Write-Warning ("Use at least {0} characters." -f $Minimum)
            continue
        }
        if ($First -match '[\x00-\x1F\x7F]') {
            Write-Warning 'Use one line without control characters.'
            continue
        }
        if ($First -ne $First.Trim()) {
            Write-Warning 'Do not start or end the value with spaces.'
            continue
        }
        if ($PrintableOnly -and -not (Test-PrintableAscii $First)) {
            Write-Warning 'Use printable ASCII characters without spaces (0x21 to 0x7E).'
            continue
        }
        $Second = Read-HiddenLine 'the same again'
        if ($First -cne $Second) {
            Write-Warning 'The two values were not the same.'
            continue
        }
        return $First
    }
}

# Reads a secret that may already exist: Enter keeps it, and '-' clears it when allowed.
function Read-SecretValue {
    param(
        [string]$Prompt,
        [string]$Current = '',
        [int]$Minimum = 0,
        [switch]$AllowClear,
        [switch]$PrintableOnly
    )
    if ($PrintableOnly -and $Current -ne '' -and -not (Test-PrintableAscii $Current)) {
        Write-Warning 'The current value cannot be kept: use only printable ASCII characters without spaces (0x21 to 0x7E).'
        $Current = ''
    }
    while ($true) {
        if ($Current) {
            $Hint = "$Prompt [Enter keeps the current value"
            if ($AllowClear) { $Hint += '; type - to clear' }
            $Hint += ']'
            $First = Read-HiddenLine $Hint
            if ($First -eq '') { return $Current }
            if ($First -eq '-' -and $AllowClear) { return '' }
        } else {
            $Hint = "$Prompt"
            if ($AllowClear) { $Hint += ' [blank leaves it empty]' }
            $First = Read-HiddenLine $Hint
            if ($First -eq '' -and $AllowClear) { return '' }
        }
        if ([string]::IsNullOrEmpty($First)) {
            Write-Warning 'A value is needed.'
            continue
        }
        if ($First.Length -lt $Minimum) {
            Write-Warning ("Use at least {0} characters." -f $Minimum)
            continue
        }
        if ($First -match '[\x00-\x1F\x7F]' -or $First -ne $First.Trim()) {
            Write-Warning 'Use one line without control characters or surrounding spaces.'
            continue
        }
        if ($PrintableOnly -and -not (Test-PrintableAscii $First)) {
            Write-Warning 'Use printable ASCII characters without spaces (0x21 to 0x7E).'
            continue
        }
        $Second = Read-HiddenLine 'the same again'
        if ($First -cne $Second) {
            Write-Warning 'The two values were not the same.'
            continue
        }
        return $First
    }
}

# Asks a yes/no question and shows the default.
function Read-YesNo {
    param([string]$Prompt, [bool]$Default = $false)
    $Suffix = if ($Default) { '[Y/n]' } else { '[y/N]' }
    while ($true) {
        $Answer = Read-Host "$Prompt $Suffix"
        if ([string]::IsNullOrWhiteSpace($Answer)) {
            return $Default
        }
        switch -Regex ($Answer.Trim()) {
            '^(y|yes)$' { return $true }
            '^(n|no)$' { return $false }
            default { Write-Warning 'Answer yes or no.' }
        }
    }
}

# Reads one non-secret line with a shown default.
function Read-TextValue {
    param(
        [string]$Prompt,
        [string]$Default = '',
        [switch]$AllowEmpty,
        [switch]$Clearable,
        [switch]$AbsolutePath
    )
    while ($true) {
        $Shown = $Default
        if ($Shown) {
            $Answer = Read-Host "$Prompt [$Shown]"
        } else {
            $Answer = Read-Host $Prompt
        }
        if ($Answer -eq '') {
            $Value = $Default
        } else {
            $Value = $Answer.Trim()
        }
        if ($Value -eq '-' -and $Clearable) { return '' }
        if ([string]::IsNullOrEmpty($Value) -and -not $AllowEmpty) {
            Write-Warning 'A value is needed.'
            continue
        }
        if ($Value -match '[\r\n]') {
            Write-Warning 'Use one line.'
            continue
        }
        if ($AbsolutePath -and $Value -ne '' -and -not [IO.Path]::IsPathRooted($Value)) {
            Write-Warning 'Give a full path.'
            continue
        }
        return $Value
    }
}

# Reads a whole number inside the range Strata accepts, or nothing where that may be the answer.
function Read-WholeNumber {
    param([string]$Prompt, [string]$Default, [int]$Least, [int]$Most, [switch]$AllowBlank)
    while ($true) {
        $Text = Read-TextValue $Prompt $Default -AllowEmpty:$AllowBlank -Clearable:$AllowBlank
        if ($AllowBlank -and $Text -eq '') { return '' }
        $Number = 0
        if ([int]::TryParse($Text, [ref]$Number) -and $Number -ge $Least -and $Number -le $Most) {
            return $Number
        }
        Write-Warning ("Give a whole number from {0} to {1}." -f $Least, $Most)
    }
}

# Reads one of a fixed set of words.
function Read-Choice {
    param([string]$Prompt, [string[]]$Choices, [string]$Default)
    while ($true) {
        $Shown = $Choices -join ', '
        $Answer = Read-Host "$Prompt ($Shown) [$Default]"
        if ([string]::IsNullOrWhiteSpace($Answer)) { $Answer = $Default }
        $Answer = $Answer.Trim().ToLowerInvariant()
        foreach ($Choice in $Choices) {
            if ($Choice.ToLowerInvariant() -eq $Answer) { return $Choice.ToLowerInvariant() }
        }
        Write-Warning ("Choose one of: {0}." -f ($Choices -join ', '))
    }
}

# Quotes one argument for a Windows command line.
function Quote-Argument {
    param([string]$Argument)
    if ($Argument -eq '') { return '""' }
    if ($Argument -notmatch '[\s"]') { return $Argument }
    $Escaped = $Argument -replace '(\\*)"', '$1$1\"'
    $Escaped = $Escaped -replace '(\\+)$', '$1$1'
    return '"' + $Escaped + '"'
}

# Joins arguments into one Windows command line.
function Join-Arguments {
    param([string[]]$Arguments)
    return (($Arguments | ForEach-Object { Quote-Argument $_ }) -join ' ')
}

# Takes out of this process, and so out of every program it starts, what the one who started it could have had put there by a
# program without rights: the variables above, and every folder on the PATH but Windows' own, where a library can wait.
function Clear-Environment {
    foreach ($Name in @([Environment]::GetEnvironmentVariables().Keys)) {
        if ([string]$Name -match $Script:ForeignVariables) { [Environment]::SetEnvironmentVariable([string]$Name, $null) }
    }
    $Script:GivenPath = [string]$env:PATH
    $System = [Environment]::SystemDirectory
    $env:PATH = @($System, [IO.Path]::GetDirectoryName($System), "$System\Wbem", "$System\WindowsPowerShell\v1.0") -join ';'
}

# Runs a short helper program, optionally with hidden standard input, and captures its output.
function Invoke-CapturedProcess {
    param(
        [string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$StandardInput = '',
        [hashtable]$Environment = @{},
        [string]$WorkingDirectory = ''
    )
    $Info = New-Object System.Diagnostics.ProcessStartInfo
    $Info.FileName = $FilePath
    $Info.Arguments = Join-Arguments $Arguments
    $Info.UseShellExecute = $false
    $Info.CreateNoWindow = $true
    # Not the folder this was started in, where a program looks for a library it finds nowhere else.
    $Info.WorkingDirectory = $(if ($WorkingDirectory -ne '') { $WorkingDirectory } else { [Environment]::SystemDirectory })
    $Info.RedirectStandardInput = $true
    $Info.RedirectStandardOutput = $true
    $Info.RedirectStandardError = $true
    foreach ($Name in $Environment.Keys) {
        $Info.EnvironmentVariables[$Name] = [string]$Environment[$Name]
    }
    $Process = New-Object System.Diagnostics.Process
    $Process.StartInfo = $Info
    if (-not $Process.Start()) {
        throw "Could not start $FilePath."
    }
    $OutTask = $Process.StandardOutput.ReadToEndAsync()
    $ErrTask = $Process.StandardError.ReadToEndAsync()
    if ($StandardInput -ne '') {
        $Bytes = [Text.Encoding]::UTF8.GetBytes($StandardInput)
        $Process.StandardInput.BaseStream.Write($Bytes, 0, $Bytes.Length)
        $Process.StandardInput.BaseStream.Flush()
    }
    $Process.StandardInput.Close()
    $Process.WaitForExit()
    return @{
        ExitCode = $Process.ExitCode
        Out = $OutTask.Result
        Err = $ErrTask.Result
    }
}

# Removes a secret from text before showing an error.
function Hide-Secret {
    param([string]$Text, [string]$Secret)
    if ([string]::IsNullOrEmpty($Text)) { return '' }
    if ([string]::IsNullOrEmpty($Secret)) { return $Text }
    return $Text.Replace($Secret, '[redacted]')
}

# Reads the [options] entries from a settings file as Strata does (src/basics/ConfigFile.cpp): everything after the first = or :
# belongs to the value, and an indented line goes on with the list above it.
function Read-ExistingConfig {
    param([string]$Path)
    $Values = @{}
    $InOptions = $false
    $Name = ''
    foreach ($Line in [IO.File]::ReadAllLines($Path)) {
        $Trimmed = $Line.Trim()
        if ($Trimmed -eq '' -or $Trimmed.StartsWith('#') -or $Trimmed.StartsWith(';')) { continue }
        if ($Line -match '^[ \t]') {
            if ($InOptions -and $Name -ne '') { $Values[$Name] += $Trimmed }
        } elseif ($Trimmed -match '^\[(.+)\]$') {
            $InOptions = ($Matches[1].Trim() -ieq 'options')
            $Name = ''
        } elseif ($InOptions -and $Trimmed -match '^([^=:]+?)\s*[=:]\s*(.*)$') {
            $Name = $Matches[1].Trim().ToLowerInvariant()
            $Values[$Name] = $Matches[2].Trim()
        }
    }
    foreach ($Name in @($Values.Keys)) { # None, or False where no yes or no is asked for, is a value left out, as Strata reads it
        if ($Values[$Name] -ceq 'None' -or ($Values[$Name] -ceq 'False' -and $Name -notin 'list_db', 'https')) { $Values[$Name] = '' }
    }
    return $Values
}

# Gets a non-secret value from the existing configuration, or a fallback.
function Existing-Value {
    param([string]$Name, [string]$Fallback = '')
    if ($Script:Existing.ContainsKey($Name)) { return [string]$Script:Existing[$Name] }
    return $Fallback
}

# Whether an address is one of the loopback names or addresses.
function Test-LoopbackAddress {
    param([string]$Address)
    return ($Address -in @('127.0.0.1', 'localhost', '::1'))
}

# Returns the security identifier of the owner of a file or folder.
function Get-PathOwnerSid {
    param([string]$Path)
    $Acl = Get-Acl -LiteralPath $Path
    return $Acl.GetOwner([Security.Principal.SecurityIdentifier]).Value
}

# Whether a path has the reparse point attribute (symlink, junction or mount point).
function Test-ReparsePoint {
    param([string]$Path)
    $Attributes = [IO.File]::GetAttributes($Path)
    return (($Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
}

# Refuses any existing folder or file in a path that is a reparse point.
function Assert-NoReparseInPath {
    param([string]$FullPath, [string]$What)
    $Current = [IO.Path]::GetPathRoot($FullPath)
    $Parts = $FullPath.Substring($Current.Length).Split([char[]]@('\'), [StringSplitOptions]::RemoveEmptyEntries)
    foreach ($Part in $Parts) {
        $Current = Join-Path $Current $Part
        $Attributes = $null
        try {
            $Attributes = [IO.File]::GetAttributes($Current)
        } catch [IO.FileNotFoundException] {
            break
        } catch [IO.DirectoryNotFoundException] {
            break
        }
        if (($Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            throw "$What cannot contain a reparse point: $Current"
        }
    }
}

# The full path of a program that belongs to Windows, from Windows itself and not from the environment.
function Get-SystemProgram {
    param([string]$Name)
    $Path = Join-Path ([Environment]::SystemDirectory) $Name
    if (-not [IO.File]::Exists($Path)) { throw "$Name was not found at $Path." }
    return $Path
}

# Refuses a file that has more than one hard link, and a link itself. Windows is asked through the file opened for its
# attributes alone, which needs no right to read what is in it.
function Assert-SingleHardLink {
    param([string]$Path)
    (Open-ItemItself -Path $Path -Rights 0x80).Dispose()
}

# Whether an owner and an access list leave every change the mask names to administrators. With $ThisItemOnly, rules that
# only later entries inherit are passed over; without it they count too.
function Test-ListKeepsOthersOut {
    param($Acl, [int]$Mask, [bool]$ThisItemOnly = $false)
    $Administrators = @($Script:AdministratorsSid, $Script:SystemSid, $Script:TrustedInstallerSid)
    if ($Acl.GetOwner([Security.Principal.SecurityIdentifier]).Value -notin $Administrators) { return $false }
    # review: CREATOR OWNER alone is passed over: it is nobody's login, stands on every folder below Program Files, and
    # becomes whoever makes an entry there, which only the principals judged here may do.
    foreach ($Rule in @($Acl.Access)) {
        if ($Rule.AccessControlType -ne [Security.AccessControl.AccessControlType]::Allow) { continue }
        if ($ThisItemOnly -and ($Rule.PropagationFlags -band [Security.AccessControl.PropagationFlags]::InheritOnly) -ne 0) { continue }
        $Rights = ConvertTo-SpecificFileRights ([int]$Rule.FileSystemRights)
        if (($Rights -band $Mask) -eq 0) { continue }
        if ((Get-AccessRuleSid $Rule) -notin ($Administrators + 'S-1-3-0')) { return $false }
    }
    return $true
}

# Whether a file or folder is no link, is owned by administrators, and no other principal may change it.
function Test-AdminOnlyItem {
    param([string]$Path)
    try {
        if (Test-ReparsePoint $Path) { return $false }
        return (Test-ListKeepsOthersOut -Acl (Get-Acl -LiteralPath $Path) -Mask 0x000D0156)
    } catch {
        return $false
    }
}

# Refuses a path when a folder above it is a link, or when others than administrators could rename, remove or replace what
# lies there. That they may add something beside it, as every user may in the root of drive C:, does no harm.
function Assert-FoldersAboveTrusted {
    param([string]$Path, [string]$What)
    if ($Path -notmatch '^[A-Za-z]:\\' -or (New-Object IO.DriveInfo($Path.Substring(0, 1))).DriveType -eq [IO.DriveType]::Network) {
        throw "$What has to lie on a disk of this computer: $Path"
    }
    $Above = Split-Path -Parent $Path
    while ($Above -ne '') {
        $Next = Split-Path -Parent $Above
        $Mask = 0x000C0040 # delete what others made in it, change its access list, become its owner
        if ($Next -ne '') { $Mask = 0x000D0040 } # and delete or rename it, which nobody can with a drive
        if ((Test-ReparsePoint $Above) -and $Next -ne '') { throw "$What cannot lie below a reparse point: $Above" }
        if (-not (Test-ListKeepsOthersOut -Acl (Get-Acl -LiteralPath $Above) -Mask $Mask -ThisItemOnly $true)) {
            throw "Others than administrators could replace what lies in $Above, so $What cannot be there: $Path"
        }
        $Above = $Next
    }
}

# Whether a folder exists that only administrators may change.
function Test-AdminOnlyDirectory {
    param([string]$Path)
    return ([IO.Directory]::Exists($Path) -and (Test-AdminOnlyItem $Path))
}

# Refuses a program, apps or client folder in which any other account, the service's own included, may change one entry.
function Assert-ProgramAdminOnly {
    $Stack = New-Object 'System.Collections.Generic.Stack[string]'
    $Stack.Push($Script:ProgramDir)
    while ($Stack.Count -gt 0) {
        $Entry = $Stack.Pop()
        if (-not (Test-AdminOnlyItem $Entry)) {
            throw "Only administrators may be able to change what Strata runs, and others can change this: $Entry"
        }
        if ([IO.Directory]::Exists($Entry)) {
            foreach ($Child in [IO.Directory]::GetFileSystemEntries($Entry)) { $Stack.Push($Child) }
        }
    }
}

# Refuses a folder that is not administrators-only.
function Assert-AdminOnlyDirectory {
    param([string]$Path, [string]$What)
    if (-not (Test-AdminOnlyDirectory $Path)) {
        throw "$What must be an Administrators-only folder: $Path"
    }
}

# Refuses addons_path or client_dir unless it is inside the administrators-only program folder.
function Assert-AdminOnlyInsideProgram {
    param([string]$Path, [string]$What)
    if ([string]::IsNullOrWhiteSpace($Path)) { throw "$What is needed." }
    $Full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    $Root = [IO.Path]::GetFullPath($Script:ProgramDir).TrimEnd('\')
    if (-not $Full.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "$What must be a folder inside $Root so no user can change what Strata loads or serves: $Full"
    }
    Assert-NoReparseInPath $Full $What
    $Probe = $Full
    while (-not [IO.Directory]::Exists($Probe)) {
        $Parent = Split-Path -Parent $Probe
        if ([string]::IsNullOrEmpty($Parent) -or $Parent -eq $Probe) { break }
        $Probe = $Parent
    }
    Assert-AdminOnlyDirectory $Probe $What
}

# Checks one relative path from a release hash manifest.
function Assert-ManifestRelativePath {
    param([string]$Relative)
    if ([string]::IsNullOrEmpty($Relative) -or $Relative.StartsWith('/') -or
        $Relative.IndexOf('\') -ge 0 -or $Relative.EndsWith('/') -or $Relative -match '[\x00-\x1F\x7F]') {
        throw "Release hash list has an invalid relative path: $Relative"
    }
    foreach ($Segment in $Relative.Split('/')) {
        if ($Segment -eq '' -or $Segment -eq '.' -or $Segment -eq '..') {
            throw "Release hash list has an invalid relative path: $Relative"
        }
    }
}

# Computes the lower-case SHA-256 of a file, holding it open without sharing write.
function Get-FileSha256 {
    param([string]$Path)
    $Stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $Sha = [Security.Cryptography.SHA256]::Create()
        try { $Hash = $Sha.ComputeHash($Stream) } finally { $Sha.Dispose() }
        return ([BitConverter]::ToString($Hash).Replace('-', '').ToLowerInvariant())
    } finally {
        $Stream.Dispose()
    }
}

# Computes SHA-256 from a stream and leaves it at its start again.
function Get-StreamSha256 {
    param([IO.Stream]$Stream)
    $Stream.Position = 0
    $Sha = [Security.Cryptography.SHA256]::Create()
    try { $Hash = $Sha.ComputeHash($Stream) } finally { $Sha.Dispose() }
    $Stream.Position = 0
    return ([BitConverter]::ToString($Hash).Replace('-', '').ToLowerInvariant())
}

# Lists every entry below a release without following reparse points; optionally refuses one that others than administrators
# own or can change.
function Get-ReleaseEntries {
    param([string]$Root, [string]$What, [bool]$CheckAccess)
    $Entries = New-Object 'System.Collections.Generic.List[object]'
    $Stack = New-Object 'System.Collections.Generic.Stack[string]'
    $Stack.Push($Root)
    while ($Stack.Count -gt 0) {
        $Folder = $Stack.Pop()
        foreach ($Entry in [IO.Directory]::GetFileSystemEntries($Folder)) {
            $Attributes = [IO.File]::GetAttributes($Entry)
            if (($Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
                throw "$What cannot contain a reparse point: $Entry"
            }
            $IsDirectory = (($Attributes -band [IO.FileAttributes]::Directory) -ne 0)
            if ($CheckAccess -and -not (Test-AdminOnlyItem $Entry)) {
                throw "$What holds something that others than administrators own or can change: $Entry"
            }
            if (-not $IsDirectory) { Assert-SingleHardLink $Entry }
            $Relative = $Entry.Substring($Root.Length).TrimStart([char]'\').Replace('\', '/')
            $Entries.Add(@{ FullName = $Entry; Relative = $Relative; IsDirectory = $IsDirectory })
            if ($IsDirectory) { $Stack.Push($Entry) }
        }
    }
    return $Entries
}

# Removes an installer-made program copy after checking that it is a real folder only administrators may change, with no links.
function Remove-ProgramCopy {
    param([string]$Path)
    if (-not [IO.Directory]::Exists($Path)) { return }
    Assert-AdminOnlyDirectory $Path 'An old program folder that is to be removed'
    [void](Get-ReleaseEntries -Root $Path -What 'Old program folder' -CheckAccess $true)
    Remove-Item -LiteralPath $Path -Recurse -Force
}

# Refuses a release that a normal user could still change: its list of hashes proves nothing when that user can write both the
# files and the list, and the program in it runs as administrator.
function Assert-ReleasePlaceTrusted {
    param([string]$Path)
    Assert-FoldersAboveTrusted $Path 'the release folder'
    if (-not (Test-AdminOnlyItem $Path)) {
        throw "Others than administrators own or can change the release folder: $Path. Copy the release, as administrator, into a new folder below $env:ProgramFiles, which only administrators can change, and name that one (installer/README.md says how)."
    }
    [void](Get-ReleaseEntries -Root $Path -What 'Release folder' -CheckAccess $true)
}

# Picks what is copied out of a release: the program, the libraries beside it, and the apps and client folders.
function Select-ReleaseFiles {
    param([object[]]$Entries)
    foreach ($Entry in $Entries) {
        if ($Entry.IsDirectory) { continue }
        if ([string]$Entry.Relative -match '^(?i:strata\.exe|[^/]+\.dll|(apps|client)/.+)\z') { $Entry }
    }
}

# Refuses a release without the libraries strata.exe needs beside it.
function Assert-RuntimeLibraries {
    param([string[]]$Names, [string]$Folder)
    $Top = @($Names | Where-Object { $_ -match '^[^/]+\.dll\z' })
    foreach ($Needed in 'libpq', 'libssl', 'libcrypto') {
        if (@($Top | Where-Object { $_ -match "^$Needed.*\.dll\z" }).Count -eq 0) { throw "Release has no $Needed DLL beside strata.exe: $Folder" }
    }
}

# Reads a release's list of hashes: each file's path in small letters, and its SHA-256.
function Read-ReleaseHashes {
    param([string]$Path)
    $Declared = @{}
    foreach ($Line in [IO.File]::ReadAllLines($Path)) {
        if ($Line.Trim() -eq '') { continue }
        if ($Line -notmatch '^([0-9A-Fa-f]{64}) [ *](.+)$') {
            throw "Each line of $Path must be '<64 hexadecimal digits>  <relative path>'."
        }
        $Hash = $Matches[1].ToLowerInvariant()
        $Listed = $Matches[2]
        while ($Listed.StartsWith('./')) { $Listed = $Listed.Substring(2) }
        Assert-ManifestRelativePath $Listed
        $Key = $Listed.ToLowerInvariant()
        if ($Declared.ContainsKey($Key)) { throw "Release hash list names $Listed twice." }
        if ($Key -eq 'strata.sha256') { throw 'The release hash list must not list itself.' }
        $Declared[$Key] = $Hash
    }
    return $Declared
}

# Refuses a release whose list and files are not the same, name by name and byte by byte.
function Assert-ReleaseHashes {
    param([object[]]$Files, [hashtable]$Declared, [string]$ListPath)
    $Present = @{}
    foreach ($File in $Files) { $Present[([string]$File.Relative).ToLowerInvariant()] = $true }
    foreach ($Key in $Present.Keys) {
        if (-not $Declared.ContainsKey($Key)) { throw "Release hash list $ListPath does not list $Key." }
    }
    foreach ($Key in $Declared.Keys) {
        if (-not $Present.ContainsKey($Key)) { throw "Release hash list $ListPath lists $Key, which is not copied from the release." }
    }
    foreach ($File in $Files) {
        if ((Get-FileSha256 -Path ([string]$File.FullName)) -cne $Declared[([string]$File.Relative).ToLowerInvariant()]) {
            throw "Release file $($File.Relative) does not match its SHA-256 in $ListPath."
        }
    }
}

# Checks who can change the release (first of all, and not in a dry run), then its layout, runtime DLLs and hashes, and
# returns where its built client lives.
function Get-ReleaseLayout {
    param([string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path)) { throw 'Name the built release folder.' }
    $Full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    if (-not [IO.Directory]::Exists($Full)) { throw "Release folder not found: $Full" }
    if (Test-ReparsePoint $Full) { throw "Release folder cannot be a reparse point: $Full" }
    if (-not $Script:DryRun) { Assert-ReleasePlaceTrusted $Full }
    $Files = @(Select-ReleaseFiles (Get-ReleaseEntries -Root $Full -What 'Release folder' -CheckAccess $false))
    $Names = @($Files | ForEach-Object { ([string]$_.Relative).ToLowerInvariant() })
    if ('strata.exe' -notin $Names) { throw "Release has no strata.exe: $Full" }
    if (@($Names | Where-Object { $_ -match '^apps/' }).Count -eq 0) { throw "Release has no apps folder, or an empty one: $Full" }
    Assert-RuntimeLibraries $Names $Full
    if ('client/dist/index.html' -in $Names) { $Client = 'client\dist' }
    elseif ('client/index.html' -in $Names) { $Client = 'client' }
    else { throw "Release client folder has neither client\dist\index.html nor client\index.html: $Full" }
    $ListPath = Join-Path $Full 'strata.sha256'
    if (-not [IO.File]::Exists($ListPath)) { throw "Release has no strata.sha256 list of SHA-256 hashes: $Full" }
    $Declared = Read-ReleaseHashes $ListPath
    Assert-ReleaseHashes $Files $Declared $ListPath
    return @{ Root = $Full; Exe = (Join-Path $Full 'strata.exe'); ClientRelative = $Client; Hashes = $Declared; Files = $Files }
}

# Seals a password as the settings file keeps it: strata master-password writes it into a file of its own in a new folder, so
# that the administrator's hand makes nothing in the folders of the service.
function Get-SealedPassword {
    param([string]$Exe, [string]$Password)
    $Folder = New-AdministratorsOnlyFolder 'Strata-sealing'
    try {
        $File = Join-Path $Folder 'strata.conf'
        [IO.File]::WriteAllText($File, "[options]`r`n")
        $Said = Invoke-CapturedProcess -FilePath $Exe -Arguments @('master-password', '-c', $File) -StandardInput ($Password + "`n" + $Password + "`n")
        $Sealed = [string](Read-ExistingConfig $File)['admin_passwd']
        if ($Said.ExitCode -ne 0 -or $Sealed -eq '') {
            throw ("strata master-password failed ({0}): {1}" -f $Said.ExitCode, (Hide-Secret ($Said.Err + ' ' + $Said.Out).Trim() $Password))
        }
        return $Sealed
    } finally {
        Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# Starts the release's program before anything is changed: on a fresh Windows a library it needs may be missing, its OpenSSL
# may be too old to seal a password, and one from before there was a list of allowed apps would load whatever lies in its
# apps folder.
function Assert-ReleaseRuns {
    param([string]$Exe)
    $Folder = New-AdministratorsOnlyFolder 'Strata-first-start'
    try {
        $File = Join-Path $Folder 'strata.conf'
        $Said = Invoke-CapturedProcess -FilePath $Exe -Arguments @('config', $File)
        if ($Said.ExitCode -eq -1073741515) { # 0xC0000135
            throw "strata.exe of this release does not start: a library it needs is missing on this computer. A release has them beside strata.exe, those of Microsoft's Visual C++ (msvcp140.dll, vcruntime140.dll and others) included."
        }
        if ($Said.ExitCode -ne 0 -or -not [IO.File]::Exists($File)) {
            throw ("strata.exe of this release does not work on this computer (exit code {0}): {1}" -f $Said.ExitCode, ($Said.Err + ' ' + $Said.Out).Trim())
        }
        if ([IO.File]::ReadAllText($File) -notmatch '(?m)^[#; ]*apps_allowed\b') {
            throw 'This release is older than this installer: its server does not know apps_allowed, the list of the libraries it may load, and would load every library in its apps folder. Take a newer release.'
        }
    } finally {
        Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction SilentlyContinue
    }
    [void](Get-SealedPassword -Exe $Exe -Password (New-RandomPassword))
}

# Makes a sort key that orders PostgreSQL version folders by number, not by their digits.
function Get-PostgresVersionSortKey {
    param([string]$Name)
    if ($Name -notmatch '^\d+(\.\d+)*$') { return '' }
    return (@($Name.Split('.') | ForEach-Object { $_.PadLeft(6, '0') }) -join '.')
}

# Finds psql in an administrators-only folder, preferring the default PostgreSQL folders.
function Find-Psql {
    if ($env:ProgramFiles) {
        $Root = Join-Path $env:ProgramFiles 'PostgreSQL'
        if ([IO.Directory]::Exists($Root) -and (Test-AdminOnlyDirectory $Root)) {
            $Dirs = @([IO.Directory]::GetDirectories($Root) | ForEach-Object {
                @{ Path = $_; Key = (Get-PostgresVersionSortKey (Split-Path -Leaf $_)) }
            } | Where-Object { $_.Key -ne '' } | Sort-Object Key -Descending)
            foreach ($Dir in $Dirs) {
                $Candidate = Join-Path $Dir.Path 'bin\psql.exe'
                if ([IO.File]::Exists($Candidate) -and (Test-AdminOnlyDirectory (Split-Path -Parent $Candidate))) {
                    return $Candidate
                }
            }
        }
    }
    foreach ($Directory in @($Script:GivenPath -split ';')) {
        $Trimmed = $Directory.Trim().Trim('"')
        if ($Trimmed -eq '' -or -not [IO.Path]::IsPathRooted($Trimmed)) { continue }
        if (-not (Test-AdminOnlyDirectory $Trimmed)) { continue }
        $Candidate = Join-Path $Trimmed 'psql.exe'
        if ([IO.File]::Exists($Candidate)) { return $Candidate }
    }
    return ''
}

# The folder with the pg_dump and pg_restore the server starts for backups (pg_path): the one the settings name while it has
# them, or the one psql is in. Empty when there is none that administrators alone can change.
function Get-PostgresPrograms {
    $Psql = Find-Psql
    foreach ($Folder in @((Existing-Value 'pg_path' ''), $(if ($Psql -ne '') { Split-Path -Parent $Psql } else { '' }))) {
        if ($Folder -notmatch '^[A-Za-z]:[\\/]' -or -not (Test-AdminOnlyDirectory $Folder)) { continue }
        $Missing = @('pg_dump.exe', 'pg_restore.exe' | ForEach-Object { Join-Path $Folder $_ } | Where-Object { -not [IO.File]::Exists($_) -or -not (Test-AdminOnlyItem $_) })
        if ($Missing.Count -eq 0) { return $Folder }
    }
    return ''
}

# Runs psql with a password in the child's environment, never on its command line.
function Invoke-Psql {
    param(
        [string]$Psql,
        [string]$HostName,
        [int]$Port,
        [string]$User,
        [string]$Database,
        [string]$Sql,
        [string]$Password = '',
        [string]$SslMode = ''
    )
    if ($SslMode -eq '') { throw 'A PostgreSQL SSL mode is needed for every psql connection.' }
    $Args = @('-X', '-w', '-q', '-t', '-A', '-v', 'ON_ERROR_STOP=1',
        '-h', $HostName, '-p', [string]$Port, '-U', $User, '-d', $Database)
    # review: psql receives the database password through PGPASSWORD in this child's environment; it is never on the command line.
    $Env = @{ PGCONNECT_TIMEOUT = '60'; PGSSLMODE = $SslMode }
    if ($Password -ne '') { $Env['PGPASSWORD'] = $Password }
    $Result = Invoke-CapturedProcess -FilePath $Psql -Arguments $Args -StandardInput ($Sql + "`n") -Environment $Env
    $Result.Out = Hide-Secret $Result.Out $Password
    $Result.Err = Hide-Secret $Result.Err $Password
    return $Result
}

# Quotes a SQL string literal by doubling its single quotes.
function ConvertTo-SqlLiteral {
    param([string]$Value)
    return ("'" + $Value.Replace("'", "''") + "'")
}

# Quotes a checked SQL identifier with double quotes.
function ConvertTo-SqlIdentifier {
    param([string]$Value)
    return ('"' + $Value.Replace('"', '""') + '"')
}

# Checks a database identifier and refuses PostgreSQL's reserved pg_ prefix.
function Assert-DatabaseName {
    param([string]$Name, [string]$What)
    if ($Name -cnotmatch '^[a-z_][a-z0-9_]{0,62}\z') {
        throw "$What has to be a lower-case PostgreSQL name: letters, digits and underscores, at most 63 characters."
    }
    if ($Name -match '^pg_') {
        throw "$What cannot start with pg_: PostgreSQL reserves that prefix."
    }
}

# Refuses a name libpq could read as connection settings (host=..., postgresql://...) or a tool as an option. The letters are
# those Strata's own database manager allows (src/databases/DatabaseNames.cpp), and "_" at the start.
function Assert-PlainDatabaseName {
    param([string]$Name, [string]$What = "A database of Strata's PostgreSQL user")
    if ($Name -cnotmatch '^[A-Za-z0-9_][A-Za-z0-9._-]{0,62}\z') {
        $Shown = $Name -replace '[^\x20-\x7E]', '?'
        throw "$What has a name Strata never gives: '$Shown'. No backup was taken and nothing was updated: find out who made it, rename or remove it, and run this again."
    }
}

# Checks an answer that names a database or role: the one the settings have may be any Strata takes, with capitals, dots and
# hyphens; another may have to be made here, and gets the stricter rule.
function Assert-AnsweredName {
    param([string]$Name, [string]$Setting, [string]$What)
    if ($Name -ceq (Existing-Value $Setting)) { Assert-PlainDatabaseName $Name $What } else { Assert-DatabaseName $Name $What }
}

# The database Strata's database manager keeps its own things in (ManagerDatabaseOf in src/databases/ManagerState.cpp): the one
# name with spaces Strata gives, shortened as it does when PostgreSQL has no room for it.
function Get-ManagerDatabaseName {
    param([string]$User)
    $Name = 'strata manager ' + $User
    if ($Name.Length -le 63) { return $Name }
    $Sha = [Security.Cryptography.SHA256]::Create()
    try { $Sum = $Sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($Name)) } finally { $Sha.Dispose() }
    return $Name.Substring(0, 54) + '_' + ([BitConverter]::ToString($Sum, 0, 4) -replace '-', '').ToLowerInvariant()
}

# Whether a name is one the database manager gives what it has not finished making, or was removing (MadeUpName in
# src/databases/DatabaseWork.cpp). Nobody's data is in it, and the manager clears it away by itself.
function Test-UnfinishedDatabase {
    param([string]$Name)
    return ($Name -cmatch '^making [0-9a-f]{16}\z')
}

# Reads database names PostgreSQL sent as hexadecimal digits, one on each line, so that a name can hold no line of its own.
function ConvertFrom-HexadecimalNames {
    param([string]$Text)
    $Names = New-Object 'System.Collections.Generic.List[string]'
    foreach ($Line in @($Text -split '\r?\n')) {
        $Digits = $Line.Trim()
        if ($Digits -eq '') { continue }
        if ($Digits -cnotmatch '^([0-9a-f]{2})+\z') { throw 'PostgreSQL did not answer with a list of database names.' }
        $Bytes = New-Object byte[] ($Digits.Length / 2)
        for ($At = 0; $At -lt $Bytes.Length; $At++) { $Bytes[$At] = [Convert]::ToByte($Digits.Substring(2 * $At, 2), 16) }
        $Names.Add([Text.Encoding]::UTF8.GetString($Bytes))
    }
    return $Names.ToArray()
}

# Checks a Redis address before writing it: redis:// only for this computer, database 0 to 15, no credentials.
function Assert-RedisUrl {
    param([string]$Url)
    if ($Url -eq '') { throw 'A Redis address is needed when the servers share a Redis.' }
    if ($Url -match '^rediss?://[^/?#]*@') {
        throw 'Redis address must not contain a user name or password; use redis_user and redis_password instead.'
    }
    if ($Url -notmatch '^(redis|rediss)://([^/?#]+)(/[^/?#]*)?$') {
        throw 'Redis address must look like redis://host[:port][/database] or rediss://host[:port][/database], with no user name or password in it.'
    }
    $Scheme = $Matches[1]
    $Authority = $Matches[2]
    $Path = ''
    if ($Matches.ContainsKey(3)) { $Path = $Matches[3] }
    $HostName = ''
    $PortText = ''
    if ($Authority -match '^\[([0-9A-Fa-f:.]+)\](?::([0-9]+))?$') {
        $Inner = $Matches[1]
        if ($Inner -notmatch ':') { throw 'Redis address brackets must hold an IPv6 address.' }
        $HostName = '[' + $Inner + ']'
        if ($Matches.ContainsKey(2)) { $PortText = $Matches[2] }
    } else {
        $HostOnly = $Authority
        if ($Authority -match ':') {
            if ($Authority -notmatch '^([^:]+):([0-9]+)$') { throw 'Redis address host and port must look like host:port.' }
            $HostOnly = $Matches[1]
            $PortText = $Matches[2]
        }
        foreach ($Label in $HostOnly.Split('.')) {
            if ($Label -notmatch '^[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?$') {
                throw 'Redis address host must be a host name, an IPv4 address or a bracketed IPv6 address.'
            }
        }
        $HostName = $HostOnly
    }
    if ($PortText -ne '') {
        $Port = 0
        if ($PortText.Length -gt 5 -or -not [int]::TryParse($PortText, [ref]$Port) -or $Port -lt 1 -or $Port -gt 65535) {
            throw 'Redis address port must be a whole number from 1 to 65535.'
        }
    }
    if ($Path -ne '') {
        $DatabaseText = $Path.Substring(1)
        $Database = 0
        if ($DatabaseText -notmatch '^(0|[1-9][0-9]?)$' -or -not [int]::TryParse($DatabaseText, [ref]$Database) -or $Database -gt 15) {
            throw 'Redis address database must be a whole number from 0 to 15.'
        }
    }
    if ($Scheme -eq 'redis') {
        $Loopback = @('localhost', '127.0.0.1', '[::1]')
        if ($Loopback -notcontains $HostName.ToLowerInvariant()) {
            throw ("redis:// is only allowed for this computer (localhost, 127.0.0.1 or [::1]); use rediss:// for another computer such as {0}." -f $HostName)
        }
    }
}

# Whether a path is a folder itself or lies below it.
function Test-PathInside {
    param([string]$Path, [string]$Folder)
    $Full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    $Root = [IO.Path]::GetFullPath($Folder).TrimEnd('\')
    return ($Full -ieq $Root -or $Full.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase))
}

# Refuses a data, files or secrets folder that would weaken the configuration folder.
function Assert-SafeStateFolder {
    param([string]$Path, [string]$What)
    # review: first version allows state folders only inside the installer-owned state root; loosening this needs a dedicated-path ownership check.
    if ([string]::IsNullOrWhiteSpace($Path)) { return }
    $Full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    $Root = [IO.Path]::GetFullPath($Script:StateRoot).TrimEnd('\')
    if (-not $Full.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "$What must be a dedicated folder inside $Root in this first version."
    }
    $CheckPath = $Root
    if ([IO.Directory]::Exists($CheckPath) -and (([IO.File]::GetAttributes($CheckPath) -band [IO.FileAttributes]::ReparsePoint) -ne 0)) {
        throw "The Strata state folder cannot be a reparse point: $CheckPath"
    }
    foreach ($Segment in $Full.Substring($Root.Length + 1).Split('\')) {
        $CheckPath = Join-Path $CheckPath $Segment
        if ([IO.Directory]::Exists($CheckPath) -and (([IO.File]::GetAttributes($CheckPath) -band [IO.FileAttributes]::ReparsePoint) -ne 0)) {
            throw "$What cannot contain a reparse point: $CheckPath"
        }
    }
}

# Refuses overlapping data, files and secrets folders.
function Assert-DistinctStateFolders {
    param([string]$DataDir, [string]$FilesDir, [string]$SecretsDir)
    $SecretsFull = [IO.Path]::GetFullPath($SecretsDir).TrimEnd('\')
    $DataFull = [IO.Path]::GetFullPath($DataDir).TrimEnd('\')
    if ($SecretsFull -ieq $DataFull -or $SecretsFull.StartsWith($DataFull + '\', [StringComparison]::OrdinalIgnoreCase) -or
        $DataFull.StartsWith($SecretsFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw 'secrets_dir must be separate from data_dir and neither may contain the other.'
    }
    if ($FilesDir -ne '') {
        $FilesFull = [IO.Path]::GetFullPath($FilesDir).TrimEnd('\')
        if ($DataFull.StartsWith($FilesFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
            throw 'data_dir cannot be inside files_dir: the service could then swap it for a folder of its own choice.'
        }
        if ($SecretsFull -ieq $FilesFull -or $SecretsFull.StartsWith($FilesFull + '\', [StringComparison]::OrdinalIgnoreCase) -or
            $FilesFull.StartsWith($SecretsFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
            throw 'secrets_dir must be separate from files_dir and neither may contain the other.'
        }
    }
}

# Chooses the default SSL mode from the connection host and an existing answer.
function Get-DefaultSslMode {
    param([string]$HostName, [string]$Existing = '', [string]$PreviousHost = '')
    if ($Existing -in @('disable', 'allow', 'prefer', 'require', 'verify-ca', 'verify-full') -and
        ($PreviousHost -eq '' -or $PreviousHost -ieq $HostName)) { return $Existing }
    if (Test-LoopbackAddress $HostName) { return 'prefer' }
    return 'verify-full'
}

# Reads a true/false setting from the existing file.
function Read-ExistingBool {
    param([string]$Name, [bool]$Fallback)
    $Text = Existing-Value $Name ''
    if ($Text -eq '') { return $Fallback }
    return (-not ($Text -match '^(?i:false|no|off|0)$'))
}

# Converts a PowerShell boolean to the spelling Strata's settings file accepts.
function ConvertTo-ConfigBool {
    param([bool]$Value)
    if ($Value) { return 'True' }
    return 'False'
}

# Returns the SID of the named local account when it exists.
function Get-LocalAccountSid {
    param([string]$Name)
    try {
        $Account = Get-LocalUser -Name $Name -ErrorAction Stop
        if ($Account) { return $Account.SID.Value }
    } catch {
        return ''
    }
    return ''
}

# Refuses a state folder somebody else than an administrator could have made or can change, and the same of what lies directly
# in it. Not of what lies deeper: that is the service's own, some of it for no other account to read.
function Assert-StateRootTrusted {
    if (-not [IO.Directory]::Exists($Script:StateRoot)) { return }
    if (-not (Test-AdminOnlyItem $Script:StateRoot)) {
        throw "Others than administrators own or can change the Strata state folder (or it is a link), so nothing in it can be believed: $($Script:StateRoot). Look at what it holds, move it aside, and run this again."
    }
    foreach ($Entry in [IO.Directory]::GetFileSystemEntries($Script:StateRoot)) {
        if (Test-ReparsePoint $Entry) { throw "The Strata state folder cannot contain a reparse point: $Entry" }
        if ((Get-PathOwnerSid $Entry) -notin @($Script:AdministratorsSid, $Script:SystemSid)) {
            throw "The Strata state folder contains an entry owned by an untrusted account: $Entry"
        }
        if ([IO.File]::Exists($Entry)) { Assert-SingleHardLink $Entry }
    }
}

# Whether the state folder has the marker this installer writes after taking ownership.
function Test-StateMarker {
    $Marker = Join-Path $Script:StateRoot $Script:StateMarkerName
    if (-not [IO.File]::Exists($Marker)) { return $false }
    if (Test-ReparsePoint $Marker) { throw "The installer state marker cannot be a reparse point: $Marker" }
    if ((Get-PathOwnerSid $Marker) -ne $Script:AdministratorsSid) {
        throw "The installer state marker must be owned by Administrators: $Marker"
    }
    Assert-SingleHardLink $Marker
    return $true
}

# Makes an empty file in the state folder that administrators alone may read or change.
function New-StateFile {
    param([string]$Path)
    $Stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    $Stream.Dispose()
    Set-ExplicitAccessList -Path $Path -IsDirectory $false -Level 'read' -ServiceSid '' -GrantSystem $true
}

# Writes the installer's ownership marker into a state folder already protected by administrators.
function Initialize-StateMarker {
    $Marker = Join-Path $Script:StateRoot $Script:StateMarkerName
    if ([IO.File]::Exists($Marker) -or [IO.Directory]::Exists($Marker)) {
        if (-not [IO.File]::Exists($Marker)) { throw "The installer state marker is not a file: $Marker" }
        [void](Test-StateMarker)
        return
    }
    New-StateFile $Marker
    Add-Change ("Marked the state folder as created by this installer: {0}" -f $Marker)
}

# Checks that the shell is elevated before making changes.
function Assert-Administrator {
    $Identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $Principal = New-Object Security.Principal.WindowsPrincipal($Identity)
    if (-not $Principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Run this installer from an elevated Windows PowerShell window.'
    }
}

# What this run is, from what is there: 'first', 'update', 'again' (an earlier first run failed and left its folder) or
# 'foreign' (a state folder this installer did not make, with something in it).
function Get-RunKind {
    param([bool]$Config, [bool]$Program, [bool]$Service, [bool]$StateFolder, [bool]$Marker, [bool]$StateEmpty)
    if ($StateFolder -and -not $Marker -and -not $StateEmpty -and -not ($Config -or $Program -or $Service)) { return 'foreign' }
    if ($Config -or $Program -or $Service) { return 'update' }
    if ($StateFolder) { return 'again' }
    return 'first'
}

# Whether the task was serving, or trying to, before this run: Windows starts one that ended in failure again after a minute,
# and between two tries it is only 'Ready'. Results: 0 ended by itself, 267011 never started, 267014 stopped by somebody.
function Test-TaskWasServing {
    param([string]$State, [long]$LastResult)
    if ($State -in @('Running', 'Queued')) { return $true }
    return ($State -eq 'Ready' -and $LastResult -notin @(0, 267011, 267014))
}

# Detects whether Strata, its configuration or its service is already present.
function Find-ExistingInstallation {
    if ([IO.File]::Exists($Script:StateRoot)) {
        throw "The Strata state path is a file, not a folder: $($Script:StateRoot)"
    }
    $Script:ExistingConfig = [IO.File]::Exists($Script:ConfigPath)
    $Script:ExistingProgram = [IO.Directory]::Exists($Script:ProgramDir)
    $Task = Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction SilentlyContinue
    $Script:ExistingService = [bool]$Task
    if ($Task) {
        $Script:ServiceWasEnabled = ([string]$Task.State -ne 'Disabled')
        $Script:ServiceWasRunning = Test-TaskWasServing ([string]$Task.State) ([long](Get-ScheduledTaskInfo -TaskName $Script:TaskName).LastTaskResult)
    }
    $Script:ServiceLeftOff = [IO.File]::Exists((Join-Path $Script:StateRoot $Script:ServingMarkName))
    # One that serves all the same was started by somebody who put the backup back.
    $Script:MigrationLeft = (-not $Script:ServiceWasRunning -and [IO.File]::Exists((Join-Path $Script:StateRoot $Script:MigrationMarkName)))
    $StateFolder = [IO.Directory]::Exists($Script:StateRoot)
    if ($Script:DryRun) { # not run as administrator, who alone may look into that folder
        $Script:RunKind = Get-RunKind $Script:ExistingConfig $Script:ExistingProgram $Script:ExistingService $StateFolder $true $false
        return
    }
    Assert-StateRootTrusted
    $Empty = ($StateFolder -and @([IO.Directory]::GetFileSystemEntries($Script:StateRoot)).Count -eq 0)
    $Script:RunKind = Get-RunKind $Script:ExistingConfig $Script:ExistingProgram $Script:ExistingService $StateFolder (Test-StateMarker) $Empty
    if ($Script:RunKind -eq 'foreign') {
        throw "The state folder $($Script:StateRoot) already exists but was not made by this installer. Move it aside before a first install."
    }
    if ($Script:ExistingConfig) {
        $Script:Existing = Read-ExistingConfig $Script:ConfigPath
        $Script:ExistingAdminHash = Existing-Value 'admin_passwd'
    }
}

# Whether to offer a new program: there is none, a release was named, or an update left one that may be older than the database.
function Test-NewProgramDue {
    param([string]$Release)
    if ($Script:MigrationLeft) {
        Write-Host "$($Script:OlderProgram) Give the repaired release."
        return $true
    }
    return (-not $Script:ExistingProgram -or $Release -ne '')
}

# Decides whether the task runs after this run: a new one does, one that serves goes on, and for one that is off the operator
# is asked, with yes as the default when it was an unfinished run that left it so.
function Read-ServiceStart {
    if ($Script:MigrationLeft -and -not [bool]$Script:Plan['DoStrata']) {
        Write-Host "$($Script:OlderProgram) Start it only when the backup of before that update has been put back."
        $Script:ServiceShouldRun = Read-YesNo 'Start the program that is here all the same?' $false
        $Script:ProgramMayBeOlder = -not $Script:ServiceShouldRun
        return
    }
    $Script:ServiceShouldRun = (-not $Script:ExistingService -or $Script:ServiceWasRunning)
    if ($Script:ServiceShouldRun) { return }
    if ($Script:ServiceLeftOff) { Write-Host 'Strata served before an earlier run, which did not finish and switched it off.' }
    $Script:ServiceShouldRun = Read-YesNo 'Start Strata after this, and with this computer from now on?' $Script:ServiceLeftOff
}

# Whether the database this run is about has no administrator with a password of their own. One that cannot be asked has none when
# this run is to make it, and else counts as one that has.
function Test-AdministratorHasNoPassword {
    $Server = Get-StrataServer
    $Settings = Get-PlanDatabaseSettings
    if ($Server.Psql -eq '' -or $Server.User -eq '' -or [string]$Settings.Name -eq '') { return $false }
    Assert-PlainDatabaseName $Server.User 'The Strata PostgreSQL user'
    Assert-PlainDatabaseName ([string]$Settings.Name) 'db_name'
    $Said = Invoke-Psql @Server -Database ([string]$Settings.Name) -Sql $Script:AdministratorQuestion
    if ($Said.ExitCode -ne 0) { return [bool]$Script:Plan['DoPostgres'] }
    return (([string]$Said.Out).Trim() -ceq 't')
}

# Asks for the password of Strata's administrator, where this run starts a server with one database: with yes as the default
# until there is one. A new database lets nobody in without it but with a code that Strata writes where nobody sees it when
# Windows runs it.
function Read-AdministratorPassword {
    if (-not $Script:ServiceShouldRun -or [string](Get-PlanDatabaseSettings).Filter -ne '') { return }
    $Default = -not $Script:ExistingService
    if (-not $Default -and (Test-AdministratorHasNoPassword)) {
        Write-Host "Strata's administrator has no password of their own yet."
        $Default = $true
    }
    if (-not (Read-YesNo "Set the password of Strata's administrator (login admin) now?" $Default)) { return }
    $Script:AdministratorPassword = Read-NewSecret "Password for Strata's administrator, login admin (hidden, at least 12 characters)" 12
}

# The settings as they are after this run: those of before, with what was answered in their place.
function Get-SettingsAfterRun {
    $Settings = $Script:Existing.Clone()
    if ($Script:Plan.ContainsKey('Cfg')) { foreach ($Key in $Script:Plan['Cfg'].Keys) { $Settings[$Key] = [string]$Script:Plan['Cfg'][$Key] } }
    return $Settings
}

# Says how to log in the first time.
function Show-FirstLogin {
    Write-Host ''
    $Settings = Get-PlanDatabaseSettings
    if ([string]$Settings.Filter -ne '') {
        Write-Host "To begin, make a database in the database manager. It asks for the master password, and for the login and password of the new database's administrator."
        Write-Host "Its address has a key in it, another at each start, in a file only the service's account may read. In a window opened as administrator:"
        Write-Host ('  robocopy "{0}" "$env:USERPROFILE" database-manager.txt /B /NJH /NJS /NDL; notepad "$env:USERPROFILE\database-manager.txt"' -f [string](Get-SettingsAfterRun)['data_dir'])
        return
    }
    if ($Script:AdministratorPasswordSet) {
        Write-Host 'Log in as admin with the password you gave.'
        return
    }
    Write-Host 'Log in as admin. When that login has no password yet, or nobody knows it, set one in a window opened as administrator; it is asked for and does not show:'
    Write-Host ('  & "{0}" passwd admin -c "{1}"' -f (Join-Path $Script:ProgramDir 'strata.exe'), $Script:ConfigPath)
}

# Leaves word for the run after this one, should this one not finish, by a failure or a power cut: that Strata is to serve, so
# that nobody switched it off on purpose; or that a new version may have changed the database.
function Set-RunMark {
    param([string]$Name)
    $Mark = Join-Path $Script:StateRoot $Name
    if (-not [IO.File]::Exists($Mark)) { New-StateFile $Mark }
}

# Takes that word back once Strata serves again, or is off because somebody said so.
function Remove-RunMark {
    param([string]$Name)
    $Mark = Join-Path $Script:StateRoot $Name
    if ([IO.File]::Exists($Mark)) { [IO.File]::Delete($Mark) }
}

# Takes back what is noted for the run after this one, as far as this run, which finished, has settled it.
function Remove-SettledMarks {
    $WithService = [bool]$Script:Plan['DoService']
    if ([bool]$Script:Plan['DoStrata'] -or ($WithService -and $Script:ServiceShouldRun)) { Remove-RunMark $Script:MigrationMarkName }
    if ($WithService -and -not $Script:ProgramMayBeOlder) { Remove-RunMark $Script:ServingMarkName }
}

# Says what a dry run found of an earlier installation and of the release it was given.
function Show-DryRunFindings {
    Find-ExistingInstallation
    $Said = @{
        first = 'not found; this run would ask first-install questions.'
        update = 'found; this run would offer update answers.'
        again = 'only a state folder, as a first run that failed leaves it; this run would use it again.'
    }
    Write-Host ("Existing installation: {0}" -f $Said[$Script:RunKind])
    if ($ReleaseDir -eq '') {
        Write-Host 'Release: none given; this run would ask for the folder.'
        return
    }
    $Layout = Get-ReleaseLayout $ReleaseDir
    Write-Host ("Release: {0} has everything it needs, and every file has the hash its list gives." -f $Layout.Root)
    try {
        Assert-ReleasePlaceTrusted $Layout.Root
    } catch {
        Write-Host ("  A real run would stop here: {0}" -f $_.Exception.Message)
    }
}

# What a dry run says it would do, step by step; {0} the program folder, {1} the settings file, {2} the service account,
# {3} the task, {4} the state folder.
$Script:DryRunText = @'

1. PostgreSQL (optional):
   Would ask whether to install a local server or use an existing one.
   A local install takes an official EDB installer, by its URL or as a file: its SHA-256
   has to be the one pinned at the top of this script and its signer EDB. It is copied into a
   new folder only administrators can change and runs with a throwaway superuser password; the
   real one is set afterwards as a SCRAM-SHA-256 verifier, over standard input.
   PostgreSQL would listen on localhost only. Role strata: LOGIN, CREATEDB only when dbfilter
   or list_db needs it, never a superuser; one database of its own, closed to PUBLIC.
   With a database manager (dbfilter and list_db) and no db_restore_user in the settings, on
   an update too, would make role strata_restore, as which backups are brought back: LOGIN and
   no other right, a random password, a temp_file_limit, and nothing in PostgreSQL's log.

2. Redis (optional):
   Would ask whether several servers share one, and for its address, user, password (hidden)
   and CA file. Nothing is downloaded, installed or changed for Redis on Windows.

3. Strata program:
   Would take a release only administrators can change, with no links and with the hash of
   every file in strata.sha256; start its strata.exe once in a folder of its own to see that it
   works on this computer; then copy it to {0}.
   Would list the app libraries of the release with their hashes in apps.allowed there, the only
   ones Strata may load, together with those of your own the present list allows.
   The program of before stays beside it as program.previous.

4. Configuration:
   Would ask each value with a default and write {1},
   which only administrators and the service account can read. Secrets are read hidden and
   never printed; the master password is sealed by strata.exe itself.

5. Service:
   Would make the local account {2}, which may run a scheduled task and may not log on at
   the keyboard, by remote desktop or over the network, and the task '{3}', which starts
   Strata with the computer. The account can change only what is inside the data, files and
   secrets folders in {4}.
   Would ask for the password of Strata's administrator (hidden) and have Strata set it before
   the first start; at the end it says how to log in.
   No firewall rule is made or changed unless -AllowFirewallFrom names who may reach Strata.

6. Update:
   Would switch the task off, refuse to go on while anything else runs as its account, take a
   pg_dump of every database into a backups folder for administrators, replace the program,
   and switch the task on again; one that was off stays off unless you say otherwise. A first
   run on a database that already holds data takes the backup too.
   When the new version fails, the old program and settings come back; after a migration may
   have run, the old version is not started over that database.

Dry run finished. Nothing was changed, made, downloaded or started.
'@

# Prints the plan for -WhatIf without prompting, downloading or changing anything.
function Show-DryRunPlan {
    Write-Host 'Strata installer for Windows - DRY RUN (nothing will be changed)'
    Show-DryRunFindings
    Write-Host ($Script:DryRunText -f $Script:ProgramDir, $Script:ConfigPath, $Script:ServiceAccountName, $Script:TaskName, $Script:StateRoot)
}


# Reads database connection and database-selection answers into the plan.
function Read-DatabaseAnswers {
    param([switch]$WithProvisioning, [switch]$UsePlanConnection)
    $DefaultHost = Existing-Value 'db_host' 'localhost'
    $DefaultPort = 5432
    $PortText = Existing-Value 'db_port' '5432'
    $ParsedPort = 0
    if ([int]::TryParse($PortText, [ref]$ParsedPort) -and $ParsedPort -ge 1 -and $ParsedPort -le 65535) { $DefaultPort = $ParsedPort }
    $DefaultUser = Existing-Value 'db_user' 'strata'
    $DefaultFilter = Existing-Value 'dbfilter' ''
    $DefaultMany = ($DefaultFilter -ne '')
    $DefaultName = Existing-Value 'db_name' 'strata'
    if ($DefaultName -eq '') { $DefaultName = 'strata' }
    $DefaultListBool = Read-ExistingBool 'list_db' $true

    if ($UsePlanConnection) {
        $HostName = [string]$Script:Plan['DbHost']
        $Port = [int]$Script:Plan['DbPort']
    } else {
        $HostName = Read-TextValue 'PostgreSQL host' $DefaultHost
        $Port = Read-WholeNumber 'PostgreSQL port' $DefaultPort 1 65535
    }
    $User = Read-TextValue 'PostgreSQL user for Strata' $DefaultUser
    Assert-AnsweredName $User 'db_user' 'The Strata PostgreSQL user'
    $DefaultSsl = Get-DefaultSslMode $HostName (Existing-Value 'db_sslmode' '') $DefaultHost
    $CurrentPassword = Existing-Value 'db_password'
    if ($WithProvisioning) {
        $Password = Read-SecretValue 'PostgreSQL password for Strata' $CurrentPassword 12 -PrintableOnly
    } else {
        $Password = Read-SecretValue 'PostgreSQL password for Strata' $CurrentPassword 1 -PrintableOnly
    }
    $SslMode = Read-Choice 'PostgreSQL SSL mode' @('disable', 'allow', 'prefer', 'require', 'verify-ca', 'verify-full') $DefaultSsl
    $Script:Plan['DbHost'] = $HostName
    $Script:Plan['DbPort'] = $Port
    $Script:Plan['DbUser'] = $User
    $Script:Plan['DbPassword'] = $Password
    $Script:Plan['DbSslMode'] = $SslMode
    Read-DatabaseSelection -DefaultName $DefaultName -DefaultMany $DefaultMany -DefaultList $DefaultListBool -DefaultFilter $DefaultFilter
}

# Reads whether to serve one named database or many with dbfilter.
function Read-DatabaseSelection {
    param([string]$DefaultName, [bool]$DefaultMany, [bool]$DefaultList, [string]$DefaultFilter = '')
    if ($DefaultFilter -eq '') { $DefaultFilter = '%d' }
    $Many = Read-YesNo 'Serve many databases with dbfilter instead of one db_name?' $DefaultMany
    if ($Many) {
        $Filter = Read-TextValue 'dbfilter (%d is database name from host)' $DefaultFilter '%d'
        if ($Filter -eq '' -or $Filter -match '[\r\n]' -or $Filter.Length -gt 256) {
            throw 'dbfilter must be one nonempty line of at most 256 characters.'
        }
        $Script:Plan['DbFilter'] = $Filter
        $Script:Plan['DbName'] = ''
        $Script:Plan['ListDb'] = Read-YesNo 'Keep the database manager (list_db)?' $DefaultList
    } else {
        $Name = Read-TextValue 'Database name (db_name)' $DefaultName
        Assert-AnsweredName $Name 'db_name' 'db_name'
        $Script:Plan['DbName'] = $Name
        $Script:Plan['DbFilter'] = ''
        $Script:Plan['ListDb'] = Read-YesNo 'Enable the database manager (list_db)?' $DefaultList
    }
}

# Reads PostgreSQL administrator credentials needed to make the role and database.
function Read-PostgresAdministrator {
    param([string]$HostName, [int]$Port)
    $AdminUser = Read-TextValue 'PostgreSQL administrator user' 'postgres'
    $AdminPassword = Read-NewSecret 'PostgreSQL administrator password (hidden)' 1 -PrintableOnly
    $Script:Plan['PgAdminUser'] = $AdminUser
    $Script:Plan['PgAdminPassword'] = $AdminPassword
}

# Asks the PostgreSQL questions for a first install or an update.
function Read-PostgresStep {
    $Install = Read-YesNo 'Install a new local PostgreSQL server (official EDB installer on Windows)?' $false
    $Script:Plan['PgInstall'] = $Install
    if ($Install) {
        $Url = Read-TextValue 'Official EDB PostgreSQL installer HTTPS URL (or full path to a downloaded official installer)' ''
        if ($Url -eq '') { throw 'An installer URL or local official installer path is needed.' }
        $AdminPassword = Read-NewSecret 'PostgreSQL superuser password (hidden, at least 12 characters)' 12 -PrintableOnly
        $Port = Read-WholeNumber 'PostgreSQL port' 5432 1 65535
        $Script:Plan['PgInstallerSource'] = $Url
        $Script:Plan['PgAdminUser'] = 'postgres'
        $Script:Plan['PgAdminPassword'] = $AdminPassword
        $Script:Plan['DbHost'] = 'localhost'
        $Script:Plan['DbPort'] = $Port
        $Script:Plan['DbUser'] = Read-TextValue 'PostgreSQL user for Strata' (Existing-Value 'db_user' 'strata')
        Assert-AnsweredName $Script:Plan['DbUser'] 'db_user' 'The Strata PostgreSQL user'
        $Script:Plan['DbPassword'] = Read-SecretValue 'PostgreSQL password for Strata' (Existing-Value 'db_password') 12 -PrintableOnly
        $LocalSsl = Get-DefaultSslMode 'localhost' (Existing-Value 'db_sslmode' '') (Existing-Value 'db_host' 'localhost')
        $Script:Plan['DbSslMode'] = Read-Choice 'PostgreSQL SSL mode' @('disable', 'allow', 'prefer', 'require', 'verify-ca', 'verify-full') $LocalSsl
        $DefaultName = Existing-Value 'db_name' 'strata'
        if ($DefaultName -eq '') { $DefaultName = 'strata' }
        Read-DatabaseSelection -DefaultName $DefaultName -DefaultMany ((Existing-Value 'dbfilter') -ne '') -DefaultList (Read-ExistingBool 'list_db' $true) -DefaultFilter (Existing-Value 'dbfilter' '%d')
        return
    }

    $DefaultHost = Existing-Value 'db_host' 'localhost'
    $DefaultPortText = Existing-Value 'db_port' '5432'
    $DefaultPort = 0
    if (-not ([int]::TryParse($DefaultPortText, [ref]$DefaultPort) -and $DefaultPort -ge 1 -and $DefaultPort -le 65535)) { $DefaultPort = 5432 }
    $HostName = Read-TextValue 'Existing PostgreSQL host' $DefaultHost
    $Port = Read-WholeNumber 'Existing PostgreSQL port' $DefaultPort 1 65535
    $Script:Plan['DbHost'] = $HostName
    $Script:Plan['DbPort'] = $Port
    Read-PostgresAdministrator $HostName $Port
    Read-DatabaseAnswers -WithProvisioning -UsePlanConnection
}

# Asks whether the servers share a Redis and, if so, its address, user, password and CA file.
function Read-RedisStep {
    Write-Host ''
    Write-Host 'Redis is optional. Several Strata servers of one installation can share one Redis for changes and shared counts.'
    Write-Host 'Redis has no official Windows build. Memurai is a separately installed commercial server;'
    Write-Host 'this installer does not download Memurai or any Redis binary. Install one from its vendor'
    Write-Host 'if wanted, or use an existing Redis or Memurai server.'
    $CurrentUrl = Existing-Value 'redis_url' ''
    $Share = Read-YesNo 'Do the servers share a Redis?' ($CurrentUrl -ne '')
    if (-not $Share) {
        $Script:Plan['RedisUrl'] = ''
        $Script:Plan['RedisUser'] = ''
        $Script:Plan['RedisPassword'] = ''
        $Script:Plan['RedisCaFile'] = ''
        return
    }
    $Url = Read-TextValue 'Redis address (redis:// only to this computer; rediss:// to another; database 0 to 15)' $CurrentUrl
    Assert-RedisUrl $Url
    $User = Read-TextValue 'Redis ACL user name (may be blank)' (Existing-Value 'redis_user' '') -AllowEmpty -Clearable
    $Password = Read-SecretValue 'Redis password (hidden)' (Existing-Value 'redis_password' '') 1 -AllowClear
    $CaFile = Read-TextValue 'Redis CA certificate PEM file (full path; blank uses the system CAs)' (Existing-Value 'redis_ca_file' '') -AllowEmpty -Clearable -AbsolutePath
    if ($CaFile -ne '' -and -not [IO.File]::Exists($CaFile)) { throw "Redis CA file not found: $CaFile" }
    $Script:Plan['RedisUrl'] = $Url
    $Script:Plan['RedisUser'] = $User
    $Script:Plan['RedisPassword'] = $Password
    $Script:Plan['RedisCaFile'] = $CaFile
}

# Asks how Strata is encrypted, and returns the settings for it.
function Read-HttpsAnswers {
    param([bool]$NonLocal)
    $CurrentTls = 'none'
    if ((Existing-Value 'acme_directory') -ne '') { $CurrentTls = 'acme' }
    elseif ((Existing-Value 'certificate') -ne '') { $CurrentTls = 'certificate' }
    elseif ((Existing-Value 'https') -match '^(?i:true|yes|on|1)$') { $CurrentTls = 'own' }
    $DefaultTls = $CurrentTls
    if ($NonLocal -and $DefaultTls -eq 'none') { $DefaultTls = 'own' }
    $TlsMode = Read-Choice 'HTTPS mode (none=plain HTTP on loopback, own=Strata certificate, certificate=provided pair, acme=ACME)' @('none', 'own', 'certificate', 'acme') $DefaultTls
    if ($NonLocal -and $TlsMode -eq 'none') {
        Write-Warning 'Strata encrypts non-loopback listeners even when https is false; choose own, certificate or acme.'
        $TlsMode = Read-Choice 'HTTPS mode' @('own', 'certificate', 'acme') 'own'
    }
    $Answers = @{ https = ConvertTo-ConfigBool ($TlsMode -ne 'none'); certificate = ''; certificate_key = ''; acme_directory = ''; acme_names = ''; acme_email = ''; acme_agree_terms = '' }
    if ($TlsMode -eq 'certificate') {
        $Answers.certificate = Read-TextValue 'Certificate PEM file (full path)' (Existing-Value 'certificate') -AbsolutePath
        $Answers.certificate_key = Read-TextValue 'Certificate private key PEM file (full path)' (Existing-Value 'certificate_key') -AbsolutePath
        if (-not [IO.File]::Exists($Answers.certificate)) { throw "Certificate file not found: $($Answers.certificate)" }
        if (-not [IO.File]::Exists($Answers.certificate_key)) { throw "Certificate key file not found: $($Answers.certificate_key)" }
        Assert-PrivateKeyNotShared $Answers.certificate_key 'The certificate private key'
    } elseif ($TlsMode -eq 'acme') {
        if ($Script:Plan['DbFilter'] -ne '') {
            throw 'ACME asks for one database; dbfilter cannot be combined with it.'
        }
        if (-not $NonLocal) {
            throw 'ACME needs a non-loopback http_interface so the certificate authority can reach the challenge port.'
        }
        $Answers.acme_directory = Read-TextValue 'ACME directory HTTPS URL' (Existing-Value 'acme_directory' 'https://acme-v02.api.letsencrypt.org/directory')
        if ($Answers.acme_directory -notmatch '^https://') { throw 'acme_directory must be an https:// URL.' }
        $Answers.acme_names = Read-TextValue 'ACME names, comma-separated' (Existing-Value 'acme_names')
        if ($Answers.acme_names -eq '') { throw 'acme_names is required for ACME.' }
        $Answers.acme_email = Read-TextValue 'ACME contact email (may be blank)' (Existing-Value 'acme_email') -AllowEmpty
        $Answers.acme_agree_terms = Read-TextValue 'ACME terms URL you have read and agree to' (Existing-Value 'acme_agree_terms')
        if ($Answers.acme_agree_terms -notmatch '^https://') { throw 'acme_agree_terms must be the https:// URL of terms you have read.' }
    }
    return $Answers
}

# Where the files people add lie: files_dir, or data_dir/filestore/<database> while that is blank.
function Get-FilesFolder {
    param([string]$DataDir, [string]$FilesDir, [string]$DbName)
    if ($FilesDir -ne '') { return $FilesDir }
    return (Join-Path $DataDir ('filestore\' + $DbName))
}

# Refuses to name another folder while the one named until now still holds something: the server would start without its files,
# or make new keys and no longer read what the old ones sealed.
function Assert-FolderNotLeft {
    param([string]$What, [string]$Before, [string]$Now)
    if ([IO.Path]::GetFullPath($Before).TrimEnd('\') -ieq [IO.Path]::GetFullPath($Now).TrimEnd('\')) { return }
    if (-not [IO.Directory]::Exists($Before) -or @([IO.Directory]::GetFileSystemEntries($Before)).Count -eq 0) { return }
    throw "$What is $Before until now and is not empty, and this installer moves no data. Keep that folder; or stop Strata, move what is in it to $Now yourself, and run this again."
}

# Asks for the data, files and secrets folders, each with the present one as its default, and returns them.
function Read-FolderAnswers {
    param([bool]$Many)
    $Before = @{ data_dir = (Existing-Value 'data_dir' (Join-Path $Script:StateRoot 'data')); files_dir = (Existing-Value 'files_dir'); secrets_dir = (Existing-Value 'secrets_dir' (Join-Path $Script:StateRoot 'secrets')) }
    $Now = @{ files_dir = '' }
    $Now.data_dir = Read-TextValue 'Data folder' $Before.data_dir -AbsolutePath
    if ($Many) {
        Write-Host 'files_dir is left blank because Strata forbids it with dbfilter.'
    } else {
        $Now.files_dir = Read-TextValue 'Files folder (blank, or - when one is shown: inside the data folder, in filestore)' $Before.files_dir -AbsolutePath -AllowEmpty -Clearable
    }
    $Now.secrets_dir = Read-TextValue 'Secrets key folder (secrets_dir)' $Before.secrets_dir -AbsolutePath
    foreach ($Key in 'data_dir', 'files_dir', 'secrets_dir') { Assert-SafeStateFolder $Now[$Key] $Key }
    Assert-DistinctStateFolders $Now.data_dir $Now.files_dir $Now.secrets_dir
    if ($Script:ExistingConfig) {
        Assert-FolderNotLeft 'The secrets folder (secrets_dir)' $Before.secrets_dir $Now.secrets_dir
        Assert-FolderNotLeft 'The data folder (data_dir)' $Before.data_dir $Now.data_dir
        $Same = [string](Existing-Value 'db_name') # a database of another name has files of its own
        Assert-FolderNotLeft 'The files folder (files_dir)' (Get-FilesFolder $Before.data_dir $Before.files_dir $Same) (Get-FilesFolder $Now.data_dir $Now.files_dir $Same)
    }
    return $Now
}

# Whether this run makes the PostgreSQL user the database manager brings backups back as: there is a manager, and the settings
# name no such user yet. One they name stays as it is.
function Test-RestoreUserDue {
    if ((Existing-Value 'db_restore_user') -ne '') { return $false }
    if ([string](Get-PlanDatabaseSettings)['Filter'] -eq '') { return $false }
    if ($Script:Plan.ContainsKey('ListDb')) { return [bool]$Script:Plan['ListDb'] }
    return (Read-ExistingBool 'list_db' $true)
}

# Asks for that user where it is missing. Step 1 has the administrator of PostgreSQL already; without it one is needed.
function Read-RestoreUserStep {
    $Script:Plan['MakeRestoreUser'] = $false
    if (-not (Test-RestoreUserDue)) { return }
    if (-not [bool]$Script:Plan['DoPostgres']) {
        Write-Host 'The database manager brings a backup back as a PostgreSQL user of its own, which the settings do not name yet.'
        if (-not (Read-YesNo 'Make that user now (needs the administrator of PostgreSQL)?' $true)) {
            Write-Warning 'Without db_restore_user the database manager brings no backup back.'
            return
        }
        $Settings = Get-PlanDatabaseSettings
        Assert-PlainDatabaseName ([string]$Settings['User']) 'The Strata PostgreSQL user'
        Assert-PsqlFound (Find-Psql)
        Read-PostgresAdministrator
    }
    $Script:Plan['MakeRestoreUser'] = $true
    $Script:ConfigDirty = $true
}

# Whether step 1 went from one database to many or back. The settings of the one do not fit the other: the server refuses a
# files folder or ACME together with dbfilter.
function Test-DatabaseCountChanged {
    if (-not $Script:ExistingConfig -or -not $Script:Plan.ContainsKey('DbFilter')) { return $false }
    return (((Existing-Value 'dbfilter') -ne '') -ne ([string]$Script:Plan['DbFilter'] -ne ''))
}

# Step 4: asks whether to go through the settings, or does so where the answers before need it. Returns whether it did.
function Read-ConfigurationChoice {
    param([bool]$Default)
    if (Test-MemoryUnlimited) {
        Write-Warning "limit_memory_mb is 0 in the settings: one request for very many records can take all of this computer's memory. Go through the settings (step 4) and leave it blank; Strata then sets the limit that suits this computer."
    }
    if (Test-DatabaseCountChanged) {
        Write-Host 'Step 1 changed between one database and many, so the settings have to be gone through.'
        $Review = $true
    } else {
        $Review = Read-YesNo 'Review or change configuration answers now?' $Default
    }
    if ($Review) {
        Read-ConfigurationStep
        $Script:ConfigDirty = $true
    } elseif ([bool]$Script:Plan['DoPostgres'] -or [bool]$Script:Plan['DoRedis']) {
        if (-not $Script:ExistingConfig) {
            throw 'A configuration is needed before these answers can be written. Rerun and choose to review configuration answers.'
        }
        $Script:ConfigDirty = $true
    }
    return $Review
}

# The settings of the PostgreSQL connection, as step 1 or Read-DatabaseAnswers left them in the plan.
function Get-ConnectionAnswers {
    return @{
        db_host = $Script:Plan['DbHost']; db_port = [string]$Script:Plan['DbPort'];
        db_user = $Script:Plan['DbUser']; db_password = $Script:Plan['DbPassword']; db_sslmode = $Script:Plan['DbSslMode'];
        db_name = $Script:Plan['DbName']; dbfilter = $Script:Plan['DbFilter'];
        list_db = (ConvertTo-ConfigBool $Script:Plan['ListDb'])
    }
}

# Asks where Strata listens.
function Read-ListeningAnswers {
    $Interface = Read-TextValue 'HTTP listen interface (127.0.0.1 only local; 0.0.0.0 all interfaces)' (Existing-Value 'http_interface' '127.0.0.1')
    if ($Interface -match '\s') { throw 'http_interface must not contain spaces.' }
    $Default = Read-ExistingInt 'http_port' 8700
    if ($Default -lt 1 -or $Default -gt 65535) { $Default = 8700 }
    return @{ http_interface = $Interface; http_port = [string](Read-WholeNumber 'HTTP port' $Default 1 65535) }
}

# Asks for the folders of the apps and of the web client, both inside the program folder.
function Read-ProgramFolderAnswers {
    $AddonsPath = Read-TextValue 'Mounted apps folder (addons_path)' (Existing-Value 'addons_path' (Join-Path $Script:ProgramDir 'apps')) -AbsolutePath
    Assert-AdminOnlyInsideProgram $AddonsPath 'addons_path'
    $OwnClient = Join-Path $Script:ProgramDir 'client'
    if ($Script:Plan.ContainsKey('ReleaseLayout')) { $OwnClient = Join-Path $Script:ProgramDir $Script:Plan['ReleaseLayout']['ClientRelative'] }
    $Default = Existing-Value 'client_dir' $OwnClient
    if ($Script:Plan.ContainsKey('DoStrata') -and $Script:Plan['DoStrata']) { $Default = $OwnClient }
    $ClientDir = Read-TextValue 'Built web client folder (client_dir)' $Default -AbsolutePath
    Assert-AdminOnlyInsideProgram $ClientDir 'client_dir'
    return @{ addons_path = $AddonsPath; client_dir = $ClientDir }
}

# Whether the settings have no limit on the memory of a request, which installers before 2026-12-23 wrote by themselves.
function Test-MemoryUnlimited {
    return ((Existing-Value 'limit_memory_mb') -match '^0+\z')
}

# Asks for the limits, and where errors and reports on the server's health go.
function Read-OperationAnswers {
    $Answers = @{ monitor_key = ''; monitor_name = '' }
    $Answers.limit_time_real = [string](Read-WholeNumber 'limit_time_real (seconds per request database statement; 0 = no limit)' (Read-ExistingInt 'limit_time_real' 120) 0 86400)
    $Answers.limit_memory_mb = [string](Read-WholeNumber 'limit_memory_mb (blank or - = what suits this computer; 0 = no limit, which is not safe)' $(if (Test-MemoryUnlimited) { '' } else { Existing-Value 'limit_memory_mb' }) 0 1048576 -AllowBlank)
    $Answers.max_cron_threads = [string](Read-WholeNumber 'max_cron_threads (0 = none)' (Read-ExistingInt 'max_cron_threads' 2) 0 64)
    $Answers.sentry_dsn = Read-SecretValue 'Sentry DSN (hidden; optional)' (Existing-Value 'sentry_dsn') 0 -AllowClear
    $Answers.monitor_url = Read-TextValue 'Monitor hub URL (blank disables)' (Existing-Value 'monitor_url') -AllowEmpty -Clearable
    if ($Answers.monitor_url -eq '') { return $Answers }
    if ($Answers.monitor_url -match '\s') { throw 'monitor_url must not contain spaces.' }
    $Answers.monitor_key = Read-SecretValue 'Monitor hub report key (hidden)' (Existing-Value 'monitor_key') 32
    if ($Answers.monitor_key -notmatch '^[\x21-\x7E]{32,512}$') { throw 'monitor_key must be 32 to 512 printable ASCII characters without spaces.' }
    $Answers.monitor_name = Read-TextValue 'Monitor server name (optional)' (Existing-Value 'monitor_name') -AllowEmpty
    if ($Answers.monitor_name -ne '' -and $Answers.monitor_name -notmatch '^[A-Za-z0-9._-]{1,64}$') { throw 'monitor_name must be 1 to 64 letters, digits, dots, underscores or hyphens.' }
    return $Answers
}

# The settings of the shared Redis: what step 2 answered, or what is there.
function Get-RedisAnswers {
    $Answers = @{}
    foreach ($Pair in @(@('redis_url', 'RedisUrl'), @('redis_user', 'RedisUser'), @('redis_password', 'RedisPassword'), @('redis_ca_file', 'RedisCaFile'))) {
        $Answers[$Pair[0]] = $(if ($Script:Plan.ContainsKey('RedisUrl')) { [string]$Script:Plan[$Pair[1]] } else { Existing-Value $Pair[0] '' })
    }
    return $Answers
}

# Asks for the master password of the database manager, unless one is there and stays.
function Read-MasterPasswordAnswer {
    $Script:ChangeAdmin = $true
    if ($Script:ExistingAdminHash -ne '') { $Script:ChangeAdmin = Read-YesNo 'Change the master password (admin_passwd)?' $false }
    if ($Script:ChangeAdmin) {
        $Script:NewAdminPassword = Read-NewSecret 'New master password for the database manager (hidden, at least 12 characters)' 12 -PrintableOnly
    }
}

# Asks the remaining configuration answers and builds the values for strata.conf.
function Read-ConfigurationStep {
    if (-not $Script:Plan.ContainsKey('DbHost')) {
        Read-DatabaseAnswers
        if (-not $Script:ExistingConfig) {
            Write-Warning 'No PostgreSQL role or database will be created by this run because step 1 was skipped.'
        }
    }
    $Listening = Read-ListeningAnswers
    $Settings = @{}
    foreach ($Answers in @(
        (Get-ConnectionAnswers), (Get-RedisAnswers), $Listening,
        (Read-HttpsAnswers (-not (Test-LoopbackAddress $Listening.http_interface))),
        (Read-FolderAnswers ([string]$Script:Plan['DbFilter'] -ne '')),
        (Read-ProgramFolderAnswers), (Read-OperationAnswers))) {
        foreach ($Key in $Answers.Keys) { $Settings[$Key] = $Answers[$Key] }
    }
    $Script:Plan['Cfg'] = $Settings
    Read-MasterPasswordAnswer
}

# Reads an existing bounded integer or returns the fallback.
function Read-ExistingInt {
    param([string]$Name, [int]$Fallback)
    $Text = Existing-Value $Name ''
    $Value = 0
    if ([int]::TryParse($Text, [ref]$Value)) { return $Value }
    return $Fallback
}

# Maps generic Windows file rights to the specific rights they stand for.
function ConvertTo-SpecificFileRights {
    param([int]$Rights)
    if (($Rights -band 0x10000000) -ne 0) { $Rights = $Rights -bor 0x001F01FF }
    if (($Rights -band 0x40000000) -ne 0) { $Rights = $Rights -bor 0x00120116 }
    if (($Rights -band 0x80000000) -ne 0) { $Rights = $Rights -bor 0x00120089 }
    if (($Rights -band 0x20000000) -ne 0) { $Rights = $Rights -bor 0x001200A0 }
    return $Rights
}

# Returns the security identifier of an access rule's principal, or an empty string when it cannot be resolved.
function Get-AccessRuleSid {
    param($Rule)
    try { return $Rule.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value } catch { return '' }
}

# Refuses a certificate private key that grants access to any account other than Administrators, SYSTEM, TrustedInstaller or the service.
function Assert-PrivateKeyNotShared {
    param([string]$Path, [string]$What)
    $Allowed = @($Script:AdministratorsSid, $Script:SystemSid, $Script:TrustedInstallerSid)
    $ServiceSid = Get-LocalAccountSid $Script:ServiceAccountName
    if ($ServiceSid -ne '') { $Allowed += $ServiceSid }
    foreach ($Rule in @((Get-Acl -LiteralPath $Path).Access)) {
        if ($Rule.AccessControlType -ne [Security.AccessControl.AccessControlType]::Allow) { continue }
        $Rights = ConvertTo-SpecificFileRights ([int]$Rule.FileSystemRights)
        if (($Rights -band 0x000FFFFF) -eq 0) { continue }
        $RuleSid = Get-AccessRuleSid $Rule
        if ($RuleSid -notin $Allowed) {
            throw ("{0} grants access to {1}; restrict it to Administrators, SYSTEM and {2} before using it: {3}" -f $What, $Rule.IdentityReference.Value, $Script:ServiceAccountName, $Path)
        }
    }
}

# review: adds an explicit read right for the service account on a provided key or CA file when its current access lists do not already let it read; broad private-key access is refused, never removed.
function Grant-ServiceFileReadAccess {
    param([string]$Path, [string]$What)
    if ($Script:ServiceAccountSid -eq '') { throw "The service account is needed to check read access to $Path." }
    Assert-NoReparseInPath ([IO.Path]::GetFullPath($Path)) $What
    $Acl = Get-Acl -LiteralPath $Path
    $ServiceSids = @($Script:ServiceAccountSid, $Script:UsersSid, 'S-1-1-0', 'S-1-5-11', 'S-1-5-3', 'S-1-2-0')
    $Allowed = $false
    foreach ($Rule in @($Acl.Access)) {
        $RuleSid = Get-AccessRuleSid $Rule
        if ($RuleSid -notin $ServiceSids) { continue }
        $Rights = ConvertTo-SpecificFileRights ([int]$Rule.FileSystemRights)
        if (($Rights -band 0x00020089) -eq 0) { continue }
        if ($Rule.AccessControlType -eq [Security.AccessControl.AccessControlType]::Deny) {
            throw ("{0} denies read access to {1}; remove that rule before using it: {2}" -f $What, $Script:ServiceAccountName, $Path)
        }
        $Allowed = $true
    }
    if ($Allowed) { return }
    $Service = New-Object System.Security.Principal.SecurityIdentifier($Script:ServiceAccountSid)
    $Rule = New-Object System.Security.AccessControl.FileSystemAccessRule($Service, [System.Security.AccessControl.FileSystemRights]::Read, [System.Security.AccessControl.AccessControlType]::Allow)
    $Acl.AddAccessRule($Rule)
    Set-ItemSecurity -Path $Path -Security $Acl -Parts 4
    Add-Change ("Allowed {0} to read {1}" -f $Script:ServiceAccountName, $Path)
}

# Checks the private key is not shared, and that the service account can read the certificate, its key and the Redis CA file.
function Protect-CertificateFiles {
    param([hashtable]$Configuration)
    $Named = [ordered]@{ certificate = 'The certificate'; certificate_key = 'The certificate private key'; redis_ca_file = 'The Redis CA file' }
    foreach ($Key in $Named.Keys) {
        $Path = [string]$Configuration[$Key]
        if ($Path -eq '') { continue }
        if (Test-PathInside $Path $Script:StateRoot) {
            throw "Keep certificates, their keys and CA files outside $($Script:StateRoot), whose folders the service writes: $Path"
        }
        if ($Key -eq 'certificate_key') { Assert-PrivateKeyNotShared $Path $Named[$Key] }
        if ($Script:ServiceAccountSid -ne '') { Grant-ServiceFileReadAccess $Path $Named[$Key] }
    }
}

# Confirms the interactive plan before any machine change.
function Show-ConfirmedPlan {
    Write-Host ''
    Write-Host 'The installer is ready to apply the answers above.'
    Write-Host 'It will stop the Strata task during an update and may install the packages you approved.'
    if (-not (Read-YesNo 'Apply these changes now?' $false)) {
        Write-Host 'Cancelled. No changes were made.'
        exit 0
    }
}

# Returns the pinned SHA-256 of an official EDB installer file name, and refuses a version with known holes.
function Get-PinnedInstallerHash {
    param([string]$FileName)
    foreach ($Name in $Script:PostgresInstallerHashes.Keys) {
        if ([string]$Name -ieq $FileName) {
            if ($Name -notmatch '^postgresql-([0-9]+\.[0-9]+)-[0-9]+-windows-x64\.exe\z') { throw "The PostgreSQL installer name $Name at the top of this script holds no version." }
            $Problem = Get-PostgresVersionProblem $Matches[1]
            if ($Problem -ne '') { throw $Problem }
            $Hash = ([string]$Script:PostgresInstallerHashes[$Name]).Trim().ToLowerInvariant()
            if ($Hash -match '^[0-9a-f]{64}$') { return $Hash }
            throw "The SHA-256 pinned for $Name at the top of this script is not filled in (64 hexadecimal digits are needed); refusing to use an unpinned PostgreSQL installer."
        }
    }
    throw "No SHA-256 is pinned for PostgreSQL installer file '$FileName' at the top of this script; refusing to download or run it."
}

# What is wrong with a PostgreSQL version, given as 17.12 or as the server's number 170012; empty when it is recent enough.
# A series newer than the ones known here passes, one older than all of them does not.
function Get-PostgresVersionProblem {
    param([string]$Version)
    if ($Version -match '^([0-9]{2})([0-9]{4})\z' -or $Version -match '^([0-9]{1,2})\.([0-9]{1,4})(\.[0-9]+)?\z') {
        $Series = [int]$Matches[1]
        $Release = [int]$Matches[2]
    } else {
        return "PostgreSQL's version '$Version' cannot be read."
    }
    if ($Script:PostgresLeastReleases.ContainsKey($Series)) {
        $Least = $Script:PostgresLeastReleases[$Series]
        if ($Release -ge $Least) { return '' }
        return "PostgreSQL $Series.$Release has known security holes; the least to use is $Series.$Least."
    }
    if ($Series -gt ($Script:PostgresLeastReleases.Keys | Measure-Object -Maximum).Maximum) { return '' }
    return "PostgreSQL $Series gets no security fixes any more."
}

# Refuses an installer URL that is not HTTPS, carries user information, or is outside the official EDB and PostgreSQL hosts.
function Assert-AllowedInstallerUri {
    param([Uri]$Uri)
    if ($Uri.Scheme -ne 'https') { throw 'The official installer URL must use HTTPS.' }
    if ($Uri.UserInfo -ne '') { throw 'The installer URL must not contain a user name or password.' }
    $HostName = $Uri.Host.ToLowerInvariant()
    # review: downloads are restricted to official EDB/PostgreSQL domains over HTTPS, to a pinned hash and exact signer.
    if (-not ($HostName -eq 'enterprisedb.com' -or $HostName.EndsWith('.enterprisedb.com') -or $HostName -eq 'postgresql.org' -or $HostName.EndsWith('.postgresql.org'))) {
        throw 'Only official enterprisedb.com or postgresql.org HTTPS installer URLs are accepted.'
    }
}

# Downloads an installer into a file, following at most five manually checked HTTPS redirects on official hosts.
function Save-InstallerDownload {
    param([Uri]$Uri, [string]$Path)
    $Current = $Uri
    for ($Redirects = 0; ; ) {
        $Request = [Net.HttpWebRequest]::Create($Current)
        $Request.AllowAutoRedirect = $false
        $Request.Method = 'GET'
        $Request.Timeout = 60000
        $Request.ReadWriteTimeout = 60000
        $Response = $null
        try {
            try {
                $Response = [Net.HttpWebResponse]$Request.GetResponse()
            } catch [Net.WebException] {
                if ($null -eq $_.Exception.Response) { throw }
                $Response = [Net.HttpWebResponse]$_.Exception.Response
            }
            $Code = [int]$Response.StatusCode
            if ($Code -in @(301, 302, 303, 307, 308)) {
                $Location = ([string]$Response.Headers['Location']).Trim()
                if ($Location -eq '') { throw 'The PostgreSQL installer redirect had no Location header.' }
                if ($Redirects -ge 5) { throw 'The PostgreSQL installer URL redirected more than 5 times; refusing to follow.' }
                $Next = $null
                if (-not [Uri]::TryCreate($Current, $Location, [ref]$Next)) {
                    throw 'The PostgreSQL installer redirect had an invalid Location header.'
                }
                Assert-AllowedInstallerUri $Next
                $Current = $Next
                $Redirects++
                continue
            }
            if ($Code -ne 200) { throw ("The PostgreSQL installer download returned HTTP {0}." -f $Code) }
            $ResponseStream = $Response.GetResponseStream()
            $FileStream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            try { $ResponseStream.CopyTo($FileStream) } finally { $FileStream.Dispose(); $ResponseStream.Dispose() }
            return
        } finally {
            if ($null -ne $Response) { $Response.Close() }
        }
    }
}

# Makes a fresh folder under ProgramData that only administrators and SYSTEM may change, from its first moment.
function New-AdministratorsOnlyFolder {
    param([string]$Prefix)
    $Path = Join-Path $env:ProgramData ($Prefix + '-' + [Guid]::NewGuid().ToString('N'))
    New-ProtectedDirectory -Path $Path -Level 'read'
    return $Path
}

# Finds the Windows service that runs the newly installed PostgreSQL data directory.
function Get-PostgresWindowsService {
    param([string]$DataDirectory)
    $Target = [IO.Path]::GetFullPath($DataDirectory.Replace('/', '\')).TrimEnd('\').ToLowerInvariant()
    $Services = @(Get-CimInstance -ClassName Win32_Service -ErrorAction Stop | Where-Object {
        $_.PathName -and ([string]$_.PathName).Replace('/', '\').ToLowerInvariant().Contains($Target)
    })
    if ($Services.Count -ne 1) {
        throw "Could not identify the PostgreSQL Windows service for data directory $DataDirectory; set listen_addresses = 'localhost' in its configuration, restart it and rerun."
    }
    if ($Services[0].Name -notmatch '^(?i:postgresql)') {
        throw "The service $($Services[0].Name) using $DataDirectory is not a PostgreSQL service; set listen_addresses = 'localhost' manually and rerun."
    }
    return $Services[0]
}

# Restarts a PostgreSQL service and waits for it to run again.
function Restart-PostgresWindowsService {
    param([string]$ServiceName)
    Restart-Service -Name $ServiceName -Force -ErrorAction Stop
    $Running = $false
    for ($Attempt = 0; $Attempt -lt 60; $Attempt++) {
        Start-Sleep -Milliseconds 500
        $Current = Get-Service -Name $ServiceName -ErrorAction Stop
        if ($Current.Status -eq 'Running') { $Running = $true; break }
    }
    if (-not $Running) { throw "PostgreSQL service $ServiceName did not return to Running after changing listen_addresses." }
}

# Whether a pg_hba.conf address field is loopback only.
function Test-LoopbackHbaAddress {
    param([string]$Address)
    $Value = $Address.Trim()
    if ($Value -match '^(?i:127\.0\.0\.1)(/32)?$' -or $Value -match '^(?i:127\.0\.0\.0)/8$' -or $Value -match '^(?i:::1)(/128)?$') { return $true }
    return $false
}

# Refuses a pg_hba.conf that allows anything other than loopback connections.
function Assert-PostgresLoopbackHba {
    param([string]$Path)
    if (-not [IO.File]::Exists($Path)) { throw "PostgreSQL's pg_hba.conf was not found at $Path." }
    $Number = 0
    foreach ($Line in [IO.File]::ReadAllLines($Path)) {
        $Number++
        $Trimmed = $Line.Trim()
        if ($Trimmed -eq '' -or $Trimmed.StartsWith('#')) { continue }
        $Tokens = @($Trimmed -split '\s+')
        $Type = $Tokens[0].ToLowerInvariant()
        if ($Type -in @('include', 'include_dir', 'include_if_exists')) {
            throw "pg_hba.conf line ${Number} includes another file; refusing until $Path contains only loopback rules."
        }
        if ($Type -eq 'local') { continue }
        if ($Type -notin @('host', 'hostssl', 'hostnossl', 'hostgssenc', 'hostnogssenc') -or $Tokens.Count -lt 5) {
            throw "pg_hba.conf line ${Number} is not a recognized local or host rule: $Trimmed"
        }
        foreach ($Part in @($Tokens[3] -split ',')) {
            if (-not (Test-LoopbackHbaAddress $Part)) {
                throw "pg_hba.conf line ${Number} allows non-loopback access ($($Tokens[3])); refusing until $Path holds only loopback rules."
            }
        }
    }
}

# Whether a firewall rule's list of ports holds this one, alone or in a range such as 8000-9000.
function Test-FirewallPort {
    param([string]$Ports, [int]$Port)
    foreach ($Part in @($Ports -split '[, ]+')) {
        if ($Part -eq [string]$Port) { return $true }
        if ($Part -match '^([0-9]{1,5})-([0-9]{1,5})$' -and [int]$Matches[1] -le $Port -and $Port -le [int]$Matches[2]) { return $true }
    }
    return $false
}

# Refuses an answer to -AllowFirewallFrom that is no address, no network and neither LocalSubnet nor Any; returns the list.
function Get-FirewallSources {
    param([string[]]$Given)
    $Sources = New-Object 'System.Collections.Generic.List[string]'
    foreach ($Source in @($Given | ForEach-Object { [string]$_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })) {
        $Address = $null
        $Parts = @($Source -split '/')
        $Bits = 0
        $Good = ($Source -in @('LocalSubnet', 'Any'))
        if (-not $Good -and $Parts.Count -le 2 -and $Parts[0] -match '^([0-9]+\.[0-9]+\.[0-9]+\.[0-9]+|[0-9A-Fa-f:.]*:[0-9A-Fa-f:.]*)$' -and [Net.IPAddress]::TryParse($Parts[0], [ref]$Address)) {
            $Most = 8 * $Address.GetAddressBytes().Length
            $Good = ($Parts.Count -eq 1 -or ($Parts[1] -match '^[0-9]{1,3}$' -and [int]::TryParse($Parts[1], [ref]$Bits) -and $Bits -le $Most))
        }
        if (-not $Good) { throw "-AllowFirewallFrom takes LocalSubnet, Any, an address or a network such as 10.0.0.0/8, not '$Source'." }
        $Sources.Add($Source)
    }
    return $Sources.ToArray()
}

# The ports Strata answers other computers on, each with what it is for.
function Get-ListeningPorts {
    $Settings = Get-SettingsAfterRun
    $Read = { param($Name, $Fallback) if ($Settings.ContainsKey($Name) -and [string]$Settings[$Name] -ne '') { [string]$Settings[$Name] } else { $Fallback } }
    $Ports = @([int](& $Read 'http_port' '8700'))
    if ((& $Read 'acme_directory' '') -ne '') { $Ports += [int](& $Read 'acme_http_port' '80') }
    return @{ Interface = (& $Read 'http_interface' '127.0.0.1'); Ports = $Ports }
}

# Makes or updates the one inbound rule of this installer, and only when -AllowFirewallFrom asked for it.
function Set-StrataFirewallRule {
    $Listening = Get-ListeningPorts
    if (Test-LoopbackAddress $Listening.Interface) {
        Write-Warning 'Strata answers only this computer (http_interface), so no firewall rule was made.'
        return
    }
    $Rule = @{
        Name = $Script:FirewallRuleName; Direction = 'Inbound'; Action = 'Allow'; Protocol = 'TCP'
        Program = (Join-Path $Script:ProgramDir 'strata.exe'); LocalPort = $Listening.Ports; RemoteAddress = $Script:FirewallSources
    }
    if (Get-NetFirewallRule -Name $Script:FirewallRuleName -ErrorAction SilentlyContinue) {
        Set-NetFirewallRule @Rule -ErrorAction Stop
    } else {
        New-NetFirewallRule @Rule -DisplayName 'Strata Server' -ErrorAction Stop | Out-Null
    }
    Add-Change ("Windows Firewall lets {0} reach Strata on port {1} (rule '{2}')" -f ($Script:FirewallSources -join ', '), ($Listening.Ports -join ', '), $Script:FirewallRuleName)
}

# Says plainly which port can be reached from where. Changes nothing.
function Show-NetworkReach {
    $Listening = Get-ListeningPorts
    $Ports = $Listening.Ports -join ' and '
    Write-Host ''
    if (Test-LoopbackAddress $Listening.Interface) {
        Write-Host ("Reachable from: this computer only. Strata answers on {0}, port {1}." -f $Listening.Interface, $Ports)
        return
    }
    Write-Host ("Strata answers other computers on {0}, port {1}. Windows Firewall:" -f $Listening.Interface, $Ports)
    try {
        $Profiles = @(Get-NetFirewallProfile -PolicyStore ActiveStore -ErrorAction Stop)
        $Rules = @(Find-FirewallAllowRules -Folder $Script:ProgramDir -Ports $Listening.Ports)
    } catch {
        Write-Warning ("Windows Firewall could not be read: take port {0} as reachable from every computer that reaches this one, until you have checked." -f $Ports)
        return
    }
    foreach ($Network in $Profiles) {
        if ([string]$Network.Enabled -ne 'True') { $State = 'the firewall is OFF: every computer reaches Strata' }
        elseif ([string]$Network.DefaultInboundAction -eq 'Allow') { $State = 'everything is let in unless a rule forbids it: every computer reaches Strata' }
        elseif ($Rules.Count -eq 0) { $State = 'no rule lets anyone in: other computers are refused' }
        else { $State = 'only whom the rules below let in' }
        Write-Host ("  {0} networks: {1}" -f $Network.Name, $State)
    }
    foreach ($Found in $Rules) { Write-Host ("  rule '{0}' lets in: {1}" -f $Found.Name, $Found.From) }
    Write-Host '  (Rules for every program and every port at once, and firewalls outside this computer, are not looked at.)'
    if ($Script:FirewallSources.Count -eq 0) {
        Write-Host 'This installer changed no firewall rule. To let others in, run it again with -AllowFirewallFrom LocalSubnet (or an address or network).'
    }
}

# Finds enabled inbound allow rules for a program below $Folder or for one of the ports. Throws when they cannot be read.
function Find-FirewallAllowRules {
    param([string]$Folder, [int[]]$Ports)
    foreach ($Rule in @(Get-NetFirewallRule -PolicyStore ActiveStore -Direction Inbound -Action Allow -Enabled True -ErrorAction Stop)) {
        $Program = ''
        $LocalPort = ''
        $From = 'unknown'
        try { $Program = [string](Get-NetFirewallApplicationFilter -AssociatedNetFirewallRule $Rule -ErrorAction Stop).Program } catch { }
        try { $LocalPort = [string](Get-NetFirewallPortFilter -AssociatedNetFirewallRule $Rule -ErrorAction Stop).LocalPort } catch { }
        $OfProgram = $Program.StartsWith($Folder.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)
        $OfPort = (@($Ports | Where-Object { Test-FirewallPort $LocalPort $_ }).Count -ne 0)
        if (-not ($OfProgram -or $OfPort)) { continue }
        try { $From = [string](Get-NetFirewallAddressFilter -AssociatedNetFirewallRule $Rule -ErrorAction Stop).RemoteAddress } catch { }
        @{ Name = [string]$Rule.DisplayName; Program = $Program; LocalPort = $LocalPort; From = $From }
    }
}

# Reports enabled inbound firewall rules that match PostgreSQL or its port.
function Report-PostgresFirewallRules {
    param([string]$DataDirectory, [int]$Port)
    try {
        $Rules = @(Find-FirewallAllowRules -Folder (Split-Path -Parent $DataDirectory) -Ports @($Port))
    } catch {
        Write-Warning 'Could not inspect Windows Firewall rules for PostgreSQL; review them manually.'
        return
    }
    foreach ($Rule in $Rules) {
        Write-Warning ("Windows Firewall has an enabled inbound allow rule '{0}' matching PostgreSQL (program '{1}', local port '{2}'). Review or disable it if remote connections are not intended." -f $Rule.Name, $Rule.Program, $Rule.LocalPort)
    }
}

# Makes the statement for a new, empty database, as Strata's database manager does (MakeDatabase in
# src/storage/PostgresDatabases.cpp): from PostgreSQL 17 with Unicode's own capitals and small letters, because one set up
# without a language knows only A to Z and a search for one word in capitals misses it in small letters there (ROADMAP 384).
function Get-NewDatabaseSql {
    param([string]$QuotedName, [string]$QuotedOwner, [string]$Version)
    $Number = 0
    $Language = ''
    if ([int]::TryParse($Version, [ref]$Number) -and $Number -ge 170000) { $Language = " LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8'" }
    return "CREATE DATABASE $QuotedName OWNER $QuotedOwner ENCODING 'UTF8' TEMPLATE template0$Language;"
}

# Looks at the installer an operator named, before anything is fetched: the official address or the file, and the hash its name
# is pinned to.
function Get-InstallerSource {
    param([string]$Source)
    $Found = @{ Uri = $null; File = '' }
    if ($Source -match '^https://') {
        $Uri = $null
        if (-not [Uri]::TryCreate($Source, [UriKind]::Absolute, [ref]$Uri)) { throw 'Invalid installer URL.' }
        Assert-AllowedInstallerUri $Uri
        $Found.Uri = $Uri
        $Found.Name = [IO.Path]::GetFileName($Uri.AbsolutePath)
    } else {
        $Found.File = [IO.Path]::GetFullPath($Source)
        if (-not [IO.File]::Exists($Found.File)) { throw "Local PostgreSQL installer not found: $($Found.File)" }
        if (Test-ReparsePoint $Found.File) { throw "The local PostgreSQL installer cannot be a reparse point: $($Found.File)" }
        $Found.Name = [IO.Path]::GetFileName($Found.File)
    }
    if ($Found.Name -notmatch '(?i)\.exe$') { throw 'The PostgreSQL installer must be an .exe file.' }
    $Found.Hash = Get-PinnedInstallerHash $Found.Name
    return $Found
}

# Downloads or copies the installer into a folder only administrators can change, and returns its path there.
function Save-PostgresInstaller {
    param([hashtable]$Source, [string]$Folder)
    $Installer = Join-Path $Folder $Source.Name
    if ($null -eq $Source.Uri) {
        $From = [IO.File]::Open($Source.File, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
        try {
            $To = [IO.File]::Open($Installer, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            try { $From.CopyTo($To) } finally { $To.Dispose() }
        } finally {
            $From.Dispose()
        }
        Add-Change 'Copied the local PostgreSQL installer into an Administrators-only folder'
        return $Installer
    }
    # Add TLS 1.2 only for this download, then put the process setting back.
    $PreviousProtocol = [Net.ServicePointManager]::SecurityProtocol
    try {
        [Net.ServicePointManager]::SecurityProtocol = $PreviousProtocol -bor [Net.SecurityProtocolType]::Tls12
        Save-InstallerDownload -Uri $Source.Uri -Path $Installer
    } finally {
        [Net.ServicePointManager]::SecurityProtocol = $PreviousProtocol
    }
    Add-Change ("Downloaded PostgreSQL installer from {0} (HTTPS, at most 5 checked redirects) into an Administrators-only folder" -f $Source.Uri.Host)
    return $Installer
}

# Refuses an installer that has another hash than the pinned one, or that EnterpriseDB did not sign. Returns it held open for
# reading, so that nothing can change it until it has run.
function Open-VerifiedInstaller {
    param([string]$Installer, [string]$Hash)
    if (-not [IO.File]::Exists($Installer)) { throw "The PostgreSQL installer file is missing: $Installer" }
    $Stream = [IO.File]::Open($Installer, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $ActualHash = Get-StreamSha256 $Stream
        if ($ActualHash -cne $Hash) {
            throw ("The PostgreSQL installer's SHA-256 is {0}, not the pinned {1}; refusing to run it." -f $ActualHash, $Hash)
        }
        $Signature = Get-AuthenticodeSignature -LiteralPath $Installer
        if ($Signature.Status -ne 'Valid') {
            throw ("The PostgreSQL installer's Authenticode signature is not valid ({0})." -f $Signature.Status)
        }
        if (-not $Signature.SignerCertificate) { throw 'The PostgreSQL installer has no signer certificate.' }
        if ($Signature.SignerCertificate.Subject -cne $Script:PostgresSignerSubject) {
            throw ("The PostgreSQL installer's signer is '{0}', not the exact expected '{1}'." -f $Signature.SignerCertificate.Subject, $Script:PostgresSignerSubject)
        }
    } catch {
        $Stream.Dispose()
        throw
    }
    return $Stream
}

# Runs EDB's installer without questions. The password it gets on its command line is a throwaway one.
function Start-PostgresInstaller {
    param([string]$Installer, [int]$Port, [string]$ThrowawayPassword)
    $ArgLine = Join-Arguments @(
        '--mode', 'unattended',
        '--unattendedmodeui', 'none',
        '--enable-components', 'server,commandlinetools',
        '--disable-components', 'pgAdmin,stackbuilder',
        '--create_shortcuts', '0',
        '--serverport', [string]$Port,
        '--superaccount', 'postgres',
        '--superpassword', $ThrowawayPassword
    )
    $Process = Start-Process -FilePath $Installer -ArgumentList $ArgLine -WorkingDirectory (Split-Path -Parent $Installer) -Wait -PassThru
    if ($Process.ExitCode -ne 0) { throw ("The official PostgreSQL installer exited with code {0}. Remove what it left in Settings, Apps, and its data folder, before you run this again." -f $Process.ExitCode) }
    Add-Change ("Installed PostgreSQL from the EDB installer (port {0}); the installer registered its own Windows service" -f $Port)
}

# Fetches, checks and runs EDB's installer. Returns the throwaway password its server has now.
function Install-Postgres {
    param([string]$Source, [int]$Port)
    $Found = Get-InstallerSource $Source
    $Folder = New-AdministratorsOnlyFolder 'Strata-download'
    $Stream = $null
    try {
        $Installer = Save-PostgresInstaller $Found $Folder
        $Stream = Open-VerifiedInstaller $Installer $Found.Hash
        $ThrowawayPassword = New-RandomPassword
        Start-PostgresInstaller $Installer $Port $ThrowawayPassword
        return $ThrowawayPassword
    } finally {
        if ($null -ne $Stream) { $Stream.Dispose() }
        Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# Asks PostgreSQL something over one connection (what Invoke-Psql takes but Database and Sql) and returns the answer. When
# PostgreSQL refuses, the run stops with these words and its reason, in which no password stands.
function Invoke-ServerSql {
    param([hashtable]$Server, [string]$Sql, [string]$Failure, [string]$Database = 'postgres')
    $Said = Invoke-Psql @Server -Database $Database -Sql $Sql
    if ($Said.ExitCode -ne 0) { throw ("{0}: {1}" -f $Failure, (Hide-Secret $Said.Err ([string]$Script:Plan['DbPassword'])).Trim()) }
    return [string]$Said.Out
}

# The first line of an answer that holds something, or an empty text: never $null, which is not equal to one.
function Get-FirstLine {
    param([string]$Text)
    foreach ($Line in $Text -split "\r?\n") { if ($Line.Trim() -ne '') { return $Line.Trim() } }
    return ''
}

# Waits up to half a minute until PostgreSQL takes connections.
function Wait-PostgresAnswer {
    param([hashtable]$Server, [string]$Failure)
    for ($Attempt = 0; $Attempt -lt 30; $Attempt++) {
        if ((Invoke-Psql @Server -Database 'postgres' -Sql 'SELECT 1;').ExitCode -eq 0) { return }
        Start-Sleep -Seconds 1
    }
    throw $Failure
}

# Refuses to go on without psql.
function Assert-PsqlFound {
    param([string]$Psql)
    if ($Psql -eq '') { throw 'psql.exe was not found in an Administrators-only folder. Install PostgreSQL client tools and rerun.' }
}

# Gives the PostgreSQL just installed the administrator's real password, as a verifier. This comes before everything else that
# is done with it: when a later step fails, the next run is asked for this password, and nobody knows the throwaway one.
function Set-NewPostgresPassword {
    param([hashtable]$Server, [string]$RealPassword)
    try {
        Assert-PsqlFound $Server.Psql
        Wait-PostgresAnswer $Server 'The newly installed PostgreSQL server did not accept the superuser connection.'
        $Verifier = Get-ScramSha256Verifier -Password $RealPassword
        [void](Invoke-ServerSql $Server ('ALTER ROLE postgres PASSWORD ' + (ConvertTo-SqlLiteral $Verifier) + ';') 'Could not set the PostgreSQL superuser password')
    } catch {
        throw ("{0} PostgreSQL is installed, but with an administrator's password nobody knows: remove it in Settings, Apps, and its data folder, before you run this again." -f $_.Exception.Message)
    }
    $Server.Password = $RealPassword
    Add-Change "Gave the new PostgreSQL server the administrator's password you typed: a later run with this server asks for it"
}

# Closes the PostgreSQL just installed to other computers.
function Protect-NewPostgres {
    param([hashtable]$Server)
    $DataDirectory = Get-FirstLine (Invoke-ServerSql $Server 'SHOW data_directory;' "Could not find PostgreSQL's data directory")
    $DataDirectory = [IO.Path]::GetFullPath($DataDirectory.Replace('/', '\'))
    [void](Invoke-ServerSql $Server "ALTER SYSTEM SET listen_addresses = 'localhost';" 'Could not restrict PostgreSQL to localhost')
    Restart-PostgresWindowsService ([string](Get-PostgresWindowsService $DataDirectory).Name)
    Wait-PostgresAnswer $Server 'The new PostgreSQL server did not restart after listen_addresses was set to localhost.'
    Assert-PostgresLoopbackHba (Join-Path $DataDirectory 'pg_hba.conf')
    Report-PostgresFirewallRules $DataDirectory $Server.Port
    Add-Change 'Restricted the new PostgreSQL server to localhost and checked pg_hba.conf for loopback-only rules'
}

# Makes Strata's role.
function New-DatabaseRole {
    param([hashtable]$Server, [string]$User, [string]$Password, [bool]$NeedCreateDb)
    # review: this is the one place the installer creates a PostgreSQL role; CREATEDB only when dbfilter or list_db needs it.
    $CreateDb = $(if ($NeedCreateDb) { 'CREATEDB' } else { 'NOCREATEDB' })
    $Attributes = "LOGIN $CreateDb NOSUPERUSER NOCREATEROLE NOREPLICATION NOBYPASSRLS"
    $Verifier = ConvertTo-SqlLiteral (Get-ScramSha256Verifier -Password $Password)
    [void](Invoke-ServerSql $Server ('CREATE ROLE {0} {1} PASSWORD {2};' -f (ConvertTo-SqlIdentifier $User), $Attributes, $Verifier) 'Could not create PostgreSQL role')
    Add-Change ("Created PostgreSQL role {0} ({1})" -f $User, $Attributes)
}

# Refuses a role that gets more than its own rights through another it is a member of.
function Assert-RoleHasNoPrivileges {
    param([hashtable]$Server, [string]$User)
    $MemberSql = @"
WITH RECURSIVE MemberRoles(roleid) AS (
    SELECT m.roleid FROM pg_auth_members m
    WHERE m.member = (SELECT oid FROM pg_roles WHERE rolname = $(ConvertTo-SqlLiteral $User))
    UNION
    SELECT m.roleid FROM pg_auth_members m JOIN MemberRoles x ON m.member = x.roleid
)
SELECT g.rolname FROM pg_roles g JOIN MemberRoles x ON g.oid = x.roleid
WHERE g.rolname LIKE 'pg\_%' OR g.rolsuper OR g.rolcreaterole OR g.rolcreatedb OR g.rolreplication OR g.rolbypassrls
ORDER BY g.rolname;
"@
    $Member = Invoke-ServerSql $Server $MemberSql 'Could not inspect PostgreSQL role memberships'
    $UnsafeRoles = (@($Member -split "\r?\n" | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' }) -join ', ')
    if ($UnsafeRoles -ne '') {
        throw ("PostgreSQL role {0} is a member of privileged or predefined role(s): {1}. Left unchanged; remove those memberships or choose another db_user." -f $User, $UnsafeRoles)
    }
}

# Makes Strata's role, or checks the one that is there and leaves it unchanged.
function Initialize-DatabaseRole {
    param([hashtable]$Server, [string]$User, [string]$Password, [bool]$NeedCreateDb)
    $RoleSql = "SELECT rolname, rolsuper, rolcreatedb, rolcanlogin, rolcreaterole, rolreplication, rolbypassrls FROM pg_roles WHERE rolname = $(ConvertTo-SqlLiteral $User);"
    $RoleLine = Get-FirstLine (Invoke-ServerSql $Server $RoleSql 'Could not inspect PostgreSQL roles')
    if ($RoleLine -eq '') {
        New-DatabaseRole $Server $User $Password $NeedCreateDb
        return
    }
    $Fields = @($RoleLine.Split('|') | ForEach-Object { $_.Trim() })
    $Expected = 'f|{0}|t|f|f|f' -f $(if ($NeedCreateDb) { 't' } else { 'f' })
    if ($Fields.Count -ne 7 -or ($Fields[1..6] -join '|') -cne $Expected) {
        throw ("PostgreSQL role {0} already exists but is not LOGIN with CREATEDB {1}, never a superuser, CREATEROLE, REPLICATION or BYPASSRLS. Left unchanged; fix it manually or choose another db_user." -f $User, $(if ($NeedCreateDb) { 'needed' } else { 'not needed' }))
    }
    Assert-RoleHasNoPrivileges $Server $User
}

# Makes the one database, closed to every other role, or checks that the one there is Strata's.
function Initialize-StrataDatabase {
    param([hashtable]$Server, [string]$User, [string]$DbName, [string]$Version)
    $Owner = Get-FirstLine (Invoke-ServerSql $Server ('SELECT pg_get_userbyid(datdba) FROM pg_database WHERE datname = ' + (ConvertTo-SqlLiteral $DbName) + ';') 'Could not inspect PostgreSQL databases')
    if ($Owner -ceq $User) { return }
    if ($Owner -ne '') { throw ("PostgreSQL database {0} already exists and is owned by {1}, not {2}. Left unchanged." -f $DbName, $Owner, $User) }
    $DbIdent = ConvertTo-SqlIdentifier $DbName
    $UserIdent = ConvertTo-SqlIdentifier $User
    [void](Invoke-ServerSql $Server (Get-NewDatabaseSql -QuotedName $DbIdent -QuotedOwner $UserIdent -Version $Version) 'Could not create PostgreSQL database')
    [void](Invoke-ServerSql $Server "REVOKE CONNECT ON DATABASE $DbIdent FROM PUBLIC;" 'Could not revoke PUBLIC CONNECT on the new database')
    [void](Invoke-ServerSql $Server "REVOKE CREATE ON SCHEMA public FROM PUBLIC; ALTER SCHEMA public OWNER TO $UserIdent;" "Could not restrict the new database's public schema" -Database $DbName)
    Add-Change ("Created PostgreSQL database {0} owned by {1}, with PUBLIC CONNECT and public-schema CREATE revoked" -f $DbName, $User)
}

# Logs in as Strata will. Nothing of it is saved anywhere.
function Assert-DatabaseLogin {
    param([hashtable]$Server, [string]$User, [string]$Database)
    $Said = Invoke-ServerSql $Server 'SELECT 1;' "The PostgreSQL role $User could not connect with the supplied password/database settings" -Database $Database
    if ($Said.Trim() -ne '1') { throw "The PostgreSQL role $User did not answer as expected." }
    Add-Change ("Verified PostgreSQL connection as non-superuser role {0}" -f $User)
}

# How many MB of PostgreSQL's disk that user's temporary files may take: a quarter of what is free there, for PostgreSQL counts
# each of its processes by itself and builds a large index with up to three; and never more than 50 GB, which is what the
# server advises. A disk of another computer cannot be looked at from here: 10 GB.
function Get-RestoreDiskLimit {
    param([hashtable]$Server)
    $Unseen = 10240
    if (-not (Test-LoopbackAddress $Server.HostName)) { return $Unseen }
    $Asked = Invoke-Psql @Server -Database 'postgres' -Sql 'SHOW data_directory;'
    $Folder = Get-FirstLine ([string]$Asked.Out)
    if ($Asked.ExitCode -ne 0 -or $Folder -notmatch '^[A-Za-z]:[\\/]' -or -not [IO.Directory]::Exists($Folder)) { return $Unseen }
    $Free = [long]([Math]::Floor((New-Object IO.DriveInfo $Folder.Substring(0, 1)).AvailableFreeSpace / 1MB))
    return [Math]::Max(100, [Math]::Min(51200, [long][Math]::Floor($Free / 4)))
}

# Asks, as Strata's own user, what the server asks before each restore: why not to bring a backup back as that user. Empty when
# all is well.
function Get-WhyNotRestoreAs {
    param([string]$RestoreUser)
    $Sql = "SELECT COALESCE(($Script:RestoreUserQuestion$(ConvertTo-SqlLiteral $RestoreUser)), 'PostgreSQL knows no such user');"
    return (Get-FirstLine (Invoke-ServerSql (Get-StrataServer) $Sql "Strata's PostgreSQL user could not ask about $RestoreUser"))
}

# What speaks against taking the role that has that name already: what the server has against it, or that anybody but Strata's
# own user is a member of it. One an installation with another user of PostgreSQL uses would lose its password.
function Get-WhyNotTakeRestoreUser {
    param([hashtable]$Server, [string]$RestoreUser, [string]$User)
    $Why = Get-WhyNotRestoreAs $RestoreUser
    if ($Why -ne '') { return $Why }
    $MemberSql = "SELECT 'another role is a member of it' FROM pg_catalog.pg_auth_members WHERE roleid = (SELECT oid FROM pg_catalog.pg_roles WHERE rolname = $(ConvertTo-SqlLiteral $RestoreUser)) AND pg_catalog.pg_get_userbyid(member) NOT IN ($(ConvertTo-SqlLiteral $User), current_user) LIMIT 1;"
    return (Get-FirstLine (Invoke-ServerSql $Server $MemberSql "Could not inspect PostgreSQL role $RestoreUser"))
}

# Makes the PostgreSQL user the database manager brings backups back as, with a password nobody sees, and leaves both for the
# settings in the plan's DbRestoreUser and DbRestorePassword.
# review: a backup is SQL somebody else may have written, and it runs as this user: it may log in and nothing else, and is a
# member of nothing. Strata's own user is made a member of IT, which is what the server needs to take over what it made.
# Before PostgreSQL 15 the server brings no backup back as any user ($Script:RestoreUserQuestion), so none is made there.
function Invoke-RestoreUserStep {
    $Server = Get-StrataServer
    Assert-PsqlFound $Server.Psql
    $User = $Server.User
    $Server.User = [string]$Script:Plan['PgAdminUser']
    $Server.Password = [string]$Script:Plan['PgAdminPassword']
    $Version = Get-PostgresVersion $Server
    if ($Version -notmatch '^[0-9]{5,6}$' -or [int]$Version -lt 150000) {
        Write-Warning "Strata brings no backup back before PostgreSQL 15, and this one says it is '$Version': no user was made for that, and everything else goes on. Backups are made all the same. With version 15 or newer, run this installer again and it asks once more."
        return
    }
    $RestoreUser = $User.Substring(0, [Math]::Min(55, $User.Length)) + '_restore'
    $Quoted = ConvertTo-SqlIdentifier $RestoreUser
    $Password = New-RandomPassword
    $Verifier = ConvertTo-SqlLiteral (Get-ScramSha256Verifier -Password $Password)
    $Known = Get-FirstLine (Invoke-ServerSql $Server "SELECT count(*) FROM pg_catalog.pg_roles WHERE rolname = $(ConvertTo-SqlLiteral $RestoreUser);" 'Could not inspect PostgreSQL roles')
    if ($Known -eq '0') {
        $Did = 'Created'
        [void](Invoke-ServerSql $Server ('BEGIN; CREATE ROLE {0} LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS PASSWORD {1}; GRANT {0} TO {2}; COMMIT;' -f $Quoted, $Verifier, (ConvertTo-SqlIdentifier $User)) "Could not create PostgreSQL role $RestoreUser")
    } else {
        $Why = Get-WhyNotTakeRestoreUser $Server $RestoreUser $User
        if ($Why -ne '') {
            Write-Warning "PostgreSQL has a role $RestoreUser that cannot be used to bring backups back: $Why. It was left unchanged, and the database manager brings no backup back until db_restore_user and db_restore_password name one (README.md, ""The database manager"")."
            return
        }
        $Did = 'Took over'
        [void](Invoke-ServerSql $Server ('ALTER ROLE {0} PASSWORD {1};' -f $Quoted, $Verifier) "Could not give PostgreSQL role $RestoreUser a password")
    }
    Add-Change "$Did PostgreSQL role $RestoreUser (LOGIN and no other right), as which the database manager brings backups back; $User is a member of it"
    Set-RestoreUserLimit $Server $RestoreUser
    $Why = Get-WhyNotRestoreAs $RestoreUser
    if ($Why -ne '') { throw "Strata would bring no backup back as PostgreSQL role ${RestoreUser}: $Why." }
    $Server.User = $RestoreUser
    $Server.Password = $Password
    $Login = Invoke-Psql @Server -Database 'postgres' -Sql 'SELECT 1;'
    if ($Login.ExitCode -ne 0) {
        Write-Warning "$RestoreUser cannot log in to PostgreSQL yet, perhaps for want of a line in pg_hba.conf, so no backup can be brought back: $((Hide-Secret $Login.Err $Password).Trim())"
    }
    $Script:Plan['DbRestoreUser'] = $RestoreUser
    $Script:Plan['DbRestorePassword'] = $Password
}

# Bounds the temporary files of that user and keeps it from filling PostgreSQL's own log, which only a superuser of PostgreSQL may do.
function Set-RestoreUserLimit {
    param([hashtable]$Server, [string]$RestoreUser)
    $Limit = Get-RestoreDiskLimit $Server
    $Quoted = ConvertTo-SqlIdentifier $RestoreUser
    $Sql = "ALTER ROLE $Quoted SET temp_file_limit = '${Limit}MB'; ALTER ROLE $Quoted SET log_min_messages = 'fatal';"
    $Said = Invoke-Psql @Server -Database 'postgres' -Sql $Sql
    if ($Said.ExitCode -eq 0) {
        Add-Change "Bounded the temporary files of $RestoreUser to $Limit MB of PostgreSQL's disk (temp_file_limit), and what it writes in PostgreSQL's log (log_min_messages)"
    } else {
        Write-Warning "What $RestoreUser may take of PostgreSQL's disk while it works is not bounded: $((Hide-Secret $Said.Err $Server.Password).Trim()). A superuser of PostgreSQL can: $Sql"
    }
}

# The version of the PostgreSQL that is worked with, as server_version_num gives it (170012).
function Get-PostgresVersion {
    param([hashtable]$Server)
    return (Get-FirstLine (Invoke-ServerSql $Server 'SHOW server_version_num;' 'Could not ask PostgreSQL for its version'))
}

# Runs the PostgreSQL step: optional EDB installation, then role/database setup.
function Invoke-PostgresStep {
    $Plan = $Script:Plan
    $User = [string]$Plan['DbUser']
    $DbName = [string]$Plan['DbName']
    $Many = ([string]$Plan['DbFilter'] -ne '')
    $Server = @{
        Psql = ''; HostName = [string]$Plan['DbHost']; Port = [int]$Plan['DbPort']; User = [string]$Plan['PgAdminUser']
        Password = [string]$Plan['PgAdminPassword']; SslMode = [string]$Plan['DbSslMode']
    }
    if ([bool]$Plan['PgInstall']) { $Server.Password = Install-Postgres ([string]$Plan['PgInstallerSource']) $Server.Port }
    $Server.Psql = Find-Psql
    if ([bool]$Plan['PgInstall']) {
        Set-NewPostgresPassword $Server ([string]$Plan['PgAdminPassword'])
        Protect-NewPostgres $Server
    }
    Assert-PsqlFound $Server.Psql

    $Version = Get-PostgresVersion $Server
    $Problem = Get-PostgresVersionProblem $Version
    if ($Problem -ne '') { Write-Warning "$Problem Update that server soon." }
    Initialize-DatabaseRole $Server $User ([string]$Plan['DbPassword']) ($Many -or [bool]$Plan['ListDb'])
    if (-not $Many) { Initialize-StrataDatabase $Server $User $DbName $Version }
    $Server.User = $User
    $Server.Password = [string]$Plan['DbPassword']
    Assert-DatabaseLogin $Server $User $(if ($Many) { 'postgres' } else { $DbName })
}

# Reports the Redis step. On Windows nothing is installed or contacted; the settings are written with the configuration.
function Invoke-RedisStep {
    $Url = [string]$Script:Plan['RedisUrl']
    if ($Url -eq '') {
        Add-Change 'Redis: shared Redis settings left out of strata.conf; nothing installed or contacted'
    } else {
        Add-Change ("Redis: wrote shared Redis settings for {0} to strata.conf; nothing installed or contacted" -f $Url)
        Write-Host 'Give Strata a Redis user of its own that can do nothing but this (Redis 6.2 or newer), not the default user:'
        Write-Host '  ACL SETUSER strata on >PASSWORD resetkeys resetchannels &strata:* -@all +auth +hello +ping +select +publish +subscribe +unsubscribe'
    }
}

# Windows' calls that work on an open file or folder and not on a path. They are declared in memory: Add-Type would compile
# them through files in %TEMP%, which the administrator's own unelevated programs can change.
function Get-HandleCalls {
    if ($null -ne $Script:HandleCalls) { return $Script:HandleCalls }
    $Name = 'StrataInstallerCalls'
    $Assembly = [AppDomain]::CurrentDomain.DefineDynamicAssembly((New-Object Reflection.AssemblyName($Name)), [Reflection.Emit.AssemblyBuilderAccess]::Run)
    $Type = $Assembly.DefineDynamicModule($Name).DefineType($Name, 'Public, Class')
    $Import = [Runtime.InteropServices.DllImportAttribute]
    $Constructor = $Import.GetConstructor([Type[]]@([string]))
    $Fields = [Reflection.FieldInfo[]]@($Import.GetField('SetLastError'), $Import.GetField('CharSet'))
    $Values = [object[]]@($true, [Runtime.InteropServices.CharSet]::Unicode)
    $Opened = [Microsoft.Win32.SafeHandles.SafeFileHandle]
    foreach ($Call in @(
        @('kernel32.dll', 'CreateFileW', $Opened, @([string], [uint32], [uint32], [IntPtr], [uint32], [uint32], [IntPtr])),
        @('kernel32.dll', 'GetFileInformationByHandle', [bool], @($Opened, [byte[]])),
        @('advapi32.dll', 'SetKernelObjectSecurity', [bool], @($Opened, [uint32], [byte[]])))) {
        $Method = $Type.DefineMethod($Call[1], 'Public, Static', $Call[2], [Type[]]$Call[3])
        $Method.SetCustomAttribute((New-Object Reflection.Emit.CustomAttributeBuilder($Constructor, [object[]]@($Call[0]), $Fields, $Values)))
    }
    $Script:HandleCalls = $Type.CreateType()
    return $Script:HandleCalls
}

# Opens a file or folder itself, never what a junction or link standing in its place leads to, and refuses both of those and
# a file with a second name. What is then done through the handle is done to the thing that was looked at.
function Open-ItemItself {
    param([string]$Path, [uint32]$Rights)
    $Calls = Get-HandleCalls
    # Sharing everything (7), an existing item (3), folders too and no link followed (BACKUP_SEMANTICS, OPEN_REPARSE_POINT).
    $Handle = $Calls::CreateFileW($Path, $Rights, 7, [IntPtr]::Zero, 3, 0x02200000, [IntPtr]::Zero)
    $Failure = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
    if ($Handle.IsInvalid) { throw "Could not open $Path (Windows error $Failure)." }
    try {
        $Facts = New-Object byte[] 52 # BY_HANDLE_FILE_INFORMATION: the attributes at 0, the number of names at 40
        if (-not $Calls::GetFileInformationByHandle($Handle, $Facts)) { throw "Could not look at $Path." }
        $Attributes = [BitConverter]::ToUInt32($Facts, 0)
        if (($Attributes -band 0x400) -ne 0) { throw "Refusing a reparse point: $Path" }
        $Names = [BitConverter]::ToUInt32($Facts, 40)
        if (($Attributes -band 0x10) -eq 0 -and $Names -ne 1) { throw "Refusing file with $Names hard links: $Path" }
    } catch {
        $Handle.Dispose()
        throw
    }
    return $Handle
}

# Hands an owner and access list to Windows for one open item. Returns whether Windows took them.
function Set-HandleSecurity {
    param($Handle, [uint32]$Parts, [byte[]]$Descriptor)
    $Calls = Get-HandleCalls
    return $Calls::SetKernelObjectSecurity($Handle, $Parts, $Descriptor)
}

# Sets the owner (1), the access list (4) or both (5) of one item and of nothing below it.
function Set-ItemSecurity {
    param([string]$Path, $Security, [uint32]$Parts)
    # review: by handle, because by path Windows follows a junction that the service's account swapped in after the check
    # (ROADMAP 470), and because Set-Acl also walks everything below by path. Tests replace Set-HandleSecurity.
    $Descriptor = $Security.GetSecurityDescriptorBinaryForm()
    # A list that inherits stays one that inherits: Windows keeps that mark only when it is asked to (0x0400 with 0x0100).
    if (($Descriptor[3] -band 4) -ne 0) { $Descriptor[3] = $Descriptor[3] -bor 1 }
    $Handle = Open-ItemItself -Path $Path -Rights 0x000E0080 # READ_CONTROL, WRITE_DAC, WRITE_OWNER, FILE_READ_ATTRIBUTES
    try {
        if (-not (Set-HandleSecurity -Handle $Handle -Parts $Parts -Descriptor $Descriptor)) {
            throw "Windows refused the new access list for $Path."
        }
    } finally {
        $Handle.Dispose()
    }
}

# The owner (Administrators) and the access list Get-ProtectedAccessRules describes, as Windows takes them.
function New-ProtectedSecurity {
    param([bool]$IsDirectory, [string]$Level, [string]$ServiceSid = '', [bool]$GrantSystem = $true)
    $Security = New-Object Security.AccessControl.DirectorySecurity
    $Security.SetAccessRuleProtection($true, $false)
    # review: ownership moves to Administrators so a previous non-admin owner cannot take the object back via implicit WRITE_DAC.
    $Security.SetOwner((New-Object Security.Principal.SecurityIdentifier($Script:AdministratorsSid)))
    foreach ($Rule in @(Get-ProtectedAccessRules $IsDirectory $Level $ServiceSid $GrantSystem)) { $Security.AddAccessRule($Rule) }
    return $Security
}

# Makes a folder that has its owner and access list from its first moment. One that is there already is left as it is.
function New-FolderWithAccessList {
    param([string]$Path, [Security.AccessControl.DirectorySecurity]$Security)
    [IO.Directory]::CreateDirectory($Path, $Security) | Out-Null
}

# Makes a protected folder and refuses one that somebody else made just before: it would keep their owner, their access list
# and whatever they put in it.
function New-ProtectedDirectory {
    param([string]$Path, [string]$Level, [string]$ServiceSid = '')
    New-FolderWithAccessList -Path $Path -Security (New-ProtectedSecurity $true $Level $ServiceSid $true)
    if ((Test-ReparsePoint $Path) -or -not (Test-ExplicitAccessList -Path $Path -IsDirectory $true -Level $Level -ServiceSid $ServiceSid -GrantSystem $true) -or
        @([IO.Directory]::GetFileSystemEntries($Path)).Count -ne 0) {
        throw "Somebody else made this folder while the installer ran, so it cannot be believed: $Path. Look at what it holds, move it aside, and run this again."
    }
}

# Makes a file's or folder's access list exactly the one Get-ProtectedAccessRules describes, and checks that it is.
function Set-ExplicitAccessList {
    param(
        [string]$Path,
        [bool]$IsDirectory,
        [string]$Level,
        [string]$ServiceSid = '',
        [bool]$GrantSystem = $true
    )
    Set-ItemSecurity -Path $Path -Security (New-ProtectedSecurity $IsDirectory $Level $ServiceSid $GrantSystem) -Parts 5
    if (-not (Test-ExplicitAccessList -Path $Path -IsDirectory $IsDirectory -Level $Level -ServiceSid $ServiceSid -GrantSystem $GrantSystem)) {
        throw "The access list of $Path is not the one that was just set."
    }
}

# The exact access rules this installer grants on one protected path. 'read' lets the service read and pass through;
# 'modify' (folders only) lets it change what is inside, but not take away or replace the folder itself.
function Get-ProtectedAccessRules {
    param([bool]$IsDirectory, [string]$Level, [string]$ServiceSid = '', [bool]$GrantSystem = $true)
    $Below = if ($IsDirectory) { 'ContainerInherit, ObjectInherit' } else { 'None' }
    $Grants = New-Object 'System.Collections.Generic.List[object]'
    $Grants.Add(@($Script:AdministratorsSid, 'FullControl', $Below, 'None'))
    if ($GrantSystem) { $Grants.Add(@($Script:SystemSid, 'FullControl', $Below, 'None')) }
    if ($ServiceSid -ne '' -and $Level -eq 'read') {
        $Grants.Add(@($ServiceSid, 'ReadAndExecute', $Below, 'None'))
    } elseif ($ServiceSid -ne '') {
        if (-not $IsDirectory) { throw 'Only a folder can be given to the service to write in.' }
        $Grants.Add(@($ServiceSid, 'ReadAndExecute, Write', 'None', 'None'))
        $Grants.Add(@($ServiceSid, 'Modify', $Below, 'InheritOnly'))
    }
    foreach ($Grant in $Grants) {
        $Who = New-Object Security.Principal.SecurityIdentifier($Grant[0])
        New-Object Security.AccessControl.FileSystemAccessRule($Who, [Security.AccessControl.FileSystemRights]$Grant[1],
            [Security.AccessControl.InheritanceFlags]$Grant[2], [Security.AccessControl.PropagationFlags]$Grant[3],
            [Security.AccessControl.AccessControlType]::Allow)
    }
}

# One access rule as text, so that two lists can be compared.
function Format-AccessRule {
    param($Rule)
    $Rights = ([int]$Rule.FileSystemRights) -band 0x000FFFFF
    return ('{0}|{1}|{2}|{3}|{4}' -f (Get-AccessRuleSid $Rule), $Rights, $Rule.InheritanceFlags, $Rule.PropagationFlags, $Rule.AccessControlType)
}

# Whether a path already has exactly the protected owner and access rules this installer grants.
function Test-ExplicitAccessList {
    param([string]$Path, [bool]$IsDirectory, [string]$Level, [string]$ServiceSid = '', [bool]$GrantSystem = $true)
    try {
        $Acl = Get-Acl -LiteralPath $Path
        if (-not $Acl.AreAccessRulesProtected) { return $false }
        if ($Acl.GetOwner([Security.Principal.SecurityIdentifier]).Value -ne $Script:AdministratorsSid) { return $false }
        $Expected = @(Get-ProtectedAccessRules $IsDirectory $Level $ServiceSid $GrantSystem | ForEach-Object { Format-AccessRule $_ } | Sort-Object)
        $Actual = @($Acl.Access | ForEach-Object { Format-AccessRule $_ } | Sort-Object)
        return (($Actual -join "`n") -ceq ($Expected -join "`n"))
    } catch {
        return $false
    }
}

# Makes a folder with its access list, or gives an existing one of the administrators' its list. Only the folder itself: what
# the service made inside belongs to the service, inherits from here, and is never touched by an administrator's hand
# (ROADMAP 470).
function Ensure-ProtectedDirectory {
    param(
        [string]$Path,
        [string]$Level,
        [string]$ServiceSid = ''
    )
    $IsStateRoot = ($Path.TrimEnd('\') -ieq $Script:StateRoot.TrimEnd('\'))
    $Changed = $false
    if (-not [IO.Directory]::Exists($Path)) {
        New-ProtectedDirectory -Path $Path -Level $Level -ServiceSid $ServiceSid
        Add-Change ("Created folder {0}" -f $Path)
        $Changed = $true
    } elseif (Test-ReparsePoint $Path) {
        throw "Refusing to change access on a reparse point: $Path"
    } elseif ($IsStateRoot) {
        Assert-StateRootTrusted # again: a normal user may have made it since the first look, while the questions were asked
    } elseif ((Get-PathOwnerSid $Path) -notin @($Script:AdministratorsSid, $Script:SystemSid)) {
        throw "This folder belongs to somebody else than the administrators, so what lies in it cannot be believed: $Path. Look at what it holds, move it aside, and run this again."
    }
    if (-not (Test-ExplicitAccessList -Path $Path -IsDirectory $true -Level $Level -ServiceSid $ServiceSid -GrantSystem $true)) {
        Set-ExplicitAccessList -Path $Path -IsDirectory $true -Level $Level -ServiceSid $ServiceSid -GrantSystem $true
        $Changed = $true
        if ($Level -ne 'read' -and @([IO.Directory]::GetFileSystemEntries($Path)).Count -ne 0) {
            Write-Warning "The access list of $Path was changed; what already lies in it keeps its own. If Strata cannot read an older file there, give $($Script:ServiceAccountName) access to that file by hand."
        }
    }
    if ($IsStateRoot) { Initialize-StateMarker }
    if ($Changed) { Add-AccessChange $Path $Level $ServiceSid }
}

# Writes a new access list of a folder to the change summary, once for each folder and list.
function Add-AccessChange {
    param([string]$Path, [string]$Level, [string]$ServiceSid)
    $AclKey = $Path + '|' + $Level + '|' + $ServiceSid
    if ($Script:AclLogged.ContainsKey($AclKey)) { return }
    $Script:AclLogged[$AclKey] = $true
    if ($Level -eq 'read') {
        $Suffix = if ($ServiceSid -ne '') { ' and the service account' } else { '' }
        Add-Change ("Access list of {0}: Administrators/SYSTEM full{1} (read/traverse)" -f $Path, $Suffix)
    } else {
        Add-Change ("Access list of {0}: Administrators/SYSTEM full; the service account may change what is inside, not the folder itself" -f $Path)
    }
}

# Whether what Windows gives for an account means this computer's account of that name and number. Windows writes the same
# account as StrataSvc, .\StrataSvc, COMPUTER\StrataSvc, S-1-5-21-... or *S-1-5-21-..., in one place this way and in another
# that way (a task's owner comes back without the computer it was given with; secedit writes local accounts by their name).
function Test-SameAccount {
    param([string]$Given, [string]$Name, [string]$Sid, [string]$Computer = [Environment]::MachineName)
    $Given = $Given.Trim().TrimStart('*')
    if ($Given -match '^(?i:S-1-[0-9-]+)\z') { return ($Given -ieq $Sid) }
    $Parts = @($Given.Split('\'))
    if ($Parts.Count -gt 2 -or $Parts[-1] -ine $Name) { return $false }
    return ($Parts.Count -eq 1 -or $Parts[0] -in @('.', $Computer))
}

# Whether a name or number of an account is the service's.
function Test-IsServiceAccount {
    param([string]$Given)
    return (Test-SameAccount -Given $Given -Name $Script:ServiceAccountName -Sid (Get-LocalAccountSid $Script:ServiceAccountName))
}

# Reads who holds each user right from the text of a security policy export.
function Read-PrivilegeHolders {
    param([string]$Text)
    $Holders = @{}
    $InRights = $false
    foreach ($Line in @($Text -split '\r?\n')) {
        $Trimmed = $Line.Trim()
        if ($Trimmed -match '^\[(.+)\]$') { $InRights = ($Matches[1] -eq 'Privilege Rights'); continue }
        if ($InRights -and $Trimmed -match '^(\w+)\s*=\s*(.*)$') {
            $Right = $Matches[1]
            $Holders[$Right] = @($Matches[2] -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
        }
    }
    return $Holders
}

# Makes the policy text that puts the service account under each of its log-on rules. Whoever else stands there stays, as
# Windows wrote them. Empty when the account is under all of them already.
function Get-LogonPolicy {
    param([hashtable]$Holders, [string]$Name, [string]$Sid)
    $Lines = New-Object 'System.Collections.Generic.List[string]'
    foreach ($Right in $Script:ServiceLogonRights) {
        $Now = @(if ($Holders.ContainsKey($Right)) { $Holders[$Right] })
        if (@($Now | Where-Object { Test-SameAccount -Given $_ -Name $Name -Sid $Sid }).Count -ne 0) { continue }
        $Lines.Add($Right + ' = ' + (($Now + ('*' + $Sid)) -join ','))
    }
    if ($Lines.Count -eq 0) { return '' }
    $Head = @('[Unicode]', 'Unicode=yes', '[Version]', 'signature="$CHICAGO$"', 'Revision=1', '[Privilege Rights]')
    return ((($Head + $Lines.ToArray()) -join "`r`n") + "`r`n")
}

# Asks Windows who holds the user rights now.
function Get-PrivilegeHolders {
    param([string]$Folder)
    $File = Join-Path $Folder ([Guid]::NewGuid().ToString('N') + '.inf')
    $Exported = Invoke-CapturedProcess -FilePath (Get-SystemProgram 'secedit.exe') -Arguments @('/export', '/cfg', $File, '/areas', 'USER_RIGHTS')
    if ($Exported.ExitCode -ne 0 -or -not [IO.File]::Exists($File)) { throw "Could not read this computer's user rights with secedit (exit code $($Exported.ExitCode))." }
    return (Read-PrivilegeHolders ([IO.File]::ReadAllText($File)))
}

# Denies the service account log-on at the keyboard, by remote desktop and over the network, and allows it to run as a
# scheduled task; asks Windows again afterwards, because a denial that did not take is worse than an installer that stops.
function Set-ServiceLogonRights {
    # review: secedit changes only the rights its file names; a domain's group policy can put its own list over them later.
    $Mine = @{ Name = $Script:ServiceAccountName; Sid = $Script:ServiceAccountSid }
    $Folder = New-AdministratorsOnlyFolder 'Strata-rights'
    try {
        $Policy = Get-LogonPolicy -Holders (Get-PrivilegeHolders $Folder) @Mine
        if ($Policy -eq '') { return }
        $File = Join-Path $Folder 'rights.inf'
        [IO.File]::WriteAllText($File, $Policy, [Text.Encoding]::Unicode)
        $Set = Invoke-CapturedProcess -FilePath (Get-SystemProgram 'secedit.exe') -Arguments @(
            '/configure', '/db', (Join-Path $Folder 'rights.sdb'), '/cfg', $File, '/areas', 'USER_RIGHTS')
        if ((Get-LogonPolicy -Holders (Get-PrivilegeHolders $Folder) @Mine) -ne '') {
            throw "Windows did not take the log-on rules for $($Script:ServiceAccountName) (secedit exit code $($Set.ExitCode))."
        }
    } finally {
        Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction SilentlyContinue
    }
    $Text = "Denied {0} log-on at the keyboard, by remote desktop and over the network; it can only run the scheduled task" -f $Script:ServiceAccountName
    Add-Change $Text
    Write-Host $Text
}

# Refuses to go on while anything but the server's own task still runs, or could start, as the service account: whoever
# took the server over could wait there for the administrator's next step.
function Assert-ServiceAccountIdle {
    if ((Get-LocalAccountSid $Script:ServiceAccountName) -eq '') { return }
    $Others = @(Get-ScheduledTask -ErrorAction Stop | Where-Object {
        $_.TaskName -ne $Script:TaskName -and (Test-IsServiceAccount ([string]$_.Principal.UserId))
    } | ForEach-Object { $_.TaskPath + $_.TaskName })
    if ($Others.Count -ne 0) {
        throw "Scheduled tasks this installer did not make run as $($Script:ServiceAccountName): $($Others -join ', '). Find out where they come from and remove them first."
    }
    for ($Attempt = 0; $Attempt -lt 40; $Attempt++) {
        $Running = @(Get-Process -IncludeUserName -ErrorAction Stop | Where-Object { [string]$_.UserName -ne '' -and (Test-IsServiceAccount ([string]$_.UserName)) })
        if ($Running.Count -eq 0) { return }
        Start-Sleep -Milliseconds 500
    }
    throw "Programs still run as $($Script:ServiceAccountName) although the server is stopped: $(@($Running | ForEach-Object { '{0} ({1})' -f $_.ProcessName, $_.Id }) -join ', '). Find out what they are and end them first."
}

# The local groups an account is in, each with its name and number. Windows is asked about the account and not each group for
# its members: Get-LocalGroupMember fails for a whole group when one member is an account deleted since, or one of Entra ID.
function Get-LocalGroupsOf {
    param([string]$Name)
    $Account = [ADSI]("WinNT://{0}/{1},user" -f [Environment]::MachineName, $Name)
    foreach ($Group in @($Account.psbase.Invoke('Groups'))) {
        $Entry = New-Object DirectoryServices.DirectoryEntry($Group)
        $Number = New-Object Security.Principal.SecurityIdentifier([byte[]]$Entry.psbase.Properties['objectSid'].Value, 0)
        @{ Name = [string]$Entry.psbase.Name; Sid = $Number.Value }
    }
}

# Refuses an account of the service's name that this installer did not make, or that is in a group with more rights.
function Assert-OwnServiceAccount {
    param($Account)
    if ($Account.Enabled -eq $false) { throw "Local account $($Script:ServiceAccountName) exists but is disabled." }
    if ($Account.Description -ne $Script:ServiceAccountDescription) {
        throw "Local account $($Script:ServiceAccountName) exists but was not made by this installer (its description differs). Remove it or choose a fresh machine."
    }
    foreach ($Group in @(Get-LocalGroupsOf $Script:ServiceAccountName)) {
        if ($Group.Sid -ne $Script:UsersSid) {
            throw "Local account $($Script:ServiceAccountName) is a member of local group '$($Group.Name)'. Refusing to run Strata with that account; remove it from the group or remove the account."
        }
    }
}

# Ensures the dedicated local service account exists and has its log-on rules; sets its SID. One left by a first run that
# failed is used again, with the folders that are its own by now.
function Ensure-ServiceAccount {
    $Account = Get-LocalUser -Name $Script:ServiceAccountName -ErrorAction SilentlyContinue
    if ($Account) {
        Assert-OwnServiceAccount $Account
    } elseif ($Script:ExistingService) {
        throw "The existing scheduled task expects local account $($Script:ServiceAccountName), which is missing. Repair or remove the task before rerunning."
    } else {
        # Nobody keeps this password: the task gets a new one when it is registered.
        $Account = New-LocalUser -Name $Script:ServiceAccountName -Password (ConvertTo-SecureString -String (New-RandomPassword) -AsPlainText -Force) `
            -PasswordNeverExpires -AccountNeverExpires -UserMayNotChangePassword -Description $Script:ServiceAccountDescription
        Add-Change ("Created local user {0} for the Strata scheduled task" -f $Script:ServiceAccountName)
    }
    $Script:ServiceAccountSid = $Account.SID.Value
    if ($Script:ExistingService) {
        Assert-StrataTaskMatches (Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction SilentlyContinue)
    }
    Set-ServiceLogonRights
}

# Gives the service account a new random password, for the tasks that are registered next. Nobody else ever knows it, and no
# file keeps it: Task Scheduler does, sealed.
function Reset-ServicePassword {
    # review: the password goes to the scheduled-task commands as text, which a computer with PowerShell's module logging on
    # writes into its event log; it opens nothing but this account, which may only run as a batch job.
    $Plain = New-RandomPassword
    Set-LocalUser -Name $Script:ServiceAccountName -Password (ConvertTo-SecureString -String $Plain -AsPlainText -Force) -ErrorAction Stop
    return $Plain
}

# Refuses an existing scheduled task whose principal or action is not the one this installer makes.
function Assert-StrataTaskMatches {
    param($Task)
    if (-not $Task) { throw "Scheduled task '$($Script:TaskName)' is missing." }
    if (-not $Task.Principal) { throw "Scheduled task '$($Script:TaskName)' has no principal; refusing to reuse it." }
    if (-not (Test-IsServiceAccount ([string]$Task.Principal.UserId))) {
        throw "Scheduled task '$($Script:TaskName)' runs as '$($Task.Principal.UserId)', not $($Script:ServiceAccountName). Refusing to reuse it; unregister it after checking it."
    }
    if ([string]$Task.Principal.LogonType -ne 'Password' -or [string]$Task.Principal.RunLevel -ne 'Limited') {
        throw "Scheduled task '$($Script:TaskName)' must use Password logon and Limited run level; refusing to reuse it."
    }
    $Actions = @($Task.Actions)
    $ExpectedExe = Join-Path $Script:ProgramDir 'strata.exe'
    $ExpectedArguments = 'serve -c "' + $Script:ConfigPath + '"'
    if ($Actions.Count -ne 1) {
        throw "Scheduled task '$($Script:TaskName)' has $($Actions.Count) actions, not the one Strata action. Refusing to reuse it."
    }
    $Action = $Actions[0]
    if ([string]$Action.Execute -ine $ExpectedExe -or [string]$Action.Arguments -ne $ExpectedArguments -or
        [string]$Action.WorkingDirectory -ine $Script:StateRoot) {
        throw "Scheduled task '$($Script:TaskName)' does not run '$ExpectedExe' with '$ExpectedArguments' in '$($Script:StateRoot)'. Refusing to reuse it; unregister it after checking it."
    }
}

# Registers the scheduled task at startup under the dedicated low-rights account.
function Register-StrataTask {
    # review: Task Scheduler stores StrataSvc's generated password; confirm that a scheduled task is acceptable until Strata runs as a native service.
    # review: a task has no limit on memory or processes; limit_memory_mb is the only one on Windows until there is a native service with a job object.
    $Settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -StartWhenAvailable -MultipleInstances IgnoreNew -RestartCount 5 -RestartInterval (New-TimeSpan -Minutes 1) `
        -ExecutionTimeLimit (New-TimeSpan -Days 0)
    # -User with -Password and not -Principal: no form of the command takes a principal and a password.
    Register-ScheduledTask -TaskName $Script:TaskName -Action (New-StrataTaskAction ('serve -c "' + $Script:ConfigPath + '"')) `
        -Trigger (New-ScheduledTaskTrigger -AtStartup) -Settings $Settings `
        -User (Get-ServiceUser) -Password (Reset-ServicePassword) -RunLevel Limited -ErrorAction Stop `
        -Description 'Runs the Strata server at startup under a dedicated low-rights account.' | Out-Null
    $Script:FreshServiceRegistered = $true
    Assert-StrataTaskMatches (Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop)
    Add-Change ("Registered scheduled task '{0}' at startup as {1} (limited rights)" -f $Script:TaskName, (Get-ServiceUser))
}

# The service account's name with this computer's before it, as the scheduled-task commands want it.
function Get-ServiceUser {
    return ([Environment]::MachineName + '\' + $Script:ServiceAccountName)
}

# A scheduled task's action: strata.exe of the active program with these arguments.
function New-StrataTaskAction {
    param([string]$Arguments)
    return (New-ScheduledTaskAction -Execute (Join-Path $Script:ProgramDir 'strata.exe') -Argument $Arguments -WorkingDirectory $Script:StateRoot)
}

# Switches the scheduled task off and stops it. Off first: Windows starts a task that ended in failure again after a minute,
# and one of a computer that is started again at once, which would be in the middle of the update. Assert-ServiceAccountIdle
# then asks for the program itself.
function Stop-StrataTask {
    $Task = Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction SilentlyContinue
    if (-not $Task) { return }
    $Script:ServiceTouched = $true
    Disable-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop | Out-Null
    # review: Task Scheduler stops the process without Strata's console Ctrl+C/SIGTERM path; PostgreSQL rolls back an interrupted transaction.
    Stop-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop
    for ($Attempt = 0; $Attempt -lt 40; $Attempt++) {
        $Now = Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction SilentlyContinue
        if (-not $Now -or [string]$Now.State -notin @('Running', 'Queued')) { return }
        Start-Sleep -Milliseconds 500
    }
    throw "The scheduled task '$($Script:TaskName)' did not stop."
}

# Leaves the task as it was before this run: not started, and switched on again when it was.
function Restore-StoppedTask {
    if ($Script:ServiceWasEnabled) { Enable-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop | Out-Null }
}

# Whether a program on this computer takes connections at this address and port.
function Test-PortAnswers {
    param([string]$Address, [int]$Port, [int]$Patience = 30000)
    $Client = New-Object Net.Sockets.TcpClient($(if ($Address -like '*:*') { 'InterNetworkV6' } else { 'InterNetwork' }))
    try {
        return $Client.ConnectAsync($Address, $Port).Wait($Patience) # Windows takes two seconds to say that nobody answers, and a busy computer longer for either
    } catch {
        return $false
    } finally {
        $Client.Close()
    }
}

# Where Strata answers on this computer with the settings of this run: address and port.
function Get-OwnAddress {
    $Listening = Get-ListeningPorts
    $Address = switch ([string]$Listening.Interface) { '0.0.0.0' { '127.0.0.1' } '::' { '::1' } 'localhost' { '127.0.0.1' } default { $_ } }
    return @{ Address = $Address; Port = [int]$Listening.Ports[0]; Ports = @($Listening.Ports) }
}

# Waits until Strata answers. One that ends instead has failed; one that runs without answering is only said, because a first
# start on a large database works on it for a while.
function Wait-StrataAnswer {
    param([hashtable]$Own)
    for ($Attempt = 0; $Attempt -lt 240; $Attempt++) {
        Start-Sleep -Milliseconds 500
        if ([string](Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop).State -ne 'Running') {
            throw ("Strata ended shortly after starting (last result {0}). Task Scheduler keeps nothing of what it said; mostly PostgreSQL does not answer with these settings." -f (Get-ScheduledTaskInfo -TaskName $Script:TaskName).LastTaskResult)
        }
        if ($Attempt -ge 8 -and (Test-PortAnswers $Own.Address $Own.Port 500)) { return } # asked again in a moment
    }
    Write-Warning ("Strata runs, but does not answer on port {0} yet after two minutes. With a large database a first start takes longer; look again later." -f $Own.Port)
}

# Refuses to go on while another program has the port Strata is to answer on, or the one where the certificate authority of ACME
# asks.
function Assert-PortFree {
    $Own = Get-OwnAddress
    foreach ($Port in $Own.Ports) {
        if (-not (Test-PortAnswers $Own.Address $Port)) { continue }
        if ($Port -eq $Own.Port) { throw "Another program on this computer already has port $Port, so Strata cannot start. Stop it, or run this again and give another HTTP port." }
        throw "Another program on this computer already has port $Port, where the certificate authority asks (ACME), so Strata cannot start. Stop it, or run this again and choose another kind of HTTPS."
    }
}

# Notes that the new version is about to open the database, and may from now on have changed one that held something. Of a new
# program that is noted on disk too, until a run finishes: the next one has to know that the program put back may be too old.
function Set-MigrationMark {
    if (-not $Script:ExistingService -and $Script:DatabaseWasEmpty) { return }
    $Script:MigrationMayHaveRun = $true
    if ([bool]$Script:Plan['DoStrata']) { Set-RunMark $Script:MigrationMarkName }
}

# Switches the scheduled task on, starts it, and waits until Strata answers. The version of before changes nothing.
function Start-StrataTask {
    param([switch]$OldVersion)
    Assert-PortFree
    $Own = Get-OwnAddress
    Enable-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop | Out-Null
    $Script:ServiceTouched = $true
    if (-not $OldVersion) { Set-MigrationMark }
    Start-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop
    for ($Attempt = 0; $Attempt -lt 40; $Attempt++) {
        Start-Sleep -Milliseconds 500
        if ([string](Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction Stop).State -eq 'Running') {
            Wait-StrataAnswer $Own
            return
        }
    }
    throw ("Scheduled task did not enter Running (last result {0})." -f (Get-ScheduledTaskInfo -TaskName $Script:TaskName).LastTaskResult)
}

# The list the present server reads: what apps_allowed names, or apps.allowed beside the settings.
function Get-PresentAppsList {
    $List = Existing-Value 'apps_allowed' ''
    if ($List -eq '') { $List = 'apps.allowed' }
    return [IO.Path]::Combine($Script:StateRoot, $List)
}

# Returns what the present list allows and the new release does not bring: the apps the operator added with
# `strata apps allow`, so that no update takes them away.
function Read-OwnApps {
    $List = Get-PresentAppsList
    if (-not [IO.File]::Exists($List)) { return }
    if (-not (Test-AdminOnlyItem $List)) { throw "Only administrators may be able to change the list of allowed apps: $List" }
    foreach ($Line in [IO.File]::ReadAllLines($List)) {
        if ($Line -match '^\s*(#.*)?\z') { continue }
        if ($Line -notmatch '^\s*([0-9A-Fa-f]{64}) [ *]([^\x00-\x1F]*[\\/])?([^\\/\x00-\x1F]+?)\s*\z') {
            throw "Each line of $List must be '<64 hexadecimal digits>  <file>', not '$Line'."
        }
        $Hash = $Matches[1].ToLowerInvariant()
        $Name = $Matches[3]
        if ($Name -notmatch '\.dll\z' -or $Script:Plan['ReleaseLayout']['Hashes'].ContainsKey('apps/' + $Name.ToLowerInvariant())) { continue }
        @{ Hash = $Hash; File = $Name }
    }
}

# Checks, before anything is changed, that the new program can load what the present one does: the server loads only the
# libraries a list names with their hashes, and does not start when an installed app is missing.
function Initialize-AllowedApps {
    if (Read-ExistingBool 'apps_trust_folder' $false) {
        throw "apps_trust_folder in $($Script:ConfigPath) has the server load every library it finds, which an installed server must not. Remove that line, list your own apps with their hashes in $(Get-PresentAppsList), and run this again."
    }
    $Own = @(Read-OwnApps)
    $Script:Plan['OwnApps'] = $Own
    $Present = Join-Path $Script:ProgramDir 'apps'
    foreach ($File in @(if ([IO.Directory]::Exists($Present)) { [IO.Directory]::GetFiles($Present, '*.dll') })) {
        $Name = [IO.Path]::GetFileName($File)
        if ($Name -notmatch '\.dll\z') { continue } # Windows finds x.dll_old for *.dll as well
        if ($Script:Plan['ReleaseLayout']['Hashes'].ContainsKey('apps/' + $Name.ToLowerInvariant())) { continue }
        $Hash = Get-FileSha256 -Path $File
        if (@($Own | Where-Object { $_.File -ceq $Name -and $_.Hash -ceq $Hash }).Count -eq 0) {
            throw "The new release does not bring this app, and no list allows it as it is now, so the update would take it away: $File. To keep it, add this line to $(Get-PresentAppsList): '$Hash  $Name'. Otherwise uninstall the app, remove the file, and run this again."
        }
    }
    if ($Script:ExistingConfig -and ((Existing-Value 'apps_allowed' '') -ine (Join-Path $Script:ProgramDir 'apps.allowed') -or
            (Existing-Value 'pg_path' '') -ine (Get-PostgresPrograms))) { $Script:ConfigDirty = $true }
}

# Writes the list of the libraries the server may load into the staged program, so that it is switched and rolled back with it:
# the release's apps, whose hashes were checked, and the operator's own, whose files come along from the present program.
function Write-AllowedApps {
    param([string]$Stage)
    # review: whatever stands in this list runs inside the server; only checked hashes and lines of the administrators' present list go in.
    $Layout = $Script:Plan['ReleaseLayout']
    $Lines = New-Object 'System.Collections.Generic.List[string]'
    $Lines.Add('# The libraries this server may load as apps: those of the release, and what the list before allowed besides.')
    foreach ($Entry in @($Layout.Files)) {
        $Relative = [string]$Entry.Relative
        if ($Relative -match '^apps/([^/]+\.dll)\z') { $Lines.Add($Layout.Hashes[$Relative.ToLowerInvariant()] + '  ' + $Matches[1]) }
    }
    foreach ($Own in @($Script:Plan['OwnApps'])) {
        $Lines.Add($Own.Hash + '  ' + $Own.File)
        $Present = Join-Path $Script:ProgramDir ('apps\' + $Own.File)
        if (-not [IO.File]::Exists($Present) -or (Get-FileSha256 -Path $Present) -cne $Own.Hash) { continue }
        [IO.File]::Copy($Present, (Join-Path $Stage ('apps\' + $Own.File)))
        Add-Change "Kept the app $($Own.File), which is not part of this release"
    }
    [IO.File]::WriteAllText((Join-Path $Stage 'apps.allowed'), (($Lines.ToArray() -join "`n") + "`n"), (New-Object Text.UTF8Encoding($false)))
    Add-Change ("Listed the app libraries Strata may load in {0}" -f (Join-Path $Script:ProgramDir 'apps.allowed'))
}

# Copies the release into a fresh staging folder beside the active program.
function Copy-ReleaseToStaging {
    $Layout = $Script:Plan['ReleaseLayout']
    $Source = [string]$Layout.Root
    $Stamp = [DateTime]::UtcNow.ToString('yyyyMMddHHmmss')
    $Stage = Join-Path $Script:ProgramParent ('program.new.' + $Stamp + '.' + [Guid]::NewGuid().ToString('N').Substring(0, 6))
    if (-not [IO.Directory]::Exists($Script:ProgramParent)) {
        [IO.Directory]::CreateDirectory($Script:ProgramParent) | Out-Null
        Add-Change ("Created folder {0}" -f $Script:ProgramParent)
    }
    Assert-AdminOnlyDirectory $Script:ProgramParent 'The Strata program folder'
    foreach ($Stale in @([IO.Directory]::GetDirectories($Script:ProgramParent, 'program.new.*')) +
                        @([IO.Directory]::GetDirectories($Script:ProgramParent, 'program.failed.*'))) {
        Remove-ProgramCopy $Stale
        Add-Change ("Removed stale program folder {0}" -f $Stale)
    }
    [IO.Directory]::CreateDirectory($Stage) | Out-Null
    Assert-AdminOnlyDirectory $Stage 'The staged Strata program folder'
    $Script:StagedProgram = $Stage
    foreach ($Entry in @($Layout.Files)) {
        $Relative = [string]$Entry.Relative
        $Expected = ([string]$Layout.Hashes[$Relative.ToLowerInvariant()])
        $Dest = Join-Path $Stage ($Relative.Replace('/', '\'))
        $DestDir = Split-Path -Parent $Dest
        if (-not [IO.Directory]::Exists($DestDir)) { [IO.Directory]::CreateDirectory($DestDir) | Out-Null }
        $InStream = [IO.File]::Open([string]$Entry.FullName, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
        try {
            if ((Get-StreamSha256 $InStream) -cne $Expected) {
                throw "Release file $Relative changed after its hash was checked."
            }
            $OutStream = [IO.File]::Open($Dest, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            try { $InStream.CopyTo($OutStream) } finally { $OutStream.Dispose() }
            $InStream.Position = 0
        } finally {
            $InStream.Dispose()
        }
        if ((Get-FileSha256 -Path $Dest) -cne $Expected) {
            throw "Staged release file $Relative does not match its SHA-256."
        }
    }
    Write-AllowedApps $Stage
    Add-Change ("Staged Strata release from {0} at {1}" -f $Source, $Stage)
}

# Builds settings lines for a fresh file or replaces managed keys in an existing one,
# leaving comments and settings owned by the administrator alone.
function Build-ConfigText {
    param([string]$OldText, [hashtable]$Values, [string]$NewLine)
    # review: update preserves comments, other sections and settings this installer does not own.
    $RedisKeys = @('redis_url', 'redis_user', 'redis_password', 'redis_ca_file')
    $RedisUsed = ([string]$Values['redis_url'] -ne '')
    $Settings = [ordered]@{} # what the file is to say, in this order; $null: such a line goes
    foreach ($Key in ($Script:ConfigKeys + 'admin_passwd')) {
        if ($RedisKeys -contains $Key) { $Settings[$Key] = if ($RedisUsed) { [string]$Values[$Key] } else { $null } }
        elseif ($Key -like 'db_restore_*' -and [string]$Values[$Key] -eq '') { continue } # a line only when there is such a user
        elseif ($Values.ContainsKey($Key)) { $Settings[$Key] = [string]$Values[$Key] }
    }
    if ([string]::IsNullOrEmpty($OldText)) {
        $OldText = "# Strata server settings written by installer/install.ps1.`n# Values are read by Strata.`n[options]`n"
    }
    return ((Update-ConfigLines @($OldText.TrimEnd("`r", "`n") -split "\r?\n") $Settings) -join $NewLine) + $NewLine
}

# Puts settings into the lines of a settings file: each takes the place of the line that gave it, with the indented lines a
# list went on with, and what had no line goes to the end of [options].
function Update-ConfigLines {
    param([string[]]$Lines, [Collections.Specialized.OrderedDictionary]$Settings)
    $Out = New-Object 'System.Collections.Generic.List[string]'
    $Seen = @{}
    $InsertAt = -1
    $InOptions = $false
    $Replaced = $false
    foreach ($Line in $Lines) {
        $Trimmed = $Line.Trim()
        if ($Trimmed -match '^\[(.+)\]$') {
            $InOptions = ($Matches[1].Trim() -ieq 'options')
            $Replaced = $false
        } elseif ($Trimmed -ne '' -and $Trimmed -notmatch '^[#;]' -and $InOptions) {
            if ($Line -match '^[ \t]') { if ($Replaced) { continue } }
            elseif ($Trimmed -match '^([^=:]+?)\s*[=:]') {
                $Key = $Matches[1].Trim().ToLowerInvariant()
                $Replaced = $Settings.Contains($Key)
                if ($Replaced) {
                    if ($null -ne $Settings[$Key] -and -not $Seen.ContainsKey($Key)) { $Out.Add($Key + ' = ' + $Settings[$Key]); $InsertAt = $Out.Count }
                    $Seen[$Key] = $true
                    continue
                }
            }
        }
        $Out.Add($Line)
        if ($InOptions -and $Trimmed -ne '') { $InsertAt = $Out.Count }
    }
    if ($InsertAt -lt 0) { $Out.Add('[options]'); $InsertAt = $Out.Count }
    foreach ($Key in $Settings.Keys) {
        if ($Seen.ContainsKey($Key) -or $null -eq $Settings[$Key]) { continue }
        $Out.Insert($InsertAt, $Key + ' = ' + $Settings[$Key])
        $InsertAt++
    }
    return $Out.ToArray()
}

# Ensures the config and state folders have the service account's access.
function Initialize-StateFolders {
    $Sid = $Script:ServiceAccountSid
    Ensure-ProtectedDirectory -Path $Script:StateRoot -Level 'read' -ServiceSid $Sid
    $DataDir = [string]$Script:Plan['Cfg']['data_dir']
    $FilesDir = [string]$Script:Plan['Cfg']['files_dir']
    $SecretsDir = [string]$Script:Plan['Cfg']['secrets_dir']
    Ensure-ProtectedDirectory -Path $DataDir -Level 'modify' -ServiceSid $Sid
    # A files folder inside the data folder is the service's own to make: it inherits, and its parents may be swapped.
    if ($FilesDir -ne '' -and -not (Test-PathInside $FilesDir $DataDir)) {
        Ensure-ProtectedDirectory -Path $FilesDir -Level 'modify' -ServiceSid $Sid
    }
    Ensure-ProtectedDirectory -Path $SecretsDir -Level 'modify' -ServiceSid $Sid
}

# Sets the final config file's Windows access list.
function Protect-ConfigFile {
    param([string]$Path)
    # review: the config file's complete DACL grants only Administrators and the service account; SYSTEM gets no direct ACE here.
    Set-ExplicitAccessList -Path $Path -IsDirectory $false -Level 'read' -ServiceSid $Script:ServiceAccountSid -GrantSystem $false
}

# Refuses an executable that is not an administrators-owned, single-linked file inside an Administrators-only folder.
function Assert-AdminOnlyExecutable {
    param([string]$Exe, [string]$What)
    $Full = [IO.Path]::GetFullPath($Exe)
    if (-not [IO.File]::Exists($Full)) { throw "$What is missing: $Full" }
    if (Test-ReparsePoint $Full) { throw "$What cannot be a reparse point: $Full" }
    if ((Get-PathOwnerSid $Full) -ne $Script:AdministratorsSid) { throw "$What must be owned by Administrators: $Full" }
    Assert-SingleHardLink $Full
    Assert-AdminOnlyDirectory (Split-Path -Parent $Full) $What
}

# Refuses, before the service is registered for the first time, a data or secrets folder that already holds something of
# another account than the service's: Strata could not use it. What the service made for itself alone cannot even be asked
# for its owner, and is its own.
function Assert-DataOfService {
    param([string[]]$Folders)
    foreach ($Folder in $Folders) {
        if ($Folder -eq '' -or -not [IO.Directory]::Exists($Folder)) { continue }
        foreach ($Entry in [IO.Directory]::GetFileSystemEntries($Folder)) {
            try { $Owner = Get-PathOwnerSid $Entry } catch [UnauthorizedAccessException] { continue }
            if ($Owner -ne $Script:ServiceAccountSid) {
                throw "This belongs to another account than $($Script:ServiceAccountName), so Strata could not use it: $Entry. Make $($Script:ServiceAccountName) the owner of it and of all it holds, or move it aside, and run this again."
            }
        }
    }
}

# All values the new settings file gets: what is there, under what was answered now.
function Get-PlannedSettings {
    $Values = @{}
    foreach ($Key in ($Script:ConfigKeys + 'admin_passwd')) {
        $ExistingValue = Existing-Value $Key ''
        if ($ExistingValue -ne '') { $Values[$Key] = $ExistingValue }
    }
    if ($Script:Plan.ContainsKey('Cfg')) {
        foreach ($Key in $Script:Plan['Cfg'].Keys) { $Values[$Key] = [string]$Script:Plan['Cfg'][$Key] }
    }
    $Answers = @{
        DbHost = 'db_host'; DbPort = 'db_port'; DbUser = 'db_user'; DbPassword = 'db_password'; DbSslMode = 'db_sslmode'; DbName = 'db_name'
        DbFilter = 'dbfilter'; RedisUrl = 'redis_url'; RedisUser = 'redis_user'; RedisPassword = 'redis_password'; RedisCaFile = 'redis_ca_file'
        DbRestoreUser = 'db_restore_user'; DbRestorePassword = 'db_restore_password'
    }
    foreach ($Answer in $Answers.Keys) {
        if ($Script:Plan.ContainsKey($Answer)) { $Values[$Answers[$Answer]] = [string]$Script:Plan[$Answer] }
    }
    if ($Script:Plan.ContainsKey('ListDb')) { $Values['list_db'] = ConvertTo-ConfigBool $Script:Plan['ListDb'] }
    $AllowedApps = Join-Path $Script:ProgramDir 'apps.allowed'
    if ($Script:Plan.ContainsKey('StagedExe') -or [IO.File]::Exists($AllowedApps)) { $Values['apps_allowed'] = $AllowedApps }
    elseif ([string]$Values['apps_allowed'] -eq '') { $Values.Remove('apps_allowed') } # a program from before there was a list
    $Values['pg_path'] = Get-PostgresPrograms
    if ($Values['pg_path'] -eq '') {
        Write-Warning 'No pg_dump.exe and pg_restore.exe that only administrators can change were found, so the database manager can make no backups. Install PostgreSQL''s command line tools and run this again.'
    }
    return $Values
}

# Writes the new configuration to a restricted temporary file, with the master password sealed.
function New-PreparedConfiguration {
    $OldText = ''
    $NewLine = "`r`n"
    if ($Script:ExistingConfig) {
        $OldText = [IO.File]::ReadAllText($Script:ConfigPath)
        if ($OldText -notmatch "`r`n" -and $OldText -match "`n") { $NewLine = "`n" }
    }
    $Values = Get-PlannedSettings
    if ($Script:ChangeAdmin) {
        $Exe = Join-Path $Script:ProgramDir 'strata.exe'
        if ($Script:Plan.ContainsKey('StagedExe')) { $Exe = [string]$Script:Plan['StagedExe'] }
        Assert-AdminOnlyExecutable $Exe 'Strata executable used by master-password'
        $Values['admin_passwd'] = Get-SealedPassword -Exe $Exe -Password $Script:NewAdminPassword
    }
    $Text = Build-ConfigText -OldText $OldText -Values $Values -NewLine $NewLine
    $Temp = Join-Path $Script:StateRoot ('strata.conf.new.' + [Guid]::NewGuid().ToString('N'))
    $Script:TemporaryConfig = $Temp
    [IO.File]::WriteAllText($Temp, $Text, (New-Object Text.UTF8Encoding($false)))
    Protect-ConfigFile $Temp
    return $Temp
}

# Replaces the active program with the staged release, keeping the old directory for rollback.
function Switch-ProgramFiles {
    $Stage = $Script:StagedProgram
    if (-not $Stage -or -not [IO.Directory]::Exists($Stage)) { throw 'No staged Strata release is available.' }
    $Stamp = [DateTime]::UtcNow.ToString('yyyyMMddHHmmss') + '.' + [Guid]::NewGuid().ToString('N').Substring(0, 6)
    $Rollback = Join-Path $Script:ProgramParent ('program.rollback.' + $Stamp)
    $HadOld = [IO.Directory]::Exists($Script:ProgramDir)
    if ($HadOld) {
        Move-Item -LiteralPath $Script:ProgramDir -Destination $Rollback
        $Script:ProgramSwitch = @{ Rollback = $Rollback; Failed = '' }
        Add-Change ("Moved the active Strata program aside to {0}" -f $Rollback)
    } else {
        $Script:ProgramSwitch = @{ Rollback = ''; Failed = '' }
    }
    Move-Item -LiteralPath $Stage -Destination $Script:ProgramDir
    $Script:StagedProgram = ''
    Add-Change ("Activated Strata program at {0}" -f $Script:ProgramDir)
}

# Replaces the active configuration atomically, remembering the old text for rollback.
function Switch-Configuration {
    if (-not $Script:TemporaryConfig -or -not [IO.File]::Exists($Script:TemporaryConfig)) { throw 'Prepared configuration is missing.' }
    $Script:HadOldConfig = [IO.File]::Exists($Script:ConfigPath)
    if ($Script:HadOldConfig) {
        $Script:OldConfigText = [IO.File]::ReadAllText($Script:ConfigPath)
        Save-PreviousConfiguration
    }
    if ($Script:HadOldConfig) {
        [IO.File]::Replace($Script:TemporaryConfig, $Script:ConfigPath, [NullString]::Value)
    } else {
        [IO.File]::Move($Script:TemporaryConfig, $Script:ConfigPath)
    }
    $Script:ConfigApplied = $true
    Protect-ConfigFile $Script:ConfigPath
    $Script:TemporaryConfig = ''
    Add-Change ("Wrote Strata configuration at {0} (readable only by Administrators, SYSTEM and the service account)" -f $Script:ConfigPath)
}

# Keeps the configuration this update replaces as a protected strata.conf.previous copy.
function Save-PreviousConfiguration {
    $Previous = $Script:ConfigPath + '.previous'
    if ([IO.Directory]::Exists($Previous)) { throw "The previous configuration path is a folder: $Previous" }
    if ([IO.File]::Exists($Previous) -and (Test-ReparsePoint $Previous)) { throw "The previous configuration cannot be a reparse point: $Previous" }
    $Temp = Join-Path $Script:StateRoot ('strata.conf.previous.' + [Guid]::NewGuid().ToString('N'))
    try {
        [IO.File]::Copy($Script:ConfigPath, $Temp, $false)
        Protect-ConfigFile $Temp
        if ([IO.File]::Exists($Previous)) {
            [IO.File]::Replace($Temp, $Previous, [NullString]::Value)
        } else {
            [IO.File]::Move($Temp, $Previous)
        }
        Protect-ConfigFile $Previous
    } finally {
        if ([IO.File]::Exists($Temp)) { Remove-Item -LiteralPath $Temp -Force -ErrorAction SilentlyContinue }
    }
    Add-Change ("Kept the previous configuration at {0}" -f $Previous)
}

# Removes the task of an explicit upgrade, one an interrupted run left included.
function Remove-UpgradeTask {
    if (-not (Get-ScheduledTask -TaskName $Script:UpgradeTaskName -ErrorAction SilentlyContinue)) { return }
    Stop-ScheduledTask -TaskName $Script:UpgradeTaskName -ErrorAction SilentlyContinue
    Unregister-ScheduledTask -TaskName $Script:UpgradeTaskName -Confirm:$false -ErrorAction Stop
}

# Waits for the upgrade's task to end, however long a large database takes, and returns its result. One that Windows does not
# even start is given up after two minutes. Results: 267009 it runs, 267011 it has not started yet.
function Wait-UpgradeTask {
    for ($Waited = 0; $Waited -lt 240; $Waited++) {
        Start-Sleep -Milliseconds 500
        if ([string](Get-ScheduledTask -TaskName $Script:UpgradeTaskName -ErrorAction Stop).State -eq 'Running') { $Waited = 0; continue }
        $Result = [long](Get-ScheduledTaskInfo -TaskName $Script:UpgradeTaskName -ErrorAction Stop).LastTaskResult
        if ($Result -notin @(267009, 267011)) { return $Result }
    }
    throw 'Windows did not start the task of the upgrade within two minutes.'
}

# Runs something once as StrataSvc, in a scheduled task of its own that is removed afterwards, and returns its result. $While
# is done after it was started.
function Invoke-ServiceTaskOnce {
    param($Action, [string]$Description, [scriptblock]$While = {})
    Assert-StrataTaskMatches (Get-ScheduledTask -TaskName $Script:TaskName -ErrorAction SilentlyContinue)
    # Any change to a task that runs with a password needs that password, which nobody has: the account gets a new one, and
    # the serving task learns it first, so that it can start whatever happens to the other.
    $Password = Reset-ServicePassword
    Set-ScheduledTask -TaskName $Script:TaskName -User (Get-ServiceUser) -Password $Password -ErrorAction Stop | Out-Null
    $Settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Days 0)
    try {
        Register-ScheduledTask -TaskName $Script:UpgradeTaskName -Force -Settings $Settings `
            -Action $Action -User (Get-ServiceUser) -Password $Password -RunLevel Limited -ErrorAction Stop `
            -Description $Description | Out-Null
        $Script:UpgradeTaskMade = $true
        Set-MigrationMark
        Start-ScheduledTask -TaskName $Script:UpgradeTaskName -ErrorAction Stop
        & $While | Out-Null
        return (Wait-UpgradeTask)
    } finally {
        Remove-UpgradeTask
        $Script:UpgradeTaskMade = $false
    }
}

# Runs strata prepare-database --upgrade once.
function Invoke-ExplicitUpgrade {
    param([string]$Apps)
    if ($Apps -eq '') { return }
    Write-Host 'Upgrading the database; this takes as long as the database is large.'
    $Result = Invoke-ServiceTaskOnce (New-StrataTaskAction ('prepare-database -c "' + $Script:ConfigPath + '" --upgrade ' + $Apps)) `
        'One upgrade of the Strata database, started by the installer, which removes this task.'
    if ($Result -ne 0) { throw ("strata prepare-database --upgrade failed with scheduled-task result {0}." -f $Result) }
    Add-Change ("Ran strata.exe prepare-database --upgrade as {0} for apps: {1}" -f $Script:ServiceAccountName, $Apps)
}

# Opens a pipe that the service's account alone may read, once: what a password goes through, being neither in a file nor on a
# command line.
function New-ServicePipe {
    param([string]$Name)
    $Access = New-Object IO.Pipes.PipeSecurity
    $Access.AddAccessRule((New-Object IO.Pipes.PipeAccessRule (New-Object Security.Principal.SecurityIdentifier $Script:ServiceAccountSid), 'Read, Synchronize', 'Allow'))
    return (New-Object IO.Pipes.NamedPipeServerStream $Name, 'Out', 1, 'Byte', 'Asynchronous', 0, 4096, $Access)
}

# Writes a line into the pipe once somebody reads it, which has to be within the seconds given.
function Send-PipeLine {
    param($Pipe, [string]$Line, [int]$Seconds = 120)
    if (-not $Pipe.WaitForConnectionAsync().Wait($Seconds * 1000)) { throw 'Windows did not start the program that sets the password.' }
    $Bytes = [Text.Encoding]::UTF8.GetBytes($Line + "`n")
    $Pipe.Write($Bytes, 0, $Bytes.Length)
}

# Has Strata set the administrator's password, before the server starts and anybody can be let in. When that fails, the install
# goes on, and Show-FirstLogin says how to set it.
function Set-AdministratorPassword {
    if ($Script:AdministratorPassword -eq '') { return }
    # review: cmd.exe is here for its "<" alone: a task has no standard input of its own, and strata passwd reads the password there.
    $Name = 'strata-' + [Guid]::NewGuid().ToString('N')
    $Command = '/d /s /c ""{0}" passwd admin -c "{1}" < \\.\pipe\{2}"' -f (Join-Path $Script:ProgramDir 'strata.exe'), $Script:ConfigPath, $Name
    $Action = New-ScheduledTaskAction -Execute (Join-Path ([Environment]::SystemDirectory) 'cmd.exe') -Argument $Command -WorkingDirectory $Script:StateRoot
    $Pipe = $null
    try {
        $Pipe = New-ServicePipe $Name
        $Result = Invoke-ServiceTaskOnce $Action "Sets the password of Strata's administrator once, for the installer, which removes this task." { Send-PipeLine $Pipe $Script:AdministratorPassword }
        if ($Result -ne 0) { throw "strata passwd ended with $Result." }
        $Script:AdministratorPasswordSet = $true
        Add-Change "Set the password of Strata's administrator (login admin)"
    } catch {
        Write-Warning ("The password of Strata's administrator was not set: {0}" -f $_.Exception.Message)
    } finally {
        if ($null -ne $Pipe) { $Pipe.Dispose() }
        $Script:AdministratorPassword = ''
    }
}

# Returns the database settings this run will use, from the plan or the existing file.
function Get-PlanDatabaseSettings {
    $Cfg = @{}
    if ($Script:Plan.ContainsKey('Cfg')) { $Cfg = $Script:Plan['Cfg'] }
    $HostName = Existing-Value 'db_host' 'localhost'
    if ($Cfg.ContainsKey('db_host') -and [string]$Cfg['db_host'] -ne '') { $HostName = [string]$Cfg['db_host'] }
    $Port = Existing-Value 'db_port' '5432'
    if ($Cfg.ContainsKey('db_port') -and [string]$Cfg['db_port'] -ne '') { $Port = [string]$Cfg['db_port'] }
    $User = Existing-Value 'db_user' ''
    if ($Cfg.ContainsKey('db_user') -and [string]$Cfg['db_user'] -ne '') { $User = [string]$Cfg['db_user'] }
    $Password = Existing-Value 'db_password' ''
    if ($Cfg.ContainsKey('db_password') -and [string]$Cfg['db_password'] -ne '') { $Password = [string]$Cfg['db_password'] }
    $SslMode = Existing-Value 'db_sslmode' ''
    if ($Cfg.ContainsKey('db_sslmode') -and [string]$Cfg['db_sslmode'] -ne '') { $SslMode = [string]$Cfg['db_sslmode'] }
    $Name = Existing-Value 'db_name' ''
    if ($Cfg.ContainsKey('db_name') -and [string]$Cfg['db_name'] -ne '') { $Name = [string]$Cfg['db_name'] }
    $Filter = Existing-Value 'dbfilter' ''
    if ($Cfg.ContainsKey('dbfilter')) { $Filter = [string]$Cfg['dbfilter'] }
    if ($Script:Plan.ContainsKey('DbHost')) { $HostName = [string]$Script:Plan['DbHost'] }
    if ($Script:Plan.ContainsKey('DbPort')) { $Port = [string]$Script:Plan['DbPort'] }
    if ($Script:Plan.ContainsKey('DbUser')) { $User = [string]$Script:Plan['DbUser'] }
    if ($Script:Plan.ContainsKey('DbPassword')) { $Password = [string]$Script:Plan['DbPassword'] }
    if ($Script:Plan.ContainsKey('DbSslMode')) { $SslMode = [string]$Script:Plan['DbSslMode'] }
    if ($Script:Plan.ContainsKey('DbName')) { $Name = [string]$Script:Plan['DbName'] }
    if ($Script:Plan.ContainsKey('DbFilter')) { $Filter = [string]$Script:Plan['DbFilter'] }
    if ($SslMode -eq '') { $SslMode = Get-DefaultSslMode $HostName '' }
    return @{
        Host = $HostName; Port = $Port; User = $User; Password = $Password;
        SslMode = $SslMode; Name = $Name; Filter = $Filter
    }
}

# Refuses addons_path or client_dir that the active installation would use outside the administrators-only program folder.
function Assert-PlanMountFolders {
    $Addons = ''
    $Client = ''
    if ($Script:Plan.ContainsKey('Cfg')) {
        $Addons = [string]$Script:Plan['Cfg']['addons_path']
        $Client = [string]$Script:Plan['Cfg']['client_dir']
    }
    if ($Addons -eq '') { $Addons = Existing-Value 'addons_path' (Join-Path $Script:ProgramDir 'apps') }
    if ($Client -eq '') { $Client = Existing-Value 'client_dir' (Join-Path $Script:ProgramDir 'client') }
    Assert-AdminOnlyInsideProgram $Addons 'addons_path'
    Assert-AdminOnlyInsideProgram $Client 'client_dir'
}

# Whether a database has a table of its own. One that is not there yet has none.
function Test-DatabaseHoldsData {
    param([hashtable]$Server, [string]$Database)
    $Said = Invoke-Psql @Server -Database $Database -Sql "SELECT EXISTS (SELECT 1 FROM pg_catalog.pg_class c JOIN pg_catalog.pg_namespace n ON n.oid = c.relnamespace WHERE c.relkind IN ('r', 'p') AND n.nspname <> 'information_schema' AND n.nspname !~ '^pg_');"
    $Answer = ([string]$Said.Out).Trim()
    if ($Said.ExitCode -eq 0 -and $Answer -cin @('t', 'f')) { return ($Answer -ceq 't') }
    $Known = Invoke-Psql @Server -Database 'postgres' -Sql ('SELECT count(*) FROM pg_catalog.pg_database WHERE datname = ' + (ConvertTo-SqlLiteral $Database) + ';')
    if ($Known.ExitCode -eq 0 -and ([string]$Known.Out).Trim() -ceq '0') { return $false }
    throw ("Could not look whether the database {0} already holds data, which would need a backup before Strata starts with it: {1}" -f $Database, ([string]$Said.Err).Trim())
}

# The databases to back up: the one the settings name, or every one of the role with dbfilter. A run that found no settings
# may still be given a database with data, of another computer or of settings that were lost; of its databases, those.
function Get-DatabasesToBackUp {
    param([hashtable]$Server, [string]$DbName, [string]$Filter)
    $Names = @($DbName)
    if ($Filter -ne '') {
        $ListSql = "SELECT encode(convert_to(datname, 'UTF8'), 'hex') FROM pg_database WHERE datallowconn AND NOT datistemplate AND datconnlimit <> -2 AND pg_get_userbyid(datdba) = " + (ConvertTo-SqlLiteral $Server.User) + " ORDER BY datname;"
        $Listed = @(ConvertFrom-HexadecimalNames (Invoke-ServerSql $Server $ListSql 'Could not list databases for the required backup'))
        $Names = @($Listed | Where-Object { -not (Test-UnfinishedDatabase $_) })
        $Manager = Get-ManagerDatabaseName $Server.User
        foreach ($Name in $Names) { if ($Name -cne $Manager) { Assert-PlainDatabaseName $Name } }
    }
    if ($Script:ExistingConfig) { return $Names }
    foreach ($Name in $Names) {
        if (-not (Test-DatabaseHoldsData $Server $Name)) { continue }
        Write-Host "The database $Name already holds data, which this version of Strata may change: it is backed up first."
        $Name
    }
}

# Makes the folder for backups, or checks that it is the administrators' own.
function Initialize-BackupFolder {
    if (-not [IO.Directory]::Exists($Script:BackupDir)) {
        [IO.Directory]::CreateDirectory($Script:BackupDir) | Out-Null
        Add-Change ("Created database backup folder {0}" -f $Script:BackupDir)
    }
    if (Test-ReparsePoint $Script:BackupDir) { throw "Refusing a reparse point backup folder: $($Script:BackupDir)" }
    if ((Get-PathOwnerSid $Script:BackupDir) -notin @($Script:AdministratorsSid, $Script:SystemSid)) {
        throw "The database backup folder is not owned by Administrators or SYSTEM: $($Script:BackupDir)"
    }
    Ensure-ProtectedDirectory -Path $Script:BackupDir -Level 'read' -ServiceSid ''
}

# Writes one database into a file only administrators may read.
function Backup-OneDatabase {
    param([hashtable]$Server, [string]$PgDump, [string]$Database)
    $Stamp = [DateTime]::UtcNow.ToString('yyyyMMddHHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0, 6)
    $SafeName = ($Database -replace '[^A-Za-z0-9_.-]', '_')
    $Out = Join-Path $Script:BackupDir ('strata-' + $SafeName + '-' + $Stamp + '.dump')
    # PGDATABASE and not --dbname: libpq reads a --dbname that holds "=" as connection settings, the variable never.
    $Env = @{ PGCONNECT_TIMEOUT = '60'; PGSSLMODE = $Server.SslMode; PGDATABASE = $Database }
    if ($Server.Password -ne '') { $Env['PGPASSWORD'] = $Server.Password }
    $Dump = Invoke-CapturedProcess -FilePath $PgDump -Environment $Env -Arguments @(
        '--no-password', '-Fc', ('--host=' + $Server.HostName), ('--port=' + [string]$Server.Port),
        ('--username=' + $Server.User), ('--file=' + $Out))
    if ($Dump.ExitCode -ne 0 -or -not [IO.File]::Exists($Out) -or (Get-Item -LiteralPath $Out).Length -le 0) {
        if ([IO.File]::Exists($Out)) { Remove-Item -LiteralPath $Out -Force -ErrorAction SilentlyContinue }
        $SafeError = Hide-Secret ($Dump.Err + ' ' + $Dump.Out).Trim() $Server.Password
        throw ("Could not back up PostgreSQL database {0} with pg_dump -Fc: {1}" -f $Database, $SafeError)
    }
    Set-ExplicitAccessList -Path $Out -IsDirectory $false -Level 'read' -ServiceSid '' -GrantSystem $true
    $Script:BackupFiles.Add($Out)
    Add-Change ("Took PostgreSQL backup of database {0} with pg_dump -Fc at {1} (Administrators and SYSTEM only)" -f $Database, $Out)
    Write-Host ("PostgreSQL backup written to {0} (Administrators and SYSTEM only)" -f $Out)
}

# The connection of Strata's own user, with the settings of this run, as Invoke-Psql takes it.
function Get-StrataServer {
    $Settings = Get-PlanDatabaseSettings
    $Port = 0
    if (-not [int]::TryParse([string]$Settings['Port'], [ref]$Port) -or $Port -lt 1 -or $Port -gt 65535) { $Port = 5432 }
    return @{ Psql = (Find-Psql); HostName = [string]$Settings['Host']; Port = $Port; User = [string]$Settings['User']; Password = [string]$Settings['Password']; SslMode = [string]$Settings['SslMode'] }
}

# Takes a custom-format pg_dump of each database this version of Strata may change, before it can.
function Backup-PostgresDatabases {
    $Settings = Get-PlanDatabaseSettings
    $User = [string]$Settings['User']
    $DbName = [string]$Settings['Name']
    $Filter = [string]$Settings['Filter']
    if ($User -eq '' -or ($DbName -eq '' -and $Filter -eq '')) {
        Write-Warning 'The settings name no PostgreSQL database; no backup was taken.'
        return
    }
    Assert-PlainDatabaseName $User 'The Strata PostgreSQL user'
    if ($DbName -ne '') { Assert-PlainDatabaseName $DbName 'db_name' }
    $Server = Get-StrataServer
    if ($Server.Psql -eq '') { throw "psql.exe was not found in an Administrators-only folder; it and pg_dump.exe are needed to look whether the database holds data and to back it up. Install PostgreSQL's command line tools and rerun." }
    $Databases = @(Get-DatabasesToBackUp $Server $DbName $Filter)
    if ($Databases.Count -eq 0) {
        $Script:DatabaseWasEmpty = $true
        Add-Change 'Took no backup: the database holds nothing yet'
        return
    }
    $PgDump = Join-Path (Split-Path -Parent $Server.Psql) 'pg_dump.exe'
    if (-not [IO.File]::Exists($PgDump)) { throw 'pg_dump.exe was not found beside psql.exe; the backup needed before this version of Strata starts with the database cannot be taken.' }
    Initialize-BackupFolder
    foreach ($Database in $Databases) { Backup-OneDatabase $Server $PgDump $Database }
}

# Removes temporary files and rolls back incomplete switches when the run ends or is interrupted.
function Invoke-FinalCleanup {
    if (-not $Script:Committed -and -not $Script:RollbackDone -and $Script:TransactionStarted) {
        try { Invoke-RuntimeRollback } catch { Write-Warning ("Cleanup after interruption failed: {0}" -f $_.Exception.Message) }
    }

    if ($Script:StagedProgram -and (Test-Path -LiteralPath $Script:StagedProgram)) {
        Remove-Item -LiteralPath $Script:StagedProgram -Recurse -Force -ErrorAction SilentlyContinue
        $Script:StagedProgram = ''
    }
    if ($Script:TemporaryConfig -and (Test-Path -LiteralPath $Script:TemporaryConfig)) {
        Remove-Item -LiteralPath $Script:TemporaryConfig -Force -ErrorAction SilentlyContinue
        $Script:TemporaryConfig = ''
    }
    if ($Script:RestoreConfigPath -and (Test-Path -LiteralPath $Script:RestoreConfigPath)) {
        Remove-Item -LiteralPath $Script:RestoreConfigPath -Force -ErrorAction SilentlyContinue
        $Script:RestoreConfigPath = ''
    }
    if ($Script:UpgradeTaskMade) { Remove-UpgradeTask }
}

# Puts the settings file of before back, or removes the new one of a first install.
function Restore-Configuration {
    if ($Script:HadOldConfig -and $null -ne $Script:OldConfigText) {
        $Restore = Join-Path $Script:StateRoot ('strata.conf.restore.' + [Guid]::NewGuid().ToString('N'))
        $Script:RestoreConfigPath = $Restore
        [IO.File]::WriteAllText($Restore, $Script:OldConfigText, (New-Object Text.UTF8Encoding($false)))
        Protect-ConfigFile $Restore
        [IO.File]::Replace($Restore, $Script:ConfigPath, [NullString]::Value)
        $Script:RestoreConfigPath = ''
        Protect-ConfigFile $Script:ConfigPath
        Write-Host 'Rolled back the configuration file.'
    } elseif (Test-Path -LiteralPath $Script:ConfigPath) {
        Remove-Item -LiteralPath $Script:ConfigPath -Force
        Write-Host 'Removed the new configuration file.'
    }
}

# Puts the program of before back and keeps the failed one beside it.
function Restore-Program {
    $Rollback = [string]$Script:ProgramSwitch['Rollback']
    if ([IO.Directory]::Exists($Script:ProgramDir)) {
        $Failed = Join-Path $Script:ProgramParent 'program.failed'
        if ([IO.File]::Exists($Failed)) { throw "The failed program path is not a folder: $Failed" }
        if ([IO.Directory]::Exists($Failed)) { Remove-ProgramCopy $Failed }
        Move-Item -LiteralPath $Script:ProgramDir -Destination $Failed
        Write-Host ("Kept the failed new program at {0}" -f $Failed)
    }
    if ($Rollback -eq '') { return }
    if (-not [IO.Directory]::Exists($Rollback)) { throw "the previous program folder is missing: $Rollback" }
    Move-Item -LiteralPath $Rollback -Destination $Script:ProgramDir
    Write-Host 'Restored the previous Strata program.'
}

# Leaves the scheduled task as it is safest: a new one goes, the old one serves again only when everything else is back and
# no newer version can have changed its database. Otherwise it stays switched off, so that no restart of the computer starts it.
function Restore-Task {
    param([bool]$RollbackFailed)
    if ($Script:FreshServiceRegistered -and -not $Script:ExistingService) {
        Unregister-ScheduledTask -TaskName $Script:TaskName -Confirm:$false -ErrorAction Stop
        $Script:FreshServiceRegistered = $false
        Write-Host ("Removed the newly registered scheduled task after the failed first start. The account {0} stays, because the data folders are its own; the next run uses both again." -f $Script:ServiceAccountName)
        return
    }
    if (-not ($Script:ExistingService -and $Script:ServiceTouched)) { return }
    $ToStart = "Then switch the task on again: Enable-ScheduledTask '$($Script:TaskName)'; Start-ScheduledTask '$($Script:TaskName)'"
    if ($RollbackFailed) {
        Write-Warning "The task of the previous version stays switched off because rollback was incomplete. $ToStart"
    } elseif ($Script:MigrationMayHaveRun) {
        Write-Warning ("The new version may already have migrated the database, so the old Strata version was NOT started, and its task stays switched off. Run this installer again with a repaired version, or restore the database from the backup first. Backups: {0}. {1}" -f ((@($Script:BackupFiles)) -join ', '), $ToStart)
    } elseif ($Script:ServiceWasRunning) {
        Restore-StoppedTask # so that it starts with the computer even when it cannot start now
        Start-StrataTask -OldVersion
        Remove-RunMark $Script:ServingMarkName
        Write-Host 'Restarted the previous Strata task.'
    } else {
        Restore-StoppedTask
        Write-Host 'Left the previous Strata task stopped, as it was before this run.'
    }
}

# Runs one step of the rollback. Returns whether it worked; when it did not, says so and lets the other steps go on.
function Test-RollbackStep {
    param([string]$What, [scriptblock]$Step)
    try {
        & $Step | Out-Null
        return $true
    } catch {
        Write-Warning ("Could not {0}: {1}" -f $What, $_.Exception.Message)
        return $false
    }
}

# Undoes the program/configuration switch and restores the old running task where possible.
function Invoke-RuntimeRollback {
    # review: rollback restores the previous program, config and task, but not PostgreSQL/Redis packages or role changes made earlier in the run.
    $Good = $true
    if ($Script:UpgradeTaskMade) { $Good = (Test-RollbackStep 'remove the task of the upgrade' { Remove-UpgradeTask }) -and $Good }
    if ($Script:ServiceTouched) { $Good = (Test-RollbackStep 'stop the task during rollback' { Stop-StrataTask }) -and $Good }
    if ($Script:ConfigApplied) { $Good = (Test-RollbackStep 'roll back the configuration' { Restore-Configuration }) -and $Good }
    $Script:ConfigApplied = $false
    if ($null -ne $Script:ProgramSwitch) { $Good = (Test-RollbackStep 'roll back the program files' { Restore-Program }) -and $Good }
    $Script:ProgramSwitch = $null
    $Good = (Test-RollbackStep 'bring back the scheduled task' { Restore-Task (-not $Good) }) -and $Good
    if ($Script:MigrationMayHaveRun) {
        $BackupText = if (@($Script:BackupFiles).Count -gt 0) { (@($Script:BackupFiles) -join ', ') } else { '(none were taken)' }
        Write-Warning ("A database migration may have run. Backups: {0}" -f $BackupText)
    }
    if (-not $Good) { Write-Warning 'ROLLBACK INCOMPLETE: repair the paths above manually before starting Strata.' }
    $Script:RollbackDone = $true
}

# The certificate, key and CA files of the settings this run will use.
function Get-PlannedCertificates {
    $Files = @{}
    foreach ($Key in 'certificate', 'certificate_key', 'redis_ca_file') {
        $Files[$Key] = Existing-Value $Key ''
        if ($Script:Plan.ContainsKey('Cfg')) { $Files[$Key] = [string]$Script:Plan['Cfg'][$Key] }
    }
    return $Files
}

# Fills in the settings a run that changes only some of them needs, and gives the state folders their access lists.
function Initialize-PlannedFolders {
    if (-not $Script:Plan.ContainsKey('Cfg')) {
        $Script:Plan['Cfg'] = @{}
        foreach ($Key in $Script:ConfigKeys) { $Script:Plan['Cfg'][$Key] = Existing-Value $Key '' }
    }
    $Cfg = $Script:Plan['Cfg']
    if ([string]$Cfg['data_dir'] -eq '') { $Cfg['data_dir'] = Join-Path $Script:StateRoot 'data' }
    if ([string]$Cfg['secrets_dir'] -eq '') { $Cfg['secrets_dir'] = Join-Path $Script:StateRoot 'secrets' }
    foreach ($Key in 'data_dir', 'files_dir', 'secrets_dir') { Assert-SafeStateFolder ([string]$Cfg[$Key]) $Key }
    Assert-DistinctStateFolders ([string]$Cfg['data_dir']) ([string]$Cfg['files_dir']) ([string]$Cfg['secrets_dir'])
    Initialize-StateFolders
}

# Replaces what the plan names and starts the service. Every step can be undone by Invoke-RuntimeRollback.
function Switch-Installation {
    if ([bool]$Script:Plan['DoStrata']) { Switch-ProgramFiles }
    if ($Script:ConfigDirty) { Switch-Configuration }
    if (-not [bool]$Script:Plan['DoService']) { return }
    Assert-ProgramAdminOnly
    if (-not $Script:ExistingService) {
        Assert-DataOfService @([string]$Script:Plan['Cfg']['data_dir'], [string]$Script:Plan['Cfg']['secrets_dir'])
        Register-StrataTask
    }
    if ($Script:ServiceShouldRun) { Assert-PortFree } # before the upgrade, after which the old version could not come back
    Invoke-ExplicitUpgrade ([string]$Script:Plan['UpgradeApps'])
    Set-AdministratorPassword
    if (-not $Script:ServiceShouldRun) {
        Restore-StoppedTask
        Add-Change ("Left scheduled task '{0}' stopped, as it was before this run" -f $Script:TaskName)
        return
    }
    Start-StrataTask
    Add-Change ("Started scheduled task '{0}'" -f $Script:TaskName)
}

# Keeps the program this run replaced as program.previous, in the place of an older one.
function Save-PreviousProgram {
    if ($null -eq $Script:ProgramSwitch -or $Script:ProgramSwitch['Rollback'] -eq '') { return }
    $Previous = $Script:ProgramDir + '.previous'
    if ([IO.Directory]::Exists($Previous)) {
        Remove-ProgramCopy $Previous
        Add-Change ("Removed older retained program copy {0}" -f $Previous)
    }
    Move-Item -LiteralPath ([string]$Script:ProgramSwitch['Rollback']) -Destination $Previous
    Add-Change ("Kept previous Strata program beside the active one at {0}" -f $Previous)
}

# Runs all approved changes.
function Invoke-ApplyPlan {
    $WithService = ([bool]$Script:Plan['DoService'] -or $Script:ExistingService)
    Assert-PlanMountFolders
    $Script:TransactionStarted = $true
    if ($WithService) {
        Ensure-ServiceAccount
        Ensure-ProtectedDirectory -Path $Script:StateRoot -Level 'read' -ServiceSid $Script:ServiceAccountSid
        if ([IO.File]::Exists($Script:ConfigPath)) { Protect-ConfigFile $Script:ConfigPath }
    }
    Protect-CertificateFiles (Get-PlannedCertificates)
    if ([bool]$Script:Plan['DoPostgres']) { Invoke-PostgresStep }
    if ([bool]$Script:Plan['MakeRestoreUser']) { Invoke-RestoreUserStep }
    if ([bool]$Script:Plan['DoRedis']) { Invoke-RedisStep }
    if ([bool]$Script:Plan['DoStrata']) {
        Copy-ReleaseToStaging
        $Script:Plan['StagedExe'] = Join-Path $Script:StagedProgram 'strata.exe'
    }
    # From here folders are touched that the service may write in, so nothing of its account may be running.
    if ($WithService) { Remove-UpgradeTask }
    if ([bool]$Script:Plan['DoService'] -and $Script:ServiceShouldRun) { Set-RunMark $Script:ServingMarkName }
    if ($Script:ExistingService) {
        Stop-StrataTask
        Add-Change ("Ensured scheduled task '{0}' is stopped for update" -f $Script:TaskName)
    }
    Assert-ServiceAccountIdle
    if ($Script:ConfigDirty -or ($Script:ExistingConfig -and $WithService)) { Initialize-PlannedFolders }
    if ($Script:ConfigDirty) { [void](New-PreparedConfiguration) }
    if ([bool]$Script:Plan['DoService'] -or ($Script:ExistingConfig -and [bool]$Script:Plan['DoStrata'])) { Backup-PostgresDatabases }
    try {
        Switch-Installation
    } catch {
        Invoke-RuntimeRollback
        throw
    }
    $Script:Committed = $true
    Remove-SettledMarks
    Save-PreviousProgram
    if (-not [bool]$Script:Plan['DoService'] -and $Script:ConfigDirty) { Add-Change 'Service was not started because step 5 was skipped' }
    if ($Script:FirewallSources.Count -ne 0) { Set-StrataFirewallRule }
}

# ------------------------------ main ------------------------------

Clear-Environment
Assert-ScramSelfCheck
if ($Script:DryRun) {
    Show-DryRunPlan
    exit 0
}
$ExitCode = 0
try {
try {
    Assert-Administrator
    $Script:FirewallSources = @(Get-FirewallSources $AllowFirewallFrom)
    Find-ExistingInstallation
    $Update = ($Script:RunKind -eq 'update')
    Write-Host 'Strata installer for Windows'
    if ($Update) {
        Write-Host 'Existing installation found. Answers are offered again; existing files are only replaced after confirmation.'
    } elseif ($Script:RunKind -eq 'again') {
        Write-Host 'First installation on this computer, after one that did not finish: its folders and account are used again.'
    } else {
        Write-Host 'First installation on this computer.'
    }
    Write-Host ''

    Write-Host 'Step 1 - PostgreSQL (optional)'
    $DoPostgres = Read-YesNo 'Set up PostgreSQL now (install or provision role/database)?' (-not $Update)
    $Script:Plan['DoPostgres'] = $DoPostgres
    if ($DoPostgres) { Read-PostgresStep }

    Write-Host ''
    Write-Host 'Step 2 - Redis (optional)'
    $DoRedis = Read-YesNo 'Set up or change shared Redis settings?' $false
    $Script:Plan['DoRedis'] = $DoRedis
    if ($DoRedis) { Read-RedisStep }

    Write-Host ''
    Write-Host 'Step 3 - Strata program'
    # An update without a release named has nothing to replace the program with: the program folder itself is no release.
    $DoStrata = Read-YesNo 'Copy/replace Strata program files now?' (Test-NewProgramDue $ReleaseDir)
    $Script:Plan['DoStrata'] = $DoStrata
    if ($DoStrata) {
        $Source = $ReleaseDir
        if ($Source -eq '') { $Source = Read-TextValue 'Built release folder (contains strata.exe, apps, client and strata.sha256)' '' }
        $Script:Plan['ReleaseLayout'] = Get-ReleaseLayout $Source
        Assert-ReleaseRuns ([string]$Script:Plan['ReleaseLayout']['Exe'])
    }

    Write-Host ''
    Write-Host 'Step 4 - Configuration'
    $DoConfig = Read-ConfigurationChoice (-not $Update)
    Read-RestoreUserStep

    if ($DoStrata) { Initialize-AllowedApps }

    if ($Update -and $DoStrata -and -not $DoConfig) {
        $ExpectedClient = Join-Path $Script:ProgramDir $Script:Plan['ReleaseLayout']['ClientRelative']
        $ExistingClient = Existing-Value 'client_dir' ''
        if ($ExistingClient -ne '' -and $ExistingClient.TrimEnd('\') -ine $ExpectedClient.TrimEnd('\')) {
            throw ("The new release's client folder is {0}, but the existing configuration names {1}. Rerun and choose to review configuration answers." -f $ExpectedClient, $ExistingClient)
        }
    }

    $RuntimeChange = ($DoStrata -or $Script:ConfigDirty)
    Write-Host ''
    Write-Host 'Step 5 - Service'
    $DoService = Read-YesNo 'Register and start/restart the Strata service now?' $true
    $Script:Plan['DoService'] = $DoService
    if ($DoService) { Read-ServiceStart }
    if ($Update -and $Script:ExistingService -and -not $DoService -and ($RuntimeChange -or $DoPostgres -or $DoRedis)) {
        Write-Host 'The service must be stopped to apply the answers above, so nothing was changed.'
        exit 0
    }
    if ($DoService) {
        $HaveProgram = $DoStrata -or $Script:ExistingProgram
        $HaveConfig = $Script:ConfigDirty -or $Script:ExistingConfig
        if (-not $HaveProgram -or -not $HaveConfig) {
            throw 'The service needs both the Strata program and a configuration. Enable those steps, or skip the service.'
        }
    }
    if (-not ($RuntimeChange -or $DoPostgres -or $DoRedis -or $DoService)) {
        Write-Host 'No changes requested.'
        exit 0
    }
    if ($Script:ConfigDirty -and $Script:ChangeAdmin) {
        $HasBinary = $DoStrata -or [IO.File]::Exists((Join-Path $Script:ProgramDir 'strata.exe'))
        if (-not $HasBinary) {
            throw 'Strata.exe is needed to seal the master password. Enable the program step (or install a program) and rerun.'
        }
    }

    $UpgradeApps = ''
    $IsManyDatabases = $false
    if ($Script:ExistingConfig -and (Existing-Value 'dbfilter') -ne '') { $IsManyDatabases = $true }
    if ($Script:Plan.ContainsKey('DbFilter')) { $IsManyDatabases = ([string]$Script:Plan['DbFilter'] -ne '') }
    if ($Script:Plan.ContainsKey('Cfg')) { $IsManyDatabases = ([string]$Script:Plan['Cfg']['dbfilter'] -ne '') }
    if ($Update -and $DoService -and -not $IsManyDatabases -and -not $Script:ProgramMayBeOlder) {
        $UpgradeApps = Read-TextValue 'Apps whose data files to reload explicitly with --upgrade (comma-separated; blank = normal version migrations only)' '' -AllowEmpty
        if ($UpgradeApps -ne '' -and $UpgradeApps -cnotmatch '^[a-z_][a-z0-9_]*(,[a-z_][a-z0-9_]*)*\z') {
            throw 'Upgrade app names must be lower-case names separated by commas.'
        }
    }
    $Script:Plan['UpgradeApps'] = $UpgradeApps
    if ($DoService) { Read-AdministratorPassword }

    Show-ConfirmedPlan
    Invoke-ApplyPlan
    Show-Changes
    if ($Script:Plan['DoService'] -or $Script:ExistingService) {
        Show-NetworkReach
        Show-FirstLogin
    }
    exit 0
} catch {
    Write-Host ''
    Write-Error ("Installer stopped: {0}" -f $_.Exception.Message) -ErrorAction Continue
    Show-Changes
    $ExitCode = 1
}
} finally {
    Invoke-FinalCleanup
}
exit $ExitCode
