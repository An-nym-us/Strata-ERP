# What the build scripts share (dot-sourced by test.ps1 and fuzz.ps1): where Visual Studio is,
# and building one folder with it. Sets $root, $build, $latest and $others.

$root = Split-Path -Parent $PSScriptRoot
$build = if ($env:STRATA_BUILD_DIR) { $env:STRATA_BUILD_DIR } else { Join-Path $root "build" }
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { Write-Host "error: Visual Studio was not found"; exit 1 }
# -all: one that was updated and waits for the computer to be started again counts too; its compiler works.
$latest = & $vswhere -all -latest -prerelease -products * -property installationPath
$others = @(& $vswhere -all -prerelease -products * -property installationPath | Where-Object { $_ -ne $latest })

# The compiler everything is built with: the newest that makes right programs (tools/toolset.mjs); tools/build.bat reads it.
if (-not $env:STRATA_TOOLSET) { $env:STRATA_TOOLSET = node (Join-Path $PSScriptRoot "toolset.mjs") }

# Configures (the first time) and builds $Source into $Out with one Visual Studio; prints the errors when it fails.
function Build([string]$Studio, [string]$Source, [string]$Out, [string]$Options) {
    $env:STRATA_CMAKE_ARGS = $Options
    $log = & (Join-Path $PSScriptRoot "build.bat") (Join-Path $Studio "VC\Auxiliary\Build\vcvars64.bat") $Source $Out 2>&1
    $built = $LASTEXITCODE -eq 0
    $log | Select-String -Pattern "^shown, not stopping" | ForEach-Object { Write-Host "  $($_.Line)" } # tools/shown.mjs
    if ($built) { return $true }
    # A line written to stderr comes as an error record; an empty one would print as its type name.
    $lines = @($log | ForEach-Object { if ($_ -is [System.Management.Automation.ErrorRecord]) { $_.Exception.Message } else { "$_" } })
    $from = $lines | Select-String -Pattern "^CMake Error" | Select-Object -First 1
    if ($from) { # the configure step stopped: its message spans several lines, all shown
        $lines[($from.LineNumber - 1)..([Math]::Min($lines.Count, $from.LineNumber + 15) - 1)] | ForEach-Object { Write-Host "  $_" }
    } else {
        # What stops the build first: thousands of warnings that are only shown may stand before it.
        $stops = @($lines | Select-String -Pattern "\berror\b|FAILED") # as a word: std::runtime_error in a warning that is only shown is none
        if ($stops.Count -eq 0) { $stops = @($lines | Select-String -Pattern "warning") }
        $stops | Select-Object -First 30 | ForEach-Object { Write-Host "  $($_.Line)" }
    }
    return $false
}
