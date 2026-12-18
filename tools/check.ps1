#Requires -Version 7.2
# 7.2: earlier versions turn a native command's stderr into error records, which $ErrorActionPreference = 'Stop' makes
# end a stage that didn't fail (PSNativeCommandUseErrorActionPreference and the redirection fix came with 7.2).
<#
.SYNOPSIS
    The pre-merge check: builds and tests imlui the way a merge (and later the CI job) needs it to pass.

.DESCRIPTION
    Runs, in order, and stops at the first stage that fails:

      1. build      configure and build the clang-debug preset
      2. tests      every headless test (ctest --preset clang-debug-headless), the leak suite in its default mode and
                    the exit-time leak report included
      3. leak-long  the leak suite (label `leak`) again in long mode: IMLUI_LEAK_CYCLES cycles per scenario (skipped
                    with -Quick: the tests stage already ran it with its default cycles)
      4. asan       configure and build clang-asan, then its headless tests (ctest --preset clang-asan-headless)
      5. size       configure clang-ship, build the size probes alone (target imlui_size_probes: the library and
                    eleven small programs) and check them against the size budget (ctest -L size, tests/size/);
                    skipped with -NoSize
      6. release    with -Release only: configure and build clang-release (optimization can surface other warnings)
      7. lua-check  the Lua definitions and the repo's own Lua checked by lua-language-server (target lua_check)
      8. tidy       with -Tidy only: clang-tidy on every file (target tidy). A clang-tidy crash on a module is a known
                    upstream bug the target reports as a warning, not a failure (see docs/development.md); the stage
                    counts them, shows the count in the Note column, and fails above -TidyCrashLimit

    Prints each stage's time and a PASS / FAIL / SKIP table at the end, then the tests ctest didn't run (skipped by
    the test itself, GTEST_SKIP, or disabled), with their count and names. Exit code 0 when every stage that ran
    passed, 1 otherwise. Works from any folder: it runs in the repository that holds this script. Each stage's output
    is shown and also written to build/check/<stage>.log.

.PARAMETER Quick
    No leak-long stage: the leak suite runs once, with its default cycles (30 to 80 per scenario), in the tests stage.

.PARAMETER Long
    The leak suite's long mode with 4000 cycles per scenario.

.PARAMETER LeakCycles
    The leak suite's cycles per scenario, overriding -Quick (the leak-long stage then runs) and -Long.

.PARAMETER NoSize
    No size stage (a clang-ship build of the library: minutes the first time).

.PARAMETER Release
    Also build the clang-release preset.

.PARAMETER Tidy
    Also run clang-tidy (the tidy target).

.PARAMETER TidyCrashLimit
    The most files clang-tidy may crash on (each one unchecked) before the tidy stage fails: 20 by default. The known
    crash hits a few files of a build (2 of 406 in December 2026, up to 41 of 205 earlier); many more means the check
    barely ran.

.PARAMETER Jobs
    Tests run in parallel; the number of logical processors by default.

.EXAMPLE
    pwsh tools/check.ps1
    pwsh tools/check.ps1 -Quick
    pwsh tools/check.ps1 -Long -Tidy
    pwsh tools/check.ps1 -Release
    pwsh tools/check.ps1 -NoSize
#>
[CmdletBinding()]
param(
    [switch]$Quick,
    [switch]$Long,
    [int]$LeakCycles = 0,
    [switch]$NoSize,
    [switch]$Release,
    [switch]$Tidy,
    [int]$TidyCrashLimit = 20,
    [int]$Jobs = [Environment]::ProcessorCount
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$logDir = Join-Path $root 'build/check'
New-Item -ItemType Directory -Force $logDir | Out-Null

# -Quick skips the long mode, unless cycles are given.
$skipLeakLong = $Quick -and $LeakCycles -le 0 -and -not $Long
if ($LeakCycles -le 0) {
    $LeakCycles = if ($Long) { 4000 } elseif ($Quick) { 0 } else { 1200 }
}

$results = [System.Collections.Generic.List[object]]::new()
$notRun = [System.Collections.Generic.List[object]]::new() # the tests ctest didn't run, per stage
$failed = $false

function Format-Duration([TimeSpan]$t) {
    if ($t.TotalMinutes -ge 1) { return '{0}m {1:00}s' -f [int][math]::Floor($t.TotalMinutes), $t.Seconds }
    return '{0:0.0}s' -f $t.TotalSeconds
}

# Runs one stage: each command in turn (a script block running a native command), until one fails. Skipped when an
# earlier stage failed, or with $skipReason.
function Invoke-Stage([string]$name, [scriptblock[]]$commands, [string]$skipReason = '') {
    if ($script:failed) {
        $script:results.Add([pscustomobject]@{ Stage = $name; Result = 'SKIP'; Time = ''; Note = 'an earlier stage failed' })
        return
    }
    if ($skipReason) {
        Write-Host "`n=== ${name}: skipped ($skipReason)" -ForegroundColor Yellow
        $script:results.Add([pscustomobject]@{ Stage = $name; Result = 'SKIP'; Time = ''; Note = $skipReason })
        return
    }
    Write-Host "`n=== $name" -ForegroundColor Cyan
    $log = Join-Path $script:logDir "$name.log"
    Remove-Item $log -ErrorAction SilentlyContinue
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $note = ''
    $ok = $true
    Push-Location $script:root
    try {
        foreach ($command in $commands) {
            Write-Host "> $($command.ToString().Trim())" -ForegroundColor DarkGray
            & $command 2>&1 | Tee-Object -FilePath $log -Append | Out-Host
            if ($LASTEXITCODE -ne 0) {
                $ok = $false
                $note = "exit code $LASTEXITCODE, see $log"
                break
            }
        }
    } catch {
        $ok = $false
        $note = "$_"
    } finally {
        Pop-Location
    }
    $watch.Stop()
    $time = Format-Duration $watch.Elapsed
    # ctest ends with "The following tests did not run:" and a line per test: "  12 - Suite.Name (Skipped)" (the
    # test called GTEST_SKIP) or "(Disabled)" (a DISABLED_ test, or the DISABLED property).
    if (Test-Path $log) {
        foreach ($line in Get-Content $log) {
            if ($line -match '^\s*\d+\s+-\s+(.+?)\s+\((Skipped|Disabled)\)\s*$') {
                $script:notRun.Add([pscustomobject]@{ Stage = $name; Test = $Matches[1]; Why = $Matches[2] })
            }
        }
    }
    if ($ok) {
        Write-Host "=== ${name}: PASS ($time)" -ForegroundColor Green
    } else {
        Write-Host "=== ${name}: FAIL ($time): $note" -ForegroundColor Red
        $script:failed = $true
    }
    $script:results.Add([pscustomobject]@{ Stage = $name; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Time = $time; Note = $note })
}

$total = [Diagnostics.Stopwatch]::StartNew()

Invoke-Stage 'build' @(
    { cmake --preset clang-debug },
    { cmake --build --preset clang-debug }
)
Invoke-Stage 'tests' @(
    { ctest --preset clang-debug-headless -j $Jobs }
)
$leakNote = if ($skipLeakLong) { 'no long leak run' } elseif ($LeakCycles -gt 0) { "IMLUI_LEAK_CYCLES=$LeakCycles" } else { 'default cycles' }
Invoke-Stage 'leak-long' -skipReason $(if ($skipLeakLong) { '-Quick: the tests stage ran the leak suite' } else { '' }) -commands @(
    {
        $previous = $env:IMLUI_LEAK_CYCLES
        try {
            if ($LeakCycles -gt 0) { $env:IMLUI_LEAK_CYCLES = "$LeakCycles" }
            Write-Host "leak suite: $leakNote"
            ctest --preset clang-debug-headless -L leak -j $Jobs
        } finally {
            $env:IMLUI_LEAK_CYCLES = $previous
        }
    }
)
Invoke-Stage 'asan' @(
    { cmake --preset clang-asan },
    { cmake --build --preset clang-asan },
    { ctest --preset clang-asan-headless -j $Jobs }
)
Invoke-Stage 'size' -skipReason $(if ($NoSize) { '-NoSize' } else { '' }) -commands @(
    { cmake --preset clang-ship },
    { cmake --build --preset clang-ship --target imlui_size_probes },
    { ctest --preset clang-ship -L size -V }
)
if ($Release) {
    Invoke-Stage 'release' @(
        { cmake --preset clang-release },
        { cmake --build --preset clang-release }
    )
}
$luaServer = Get-Command lua-language-server -ErrorAction SilentlyContinue
Invoke-Stage 'lua-check' @(
    { cmake --build build/clang-debug --target lua_check }
) $(if (-not $luaServer) { 'lua-language-server not on PATH' } else { '' })
if ($Tidy) {
    $clangTidy = Get-Command clang-tidy -ErrorAction SilentlyContinue
    Invoke-Stage 'tidy' @(
        { cmake --build build/clang-debug --target tidy }
    ) $(if (-not $clangTidy) { 'clang-tidy not on PATH' } else { '' })
    # A crash passes the target (cmake/ImluiTidyFile.cmake warns "clang-tidy crashed on <file> ..." and goes on), so
    # count them here: a few are the known bug, many mean most files weren't checked.
    $tidyResult = $results[$results.Count - 1]
    $tidyLog = Join-Path $logDir 'tidy.log'
    if ($tidyResult.Result -ne 'SKIP' -and (Test-Path $tidyLog)) {
        $crashes = @(Select-String -Path $tidyLog -Pattern 'clang-tidy crashed on' -SimpleMatch).Count
        $checked = @(Select-String -Path $tidyLog -Pattern '^\[\d+/\d+\] clang-tidy ').Count
        $crashNote = "$crashes of $checked files crashed clang-tidy (limit $TidyCrashLimit)"
        $tidyResult.Note = (@($tidyResult.Note, $crashNote) | Where-Object { $_ }) -join '; '
        if ($tidyResult.Result -eq 'PASS' -and $crashes -gt $TidyCrashLimit) {
            $tidyResult.Result = 'FAIL'
            $failed = $true
            Write-Host "=== tidy: FAIL: $crashNote, see $tidyLog" -ForegroundColor Red
        } elseif ($crashes) {
            Write-Host "=== tidy: $crashNote" -ForegroundColor Yellow
        }
    }
}

$total.Stop()
Write-Host ''
Write-Host "imlui check ($leakNote$(if ($Release) { ', release' })$(if ($Tidy) { ', tidy' })): $(Format-Duration $total.Elapsed) in all"
$results | Format-Table -AutoSize Stage, Result, Time, Note | Out-Host
foreach ($why in 'Skipped', 'Disabled') {
    $tests = @($notRun | Where-Object Why -EQ $why)
    if ($tests.Count -eq 0) { continue }
    Write-Host "$($why.ToLower()) tests: $($tests.Count)" -ForegroundColor Yellow
    $tests | ForEach-Object { Write-Host "  [$($_.Stage)] $($_.Test)" }
}
if ($notRun.Count -eq 0) { Write-Host 'skipped tests: 0' }
if ($failed) {
    Write-Host 'FAIL' -ForegroundColor Red
    exit 1
}
Write-Host 'PASS' -ForegroundColor Green
exit 0
