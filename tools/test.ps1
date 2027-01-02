# Builds Strata and runs its C++ tests. Windows, with Visual Studio's C++ tools, CMake and Ninja.
#
#   tools\test.ps1            build, then the tests in memory (and on PostgreSQL when it is set up)
#   tools\test.ps1 -Quick     instead: one build, its tests in memory and on PostgreSQL; with -Match "one|two" only
#                             the tests whose name holds one of these words. The loop to work in; every test runs alone, many at a time
#                             Both end with the mail tests once more, their pretended servers late on purpose: no test
#                             may fail because the computer is busy
#   tools\test.ps1 -Accept    build, then write tests\snapshots as the product is now (a change of them that is meant)
#   tools\test.ps1 -Cross     also: the sample apps built by every other compiler found, run on the same host
#   tools\test.ps1 -Sanitize  instead: host, apps and tests built with the address sanitizer (cl, into
#                             <build>-asan) and with address + undefined behaviour (clang-cl, into
#                             <build>-asan-clang), the whole suite run under each; a report's first lines are printed
#   tools\test.ps1 -Analyze   instead: everything built with every warning of cl and of clang-cl, read by cl's static
#                             analyzer and by clang-tidy (.clang-tidy); one finding fails it (into <build>-analyze)
#   tools\test.ps1 -Fuzz 30   also: every fuzz target built and run for 30 seconds (see fuzz.ps1)
#
# All optional:
#   STRATA_BUILD_DIR       the build folder (default: build, in the project)
#   STRATA_PG_ROOT         a PostgreSQL installation; with STRATA_TEST_POSTGRES the tests also run on it
#   STRATA_TEST_POSTGRES   how to reach an empty test database, as libpq writes it
#   STRATA_PEBBLE          Pebble's program (Let's Encrypt's test certificate authority, github.com/letsencrypt/pebble):
#                          with it, a certificate is asked for the way the server asks for one by itself
#   OPENSSL_ROOT_DIR       an OpenSSL 3.2 or newer installation (default: the one in STRATA_PG_ROOT;
#                          cmake/StrataOpenSSL.cmake gives the order, and each build prints the one it used)
[CmdletBinding()] # an option it does not know is refused, not taken for a run of everything
param([switch]$Cross, [switch]$Sanitize, [int]$Fuzz = 0, [switch]$Quick, [string]$Match = "", [switch]$Accept, [switch]$Analyze)

. (Join-Path $PSScriptRoot "studio.ps1")
$clang = Join-Path $latest "VC\Tools\Llvm\x64\bin\clang-cl.exe"
$failed = $false
# The runs in memory must not be pointed at the test database: the setting is put back only for the runs on it.
$database = $env:STRATA_TEST_POSTGRES
$env:STRATA_TEST_POSTGRES = $null
# Every build has PostgreSQL's library (libpq) in it, and none of its programs start without it on the path.
if ($env:STRATA_PG_ROOT) { $env:PATH = "$(Join-Path $env:STRATA_PG_ROOT 'bin');$env:PATH" }
# Where CMake finds it, when it is not where CMake looks by itself.
$postgres = if ($env:STRATA_PG_ROOT) { " `"-DPostgreSQL_ROOT=$($env:STRATA_PG_ROOT -replace '\\', '/')`"" } else { "" }

# The first lines of a sanitizer's report in a program's output: what it found and where.
function Show-Report([string[]]$Out) {
    $at = $Out | Select-String -Pattern "ERROR: AddressSanitizer|runtime error:" | Select-Object -First 1
    # An empty line on the error stream comes back as the name of PowerShell's wrapper: it is left out.
    if ($at) { $Out | Select-Object -Skip ($at.LineNumber - 1) | Where-Object { $_ -notmatch "RemoteException" } | Select-Object -First 14 | ForEach-Object { Write-Host "  $_" } }
}

# Prints the OpenSSL a host build folder uses, as cmake/StrataOpenSSL.cmake recorded it (STRATA_OPENSSL);
# false when it recorded none.
function OpenSsl([string]$Name, [string]$Out) {
    $used = Select-String -Path (Join-Path $Out "CMakeCache.txt") -Pattern "^STRATA_OPENSSL:INTERNAL=(.*)$" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $used) { Write-Host "error: the build $Name does not say which OpenSSL it uses"; return $false }
    Write-Host "OpenSSL $($Name): $($used.Matches[0].Groups[1].Value)"
    return $true
}

# Runs a program of checks and prints what failed and how many there were. The C++ tests go through
# tools/tests.mjs, each alone in a process of its own; another program runs as it is.
function Test([string]$Name, [string]$Exe, [string[]]$More) {
    if ((Split-Path -Leaf $Exe) -eq "strata_tests.exe") {
        $args2 = @((Join-Path $PSScriptRoot "tests.mjs"), $Exe)
        if ($Match) { $args2 += @("--match", $Match) }
        if ($Accept) { $args2 += "--accept" }
        if ($More) { $args2 += @("--") + $More }
        $out = & node @args2 2>&1 | ForEach-Object { "$_" }
    } else {
        $out = & $Exe @More 2>&1 | ForEach-Object { "$_" }
    }
    $code = $LASTEXITCODE
    $out | Select-String -CaseSensitive -Pattern "FAIL" | ForEach-Object { Write-Host "  $($_.Line)" }
    Show-Report $out
    # What was not tested, by what it lacked: said at every run, so that it is not taken for a pass.
    $out | Select-String -CaseSensitive -Pattern "^  (skipped|cut short) for want of" | ForEach-Object { Write-Host $_.Line }
    $sum = $out | Select-String -Pattern "\d+ checks, \d+ failed" | Select-Object -Last 1
    $said = if ($sum) { $sum.Line.Trim() } else { "no result, exit $code" }
    Write-Host "${Name}: $said"
    return ($code -eq 0)
}

# Runs the tests on the database named, in memory when it is empty, for this run only.
function Test-Postgres([string]$Name, [string]$Exe, [string]$Database) {
    $env:STRATA_TEST_POSTGRES = $Database
    $ok = Test $Name $Exe @()
    $env:STRATA_TEST_POSTGRES = $null
    return $ok
}

# The tests that talk to a pretended mail server once more, with those servers late on purpose (STRATA_TEST_LATE,
# tests/worlds/PretendMail.cpp): as on a computer too busy to give a thread its turn. A test that only holds while a
# server is quick fails here every time, and not once in some hundred runs. Skipped when -Match or -Accept asks for other tests.
function Test-Late([string]$Exe) {
    if ($Match -or $Accept) { return $true }
    $script:Match = "connections:|mailbox:|letters:|sending:|email in:|email out:"
    $env:STRATA_TEST_LATE = "400"
    $ok = Test "with mail servers late on purpose" $Exe @()
    $env:STRATA_TEST_LATE = $null
    $script:Match = ""
    return $ok
}

# A sanitizer must catch a planted bug, or the build only looks checked: strata_probe breaks the rule.
function Probe([string]$Name, [string]$Exe, [string]$Rule, [string]$Pattern) {
    $out = & $Exe $Rule 2>&1 | ForEach-Object { "$_" }
    if ($out | Select-String -Pattern $Pattern) { return $true }
    Write-Host "${Name}: strata_probe $Rule went through: the sanitizer is not in the build"
    return $false
}

# ---- the quick loop: one build that can do both, its tests in memory and on PostgreSQL ----
if ($Quick -or $Accept) {
    $options = "-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl$postgres"
    if (-not (Build $latest $root "$build-quick" $options)) { Write-Host "error: the build failed"; exit 1 }
    $exe = Join-Path "$build-quick" "strata_tests.exe"
    if (-not (Test-Postgres "in memory" $exe "")) { $failed = $true }
    if ($database) { if (-not (Test-Postgres "on PostgreSQL" $exe $database)) { $failed = $true } }
    if (-not (Test-Late $exe)) { $failed = $true }
    if (-not $database) { Write-Host "on PostgreSQL: skipped (set STRATA_PG_ROOT and STRATA_TEST_POSTGRES)" }
    if ($failed) { exit 1 }
    exit 0
}

# ---- static analysis: the code read, not run, by two analyzers ----
if ($Analyze) {
    $options = "-DCMAKE_BUILD_TYPE=Release$postgres"
    # A warning stops either build (STRATA_WARNINGS_AS_ERRORS), an analyzer's too.
    if (Build $latest $root "$build-analyze" "$options -DCMAKE_CXX_COMPILER=cl -DSTRATA_ANALYZE=ON") { Write-Host "static analysis (cl): 0 findings" }
    else { Write-Host "static analysis (cl): failed"; $failed = $true }
    $tidy = Join-Path (Split-Path -Parent $clang) "clang-tidy.exe"
    if (-not (Test-Path $tidy)) { Write-Host "static analysis (clang-tidy): skipped (clang-tidy was not found)" }
    elseif (Build $latest $root "$build-analyze-clang" "$options `"-DCMAKE_CXX_COMPILER=$($clang -replace '\\', '/')`" `"-DCMAKE_C_COMPILER=$($clang -replace '\\', '/')`" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON") {
        & node (Join-Path $PSScriptRoot "tidy.mjs") $tidy "$build-analyze-clang" | ForEach-Object { Write-Host $_ }
        if ($LASTEXITCODE -ne 0) { $failed = $true }
    } else { Write-Host "every warning (clang-cl): failed"; $failed = $true }
    if ($failed) { exit 1 }
    exit 0
}

# ---- sanitizers: everything built with them, the whole suite run under them ----
if ($Sanitize) {
    $env:STRATA_TEST_SECONDS = "5400" # the longest, the stock sweeps in 4 parts, needed 1600 to over 2700 of processor time, by how busy the computer was (2026-12-29); now in 8
    $sets = @(@{ Name = "address sanitizer (cl)"; Dir = "$build-asan"; Compiler = "cl"; Kinds = "address"; Probes = @("heap") })
    if (Test-Path $clang) {
        $sets += @{ Name = "address + undefined (clang-cl)"; Dir = "$build-asan-clang"; Compiler = ($clang -replace '\\', '/'); Kinds = "address;undefined"; Probes = @("heap", "overflow") }
    } else {
        Write-Host "address + undefined (clang-cl): skipped (clang-cl was not found)"
    }
    foreach ($set in $sets) {
        $options = "-DCMAKE_BUILD_TYPE=RelWithDebInfo `"-DCMAKE_CXX_COMPILER=$($set.Compiler)`" `"-DCMAKE_C_COMPILER=$($set.Compiler)`" `"-DSTRATA_SANITIZE=$($set.Kinds)`""
        $dir = $set.Dir
        $options += $postgres
        $dir = "$dir-pg"
        if (-not (Build $latest $root $dir $options)) {
            Write-Host "error: the build with the $($set.Name) failed"
            $failed = $true
            continue
        }
        if (-not (Test-Postgres "$($set.Name), in memory" (Join-Path $dir "strata_tests.exe") "")) { $failed = $true }
        if ($database) { if (-not (Test-Postgres "$($set.Name), on PostgreSQL" (Join-Path $dir "strata_tests.exe") $database)) { $failed = $true } }
        $patterns = @{ heap = "AddressSanitizer: heap-buffer-overflow"; overflow = "runtime error: signed integer overflow" }
        foreach ($rule in $set.Probes) {
            if (-not (Probe $set.Name (Join-Path $dir "fixtures\strata_probe.exe") $rule $patterns[$rule])) { $failed = $true }
        }
    }
    if ($failed) { exit 1 }
    exit 0
}

# ---- the host and the sample apps: one build, its tests in memory and on PostgreSQL ----
$options = "-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl$postgres"
if ((Build $latest $root $build $options) -and (OpenSsl "the host" $build)) {
    $exe = Join-Path $build "strata_tests.exe"
    if (-not (Test-Postgres "in memory" $exe "")) { $failed = $true }
    if (-not (Test-Late $exe)) { $failed = $true }
    if ($database) { if (-not (Test-Postgres "on PostgreSQL" $exe $database)) { $failed = $true } }
    else { Write-Host "on PostgreSQL: skipped (set STRATA_PG_ROOT and STRATA_TEST_POSTGRES)" }
} else {
    Write-Host "error: the build failed"
    exit 1
}

# ---- the OpenSSL lookup keeps its order (tests/cmake/OpenSslLookup.cmake), tried with the OpenSSL just used ----
$include = Select-String -Path (Join-Path $build "CMakeCache.txt") -Pattern "^OPENSSL_INCLUDE_DIR:PATH=(.*)$" | Select-Object -First 1
$cmake = Join-Path $latest "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$lookup = @("-DROOT=$(Split-Path -Parent $include.Matches[0].Groups[1].Value)", "-DVCVARS=$(Join-Path $latest 'VC\Auxiliary\Build\vcvars64.bat')", "-DOUT=$build-openssl", "-P", (Join-Path $root "tests\cmake\OpenSslLookup.cmake"))
if (-not (Test "OpenSSL lookup" $cmake $lookup)) { $failed = $true }


# ---- apps from other compilers on this host: what the plain-C interface is for ----
if ($Cross) {
    $sets = @()
    if (Test-Path $clang) {
        $sets += @{ Name = "clang-cl, Release"; Dir = "clang"; Studio = $latest; Options = "-DCMAKE_BUILD_TYPE=Release `"-DCMAKE_CXX_COMPILER=$($clang -replace '\\', '/')`" `"-DCMAKE_C_COMPILER=$($clang -replace '\\', '/')`"" }
    }
    foreach ($other in $others) {
        $year = Split-Path -Leaf (Split-Path -Parent $other)
        $sets += @{ Name = "Visual Studio $year, Debug"; Dir = "vs$year"; Studio = $other; Options = "-DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=cl" }
    }
    if ($sets.Count -eq 0) { Write-Host "apps from other compilers: skipped (no other compiler was found)" }
    foreach ($set in $sets) {
        $base = Join-Path "$build-cross" $set.Dir
        if (Test-Path $base) { Remove-Item -Recurse -Force $base }
        $ok = $true
        foreach ($app in Get-ChildItem (Join-Path $root "apps") -Directory | Where-Object { Test-Path (Join-Path $_.FullName "CMakeLists.txt") }) {
            # The sample apps are Strata's own: a warning stops them under every compiler.
            $more = "`"-DSTRATA_ROOT=$($root -replace '\\', '/')`" `"-DSTRATA_APPS_OUT=$((Join-Path $base 'apps') -replace '\\', '/')`" -DSTRATA_WARNINGS_AS_ERRORS=ON"
            if (-not (Build $set.Studio $app.FullName (Join-Path $base $app.Name) "$($set.Options) $more")) {
                Write-Host "error: $($app.Name) does not build with $($set.Name)"
                $ok = $false
            }
        }
        if (-not $ok -or -not (Test "apps from $($set.Name)" (Join-Path $build "strata_tests.exe") @("--apps", (Join-Path $base "apps")))) { $failed = $true }
    }
}

# ---- fuzzing: the readers of outside text, under AddressSanitizer ----
if ($Fuzz -gt 0) {
    & (Join-Path $PSScriptRoot "fuzz.ps1") -Seconds $Fuzz
    if ($LASTEXITCODE -ne 0) { $failed = $true }
}

if ($failed) { exit 1 }
