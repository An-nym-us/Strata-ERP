# Runs the fuzz programs (tests/fuzz): every reader of outside text gets inputs grown from its seeds,
# under AddressSanitizer, at most 10 seconds and 2 GB per input, of 64 KB at most (a megabyte in a run of hours).
#
#   tools\fuzz.ps1 -Seconds 30          every target once for 30 seconds, side by side; fails on a find (test.ps1 -Fuzz). A slow
#                                       one gets longer turns until it has tried 100 inputs nobody kept before: a busy
#                                       computer takes longer, and "nothing found" is never said of almost nothing (541)
#   tools\fuzz.ps1 -Hours 8             keeps them running for hours on 8 threads; a target that finds something starts again
#   tools\fuzz.ps1 -Hours 8 -Jobs 4     on fewer threads: the targets take turns
#
# It builds into "<STRATA_BUILD_DIR>-fuzz" first (see studio.ps1). A target starts from tests/fuzz/seeds/<Key>,
# tests/fuzz/finds/<Key> and the apps' own files of its kind. A find (a crash, an exception that is not the reader's
# refusal, an input over the caps) is saved to tests/fuzz/finds/<Key>/: git keeps it and strata_tests replays it on
# every check from then on. What the runs grow is kept in tests/fuzz/corpus/<Key>/, which git ignores. The ids of the
# programs it started are in <build>-fuzz/fuzz-pids.txt, so a run can be stopped from outside.
[CmdletBinding()] # an option it does not know is refused, not taken for a run of everything
param([int]$Seconds = 0, [double]$Hours = 0, [int]$Jobs = 8)

. (Join-Path $PSScriptRoot "studio.ps1")
if ($Seconds -le 0 -and $Hours -le 0) { Write-Host "usage: tools\fuzz.ps1 -Seconds <n> | -Hours <n> [-Jobs <n>]"; exit 1 }
$out = "$build-fuzz"
# PostgreSQL's client, where it is, for the target that reads its answers (DatabaseAnswers); without it that target is left out.
$pg = if ($env:STRATA_PG_ROOT) { " `"-DPostgreSQL_ROOT=$($env:STRATA_PG_ROOT -replace '\\', '/')`"" } else { "" }
if ($env:STRATA_PG_ROOT) { $env:PATH = "$(Join-Path $env:STRATA_PG_ROOT 'bin');$env:PATH" } # its library, for every program then
if (-not (Build $latest $root $out "-DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_COMPILER=cl -DSTRATA_FUZZ=ON$pg")) {
    Write-Host "error: the fuzz build failed"
    exit 1
}
$fuzz = Join-Path $root "tests\fuzz"
$targets = @(Get-ChildItem (Join-Path $out "fuzz_*.exe") | ForEach-Object { $_.BaseName.Substring(5) } | Sort-Object)
if ($targets.Count -eq 0) { Write-Host "error: no fuzz program was built"; exit 1 }
# The apps' own files are seeds for the targets that read files of their kind.
$appSeeds = @{ DataXml = @("apps\*\data\*.xml", "apps\*\views\*.xml"); DataCsv = @("apps\*\data\*.csv"); Po = @("apps\*\i18n\*.po", "apps\*\i18n\*.pot") }
$deadline = if ($Hours -gt 0) { (Get-Date).AddHours($Hours) } else { $null }
$pids = Join-Path $out "fuzz-pids.txt"
Set-Content -Path $pids -Value @() -Encoding ascii

# Starts one target for `For` seconds; its output goes to <build>-fuzz/fuzz-<Key>.log.
function Start-Target([string]$Key, [int]$For) {
    $corpus = Join-Path $fuzz "corpus\$Key"
    $finds = Join-Path $fuzz "finds\$Key"
    New-Item -ItemType Directory -Force $corpus, $finds | Out-Null
    foreach ($pattern in $appSeeds[$Key]) {
        foreach ($file in Get-ChildItem (Join-Path $root $pattern) -ErrorAction SilentlyContinue) {
            $to = Join-Path $corpus "app-$($file.Directory.Parent.Name)-$($file.Name)"
            if (-not (Test-Path $to)) { Copy-Item $file.FullName $to }
        }
    }
    # A long run leaves the kept finds out: one not fixed yet would stop the target again as it starts (strata_tests replays them).
    $folders = @($corpus, (Join-Path $fuzz "seeds\$Key")) + $(if ($deadline) { @() } else { @($finds) }) | Where-Object { Test-Path $_ }
    # A long run grows inputs up to a megabyte, where what needs size shows (314); a short one keeps to 64 KB, to go far in little time.
    $longest = if ($deadline) { 1048576 } else { 65536 }
    # An input that takes this many seconds is a find. The mail targets speak to a pretended server over an encrypted connection, each
    # step of which may wait the few seconds of mail_patience: on a busy computer that came to ten with nothing wrong.
    $patience = if ($Key -like "*Mail*") { 60 } else { 10 }
    $arguments = @("-max_total_time=$For", "-timeout=$patience", "-rss_limit_mb=2048", "-malloc_limit_mb=1024", "-max_len=$longest", "-print_final_stats=1",
        "`"-artifact_prefix=$($finds -replace '\\', '/')/`"") + ($folders | ForEach-Object { "`"$_`"" })
    $log = Join-Path $out "fuzz-$Key.log"
    $process = Start-Process -FilePath (Join-Path $out "fuzz_$Key.exe") -ArgumentList $arguments -WorkingDirectory $out -NoNewWindow -PassThru -RedirectStandardError $log -RedirectStandardOutput "$log.out"
    $null = $process.Handle # keeps the exit code readable once it ends
    Add-Content -Path $pids -Value $process.Id -Encoding ascii
    return @{ Key = $Key; Process = $process; Log = $log }
}

$queue = [System.Collections.Queue]::new()
$targets | ForEach-Object { $queue.Enqueue($_) }
$running = @()
$found = @()
$findCount = @{} # how many times each target found something in this run
$ran = @{}       # the targets that had a turn
$tried = @{}     # how many inputs each made and tried, beside those it started from
$turns = @{}     # how many turns each had
$least = 100     # fewer than this is no answer
$mostTurns = 10
while ($true) {
    while ($running.Count -lt $Jobs -and $queue.Count -gt 0) {
        # A long run restarts each target at least every hour, so what it grew is merged and a find is looked at;
        # every 10 minutes at most when there are fewer threads than targets, so they all get turns.
        $turn = if ($Jobs -lt $targets.Count) { [Math]::Max(60, [Math]::Min(600, $Hours * 3600 * $Jobs / $targets.Count)) } else { 3600 }
        $for = if ($deadline) { [int][Math]::Min($turn, ($deadline - (Get-Date)).TotalSeconds) } else { [int][Math]::Min([Math]::Max($Seconds, 600), $Seconds * [Math]::Pow(2, [int]$turns[$queue.Peek()])) }
        if ($for -lt 5) { $queue.Clear(); break }
        $running += Start-Target $queue.Dequeue() $for
    }
    if ($running.Count -eq 0) { break }
    Start-Sleep -Seconds 1
    foreach ($run in @($running)) {
        if (-not $run.Process.HasExited) { continue }
        $running = @($running | Where-Object { $_.Key -ne $run.Key })
        $ran[$run.Key] = $true
        $run.Process.WaitForExit()
        $text = Get-Content $run.Log -ErrorAction SilentlyContinue
        $units = ($text | Select-String -Pattern "stat::number_of_executed_units: (\d+)" | Select-Object -Last 1)
        $kept = ($text | Select-String -Pattern "^#(\d+)\s+INITED" | Select-Object -First 1)
        $new = if ($units -and $kept) { [Math]::Max(0, [long]$units.Matches[0].Groups[1].Value - [long]$kept.Matches[0].Groups[1].Value) } else { 0 }
        $tried[$run.Key] = [long]$tried[$run.Key] + $new
        $turns[$run.Key] = 1 + [int]$turns[$run.Key]
        $done = if ($units) { "$($units.Matches[0].Groups[1].Value) inputs, $new of them new" } else { "no count" }
        if ($run.Process.ExitCode -ne 0) {
            $found += $run.Key
            $findCount[$run.Key] = 1 + [int]$findCount[$run.Key]
            $why = $text | Select-String -Pattern "strata fuzz: FOUND|ERROR: AddressSanitizer|ERROR: libFuzzer|SUMMARY:|deadly signal|uncaught" | Select-Object -First 3 | ForEach-Object { $_.Line.Trim() }
            $saved = $text | Select-String -Pattern "Test unit written to (.*)" | Select-Object -Last 1
            Write-Host "FIND in $($run.Key) ($done): $($why -join ' | ')"
            if ($saved) { Write-Host "  saved: $($saved.Matches[0].Groups[1].Value.Trim())" }
            Write-Host "  log: $($run.Log)"
        } elseif (-not $deadline -and $tried[$run.Key] -lt $least -and $turns[$run.Key] -lt $mostTurns) {
            Write-Host "fuzz $($run.Key): $done, too few yet: once more, for longer"
            $queue.Enqueue($run.Key)
        } else {
            Write-Host "fuzz $($run.Key): $done, nothing found"
        }
        # It starts again after a find; one that keeps finding (the same bug, most likely) rests until it is fixed.
        if ($deadline -and (Get-Date) -lt $deadline -and [int]$findCount[$run.Key] -lt 3) { $queue.Enqueue($run.Key) }
    }
}
if ($found.Count -gt 0) {
    Write-Host "fuzz: $($found.Count) find(s): $(($found | Sort-Object -Unique) -join ', ')"
    exit 1
}
$missed = @($targets | Where-Object { -not $ran[$_] })
if ($missed.Count -gt 0) {
    Write-Host "fuzz: error: no turn was left for $($missed -join ', ') (more time or threads)"
    exit 1
}
$few = @($targets | Where-Object { [long]$tried[$_] -lt $least })
if ($few.Count -gt 0) {
    Write-Host "fuzz: error: too few inputs tried to say anything of $(($few | ForEach-Object { "$_ ($([long]$tried[$_]))" }) -join ', ')"
    exit 1
}
Write-Host "fuzz: $($targets.Count) targets, nothing found, each in $least new inputs at the least"
