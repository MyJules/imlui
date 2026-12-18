#Requires -Version 7.2
# 7.2: earlier versions turn a native command's stderr into error records, which $ErrorActionPreference = 'Stop' makes
# end a stage that didn't fail (PSNativeCommandUseErrorActionPreference and the redirection fix came with 7.2).
<#
.SYNOPSIS
    The pre-merge check: builds and tests imlui the way a merge (and the CI jobs, Windows and Linux) needs it to pass.

.DESCRIPTION
    Runs, in order, and stops at the first stage that fails (the presets named are Windows'; on Linux, in brackets):

      1. build      configure and build the clang-debug preset [clang-linux-debug]
      2. tests      every headless test (ctest --preset clang-debug-headless [clang-linux-debug-headless]), the leak
                    suite in its default mode and the exit-time leak report included
      3. leak-long  the leak suite (label `leak`) again in long mode: IMLUI_LEAK_CYCLES cycles per scenario (skipped
                    with -Quick: the tests stage already ran it with its default cycles)
      4. asan       configure and build clang-asan [clang-linux-asan, with LeakSanitizer], then its headless tests
                    (ctest --preset clang-asan-headless [clang-linux-asan-headless])
      5. size       configure clang-ship [clang-linux-ship], build the size probes alone (target imlui_size_probes:
                    the library and thirteen small programs) and check them against the size budget (ctest -L size,
                    tests/size/: a toolchain without an entry skips the test and prints the entry to add); skipped
                    with -NoSize
      6. release    with -Release only: configure and build clang-release [clang-linux-ship, the Linux Release
                    preset] (optimization can surface other warnings)
      7. lua-check  the Lua definitions and the repo's own Lua checked by lua-language-server (target lua_check)
      8. tidy       with -Tidy only: clang-tidy on every file (target tidy). A clang-tidy crash on a module is a known
                    upstream bug the target reports as a warning, not a failure (see docs/development.md); the stage
                    counts them, shows the count in the Note column, and fails above -TidyCrashLimit [skipped on
                    Linux: the Windows check runs it on the same sources]

    On Linux the configures also get an RPATH to the toolchain's libc++ (CMAKE_BUILD_RPATH, from clang++
    -stdlib=libc++ -print-file-name=libc++.so): the executables need its libc++.so.1, which a system libc++ of an
    older version could miss symbols of.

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
    Also build the clang-release preset (clang-linux-ship on Linux).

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

# The platform's presets, chosen once: every stage below names them through $presets. $notHere: the stages that don't
# apply on this platform, with the reason the table shows.
$configureArgs = @()
$notHere = @{}
if ($IsWindows) {
    $presets = @{
        debug = 'clang-debug'; debugTests = 'clang-debug-headless'; asan = 'clang-asan'; asanTests = 'clang-asan-headless'
        ship = 'clang-ship'; release = 'clang-release'
    }
} elseif ($IsLinux) {
    $presets = @{
        debug = 'clang-linux-debug'; debugTests = 'clang-linux-debug-headless'
        asan = 'clang-linux-asan'; asanTests = 'clang-linux-asan-headless'
        # No clang-linux-release: the ship preset is Linux's Release build (libc++ linked in, so no RPATH either).
        ship = 'clang-linux-ship'; release = 'clang-linux-ship'
    }
    # Quoted: PowerShell would pass an unquoted -x=a.b as two arguments, -x=a and .b.
    $libcxx = if (Get-Command clang++ -ErrorAction SilentlyContinue) { clang++ -stdlib=libc++ '-print-file-name=libc++.so' }
    if ($libcxx -and [IO.Path]::IsPathRooted($libcxx)) { $configureArgs = @("-DCMAKE_BUILD_RPATH=$(Split-Path $libcxx)") }
    $notHere.tidy = 'Linux: the Windows check runs clang-tidy'
} else {
    throw 'tools/check.ps1 runs on Windows and Linux'
}
$debugDir = "build/$($presets.debug)"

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
            # Shown with the platform's values: the preset names, the configure arguments and the debug build's folder.
            $shown = $command.ToString().Trim() -replace '\$presets\.(\w+)', { $script:presets[$_.Groups[1].Value] }
            $shown = $shown -replace ' ?@configureArgs', $(if ($script:configureArgs) { " $($script:configureArgs)" } else { '' })
            $shown = $shown -replace '\$debugDir', $script:debugDir
            Write-Host "> $shown" -ForegroundColor DarkGray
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
    { cmake --preset $presets.debug @configureArgs },
    { cmake --build --preset $presets.debug }
)
Invoke-Stage 'tests' @(
    { ctest --preset $presets.debugTests -j $Jobs }
)
$leakNote = if ($skipLeakLong) { 'no long leak run' } elseif ($LeakCycles -gt 0) { "IMLUI_LEAK_CYCLES=$LeakCycles" } else { 'default cycles' }
Invoke-Stage 'leak-long' -skipReason $(if ($skipLeakLong) { '-Quick: the tests stage ran the leak suite' } else { '' }) -commands @(
    {
        $previous = $env:IMLUI_LEAK_CYCLES
        try {
            if ($LeakCycles -gt 0) { $env:IMLUI_LEAK_CYCLES = "$LeakCycles" }
            Write-Host "leak suite: $leakNote"
            ctest --preset $presets.debugTests -L leak -j $Jobs
        } finally {
            $env:IMLUI_LEAK_CYCLES = $previous
        }
    }
)
Invoke-Stage 'asan' @(
    { cmake --preset $presets.asan @configureArgs },
    { cmake --build --preset $presets.asan },
    { ctest --preset $presets.asanTests -j $Jobs }
)
Invoke-Stage 'size' -skipReason $(if ($NoSize) { '-NoSize' } else { "$($notHere.size)" }) -commands @(
    { cmake --preset $presets.ship },
    { cmake --build --preset $presets.ship --target imlui_size_probes },
    { ctest --preset $presets.ship -L size -V }
)
if ($Release) {
    Invoke-Stage 'release' -skipReason "$($notHere.release)" -commands @(
        { cmake --preset $presets.release },
        { cmake --build --preset $presets.release }
    )
}
$luaServer = Get-Command lua-language-server -ErrorAction SilentlyContinue
Invoke-Stage 'lua-check' @(
    { cmake --build $debugDir --target lua_check }
) $(if (-not $luaServer) { 'lua-language-server not on PATH' } else { '' })
if ($Tidy) {
    $clangTidy = Get-Command clang-tidy -ErrorAction SilentlyContinue
    Invoke-Stage 'tidy' @(
        { cmake --build $debugDir --target tidy }
    ) $(if ($notHere.tidy) { $notHere.tidy } elseif (-not $clangTidy) { 'clang-tidy not on PATH' } else { '' })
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
