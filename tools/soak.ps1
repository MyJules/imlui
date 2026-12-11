#Requires -Version 7.2
# 7.2: earlier versions turn a native command's stderr into error records, which $ErrorActionPreference = 'Stop' makes
# fatal.
<#
.SYNOPSIS
    Soak test of an imlui app: runs it in its soak mode for a while, then checks that no memory counter keeps growing.

.DESCRIPTION
    Starts the app with its soak environment (for example IMLUI_STEAM_SELFTEST=soak), captures its log, and parses
    the lines its soak loop logs once per round:

        soak: cycle=12, t=431.2, privateBytes=..., privateWS=..., elements=..., luaHeap=..., cache.image.cache=...

    (one name=value pair per native.memoryStats() counter, see imlui's docs/development.md, "Soak tests"). After the
    run (or with -Log, on a log written before) it drops the warm-up and fits a least-squares line through each
    counter's samples:

      - heapBytes (the bytes allocated in the process's heaps: what imlui, ImGui, Lua, SDL and the libraries hold,
        apart from fragmentation) fails above -HeapMBPerHour (default 1 MB an hour);
      - privateBytes and privateWS (the process's private bytes and private working set) fail above -MemoryMBPerHour:
        1 MB an hour by default, 8 MB an hour when heapBytes is sampled (what grows outside the heaps is mostly the
        graphics driver's: 0.3 to 5 MB an hour measured, more with OpenGL);
      - luaHeap (after a full collection) fails above -LuaKBPerHour (default 256 KB an hour);
      - none of these three fails on less than an absolute floor over the window: -GrowthFloorKB (256 KB) for heapBytes
        and luaHeap, -MemoryFloorMB (2 MB) for privateBytes and privateWS. A short run's slope is mostly noise (a
        5-minute window turns 30 KB of noise into 360 KB an hour); the floor keeps it from failing on that. A window
        shorter than 20 minutes after the warm-up is reported as too short for a verdict on slow growth;
      - every other counter (elements, ScriptObjects, ImGui windows, tables, storage, textures, Lua registry refs,
        each registered cache's entries and bytes, the image cache) fails when its line rises by more than
        max(-CountTolerance, -RelativeTolerance x its median) over the window after the warm-up and its last quarter's
        median is above its first quarter's and its last quarter reaches a new high: a count that keeps rising, not one
        that wobbles or a sawtooth.

    An [error] or [critical] line in the app's log fails the run too, unless -AllowErrors.

    Writes samples.csv, report.md and chart.html (each key counter over time, the warm-up shaded) into -OutDir, prints
    the report and exits 0 when every counter passed, 1 when one failed, the app crashed, logged an error or logged no
    sample.

.EXAMPLE
    pwsh tools/soak.ps1 -Exe ../imlui-steam -Release -Env @{ IMLUI_STEAM_SELFTEST = 'soak' } -Minutes 60 -Renderer gpu

.EXAMPLE
    pwsh tools/soak.ps1 -Exe ../imlui-studio/build/clang-release/bin/imlui_studio.exe -Env @{ IMLUI_STUDIO_SELFTEST = 'soak' } -Minutes 5

.EXAMPLE
    pwsh tools/soak.ps1 -Log build/soak/imlui_steam-gpu-20261201-0400/app.log    # analyse a run again
#>
[CmdletBinding()]
param(
    # The app's executable, or its repository folder (then build/clang-release/bin/*.exe with -Release, else
    # build/clang-debug/bin/*.exe).
    [string]$Exe,
    # Environment variables for the app: its soak mode switch and anything else. A hashtable, or 'NAME=value;...'
    # (from `pwsh -File`, which can't pass a hashtable).
    [object]$Env = @{},
    # How long to run.
    [double]$Minutes = 30,
    # IMLUI_RENDERER for the app: opengl, gpu, ... (none: the app's own choice).
    [string]$Renderer = '',
    # With a repository folder as -Exe: the clang-release build.
    [switch]$Release,
    # The warm-up dropped before the trend: by default 10% of the run, at least min(5 minutes, 30% of the run).
    [double]$WarmupMinutes = -1,
    # Where the log, the CSV and the report go (default build/soak/<exe>-<renderer>-<time>/ under imlui).
    [string]$OutDir = '',
    # Analyse this log instead of running an app.
    [string]$Log = '',
    # Growth allowed to the process's private bytes and private working set: 1 MB an hour, or 8 MB an hour when the app
    # logs heapBytes (then the heaps are held to -HeapMBPerHour, and what grows outside them is the graphics driver's
    # and the OS's: measured 0.3 to 5 MB an hour, more with OpenGL).
    [double]$MemoryMBPerHour = -1,
    # Growth allowed to heapBytes, the bytes allocated in the process's heaps (imlui, ImGui, Lua, SDL, ...).
    [double]$HeapMBPerHour = 1,
    [double]$LuaKBPerHour = 256,
    # The growth over the window below which heapBytes and luaHeap never fail, whatever their slope.
    [double]$GrowthFloorKB = 256,
    # The same for privateBytes and privateWS.
    [double]$MemoryFloorMB = 2,
    [double]$CountTolerance = 2,
    [double]$RelativeTolerance = 0.02,
    # Counters left out of the check (still in the CSV and the chart), as wildcard patterns.
    [string[]]$Ignore = @(),
    # Pass a run whose app logged [error] or [critical] lines (they are still counted and listed in the report).
    [switch]$AllowErrors
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# --- Run the app -------------------------------------------------------------------------------------------------

$crashed = $false
$exitCode = $null
if ($Log) {
    $Log = (Resolve-Path $Log).Path
    if (-not $OutDir) { $OutDir = Split-Path -Parent $Log }
    New-Item -ItemType Directory -Force $OutDir | Out-Null
} else {
    if (-not $Exe) { throw 'Give -Exe <app.exe or app folder>, or -Log <log> to analyse.' }
    $Exe = (Resolve-Path $Exe).Path
    if (Test-Path $Exe -PathType Container) {
        $preset = if ($Release) { 'clang-release' } else { 'clang-debug' }
        $found = @(Get-ChildItem (Join-Path $Exe "build/$preset/bin") -Filter *.exe -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -notmatch 'test|^imlui_(rc|pack).exe$' })
        if ($found.Count -ne 1) { throw "Expected one app in $Exe/build/$preset/bin, found $($found.Count)" }
        $Exe = $found[0].FullName
    }
    $name = [IO.Path]::GetFileNameWithoutExtension($Exe)
    if (-not $OutDir) {
        $tag = if ($Renderer) { $Renderer } else { 'default' }
        $OutDir = Join-Path $root ("build/soak/{0}-{1}-{2}" -f $name, $tag, (Get-Date -Format 'yyyyMMdd-HHmm'))
    }
    New-Item -ItemType Directory -Force $OutDir | Out-Null
    $OutDir = (Resolve-Path $OutDir).Path
    $Log = Join-Path $OutDir 'app.log'          # imlui logs to stderr
    $outLog = Join-Path $OutDir 'app.out.log'   # and the app's stdout, in case it prints there

    $vars = @{}
    if ($Env -is [hashtable]) {
        $vars += $Env
    } else {
        foreach ($pair in ([string]$Env).Split(';', [StringSplitOptions]::RemoveEmptyEntries)) {
            $kv = $pair.Split('=', 2)
            $vars[$kv[0].Trim()] = if ($kv.Count -eq 2) { $kv[1] } else { '' }
        }
    }
    if ($Renderer) { $vars['IMLUI_RENDERER'] = $Renderer }
    if (-not $vars.ContainsKey('IMLUI_STORAGE_DIR')) {
        # A scratch folder: the app's own settings stay as they are.
        $storage = Join-Path $OutDir 'storage'
        New-Item -ItemType Directory -Force $storage | Out-Null
        $vars['IMLUI_STORAGE_DIR'] = $storage
    }

    $saved = @{}
    foreach ($k in $vars.Keys) {
        $saved[$k] = [Environment]::GetEnvironmentVariable($k)
        [Environment]::SetEnvironmentVariable($k, [string]$vars[$k])
    }
    try {
        $proc = Start-Process -FilePath $Exe -WorkingDirectory (Split-Path -Parent $Exe) -PassThru `
            -RedirectStandardOutput $outLog -RedirectStandardError $Log
    } finally {
        foreach ($k in $saved.Keys) { [Environment]::SetEnvironmentVariable($k, $saved[$k]) }
    }
    $envText = ($vars.GetEnumerator() | Sort-Object Name | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ' '
    Write-Host "soak: $name (pid $($proc.Id)) for $Minutes min, $envText"
    Write-Host "soak: log $Log"

    $deadline = (Get-Date).AddMinutes($Minutes)
    $lastNote = Get-Date
    while ((Get-Date) -lt $deadline) {
        if ($proc.WaitForExit(5000)) { break }
        if (((Get-Date) - $lastNote).TotalMinutes -ge 10) {
            $lastNote = Get-Date
            $n = @(Select-String -Path $Log, $outLog -Pattern 'soak: cycle=' -SimpleMatch -ErrorAction SilentlyContinue).Count
            Write-Host ("soak: {0:N0} min left, {1} samples" -f ($deadline - (Get-Date)).TotalMinutes, $n)
        }
    }
    if ($proc.HasExited) {
        $exitCode = $proc.ExitCode
        $crashed = $true # a soak loop runs forever: an exit before the time is up is a failure
        Write-Host "soak: the app exited early with code $exitCode"
    } else {
        Stop-Process -Id $proc.Id -Force
        $proc.WaitForExit(10000) | Out-Null
    }
}

# --- Parse -------------------------------------------------------------------------------------------------------

$samples = [System.Collections.Generic.List[hashtable]]::new()
$names = [System.Collections.Generic.List[string]]::new()
$seen = @{}
$warnings = [System.Collections.Generic.List[string]]::new()
$errors = [System.Collections.Generic.List[string]]::new()
$logFiles = @($Log) + @(Join-Path (Split-Path -Parent $Log) 'app.out.log' | Where-Object { (Test-Path $_) -and $_ -ne $Log })
foreach ($line in ($logFiles | ForEach-Object { [IO.File]::ReadLines($_) })) {
    $i = $line.IndexOf('soak: cycle=')
    if ($i -ge 0) {
        $row = @{}
        foreach ($pair in $line.Substring($i + 6).Split(', ')) {
            $kv = $pair.Split('=', 2)
            if ($kv.Count -ne 2) { continue }
            $v = 0.0
            if (-not [double]::TryParse($kv[1], [Globalization.NumberStyles]::Float,
                    [Globalization.CultureInfo]::InvariantCulture, [ref]$v)) { continue }
            $row[$kv[0]] = $v
            if (-not $seen.ContainsKey($kv[0])) { $seen[$kv[0]] = $true; $names.Add($kv[0]) }
        }
        $samples.Add($row)
    } elseif ($line -match '\[(error|critical)\]') {
        $errors.Add($line)
    } elseif ($line -match '\[warn(ing)?\]') {
        $warnings.Add($line)
    }
}

# --- CSV ---------------------------------------------------------------------------------------------------------

$csv = Join-Path $OutDir 'samples.csv'
$inv = [Globalization.CultureInfo]::InvariantCulture
$sb = [Text.StringBuilder]::new()
[void]$sb.AppendLine(($names -join ','))
foreach ($s in $samples) {
    [void]$sb.AppendLine((($names | ForEach-Object { if ($s.ContainsKey($_)) { $s[$_].ToString($inv) } else { '' } }) -join ','))
}
[IO.File]::WriteAllText($csv, $sb.ToString())

# --- Trend -------------------------------------------------------------------------------------------------------

function Get-Median([double[]]$v) {
    if ($v.Count -eq 0) { return 0 }
    $s = $v | Sort-Object
    if ($s.Count % 2) { return [double]$s[[int](($s.Count - 1) / 2)] }
    return ([double]$s[$s.Count / 2 - 1] + [double]$s[$s.Count / 2]) / 2
}

function Format-Value([string]$name, [double]$v) {
    if ($name -match 'Bytes|^privateWS$|^luaHeap$') {
        if ([math]::Abs($v) -ge 1MB) { return ('{0:N2} MB' -f ($v / 1MB)) }
        if ([math]::Abs($v) -ge 1KB) { return ('{0:N1} KB' -f ($v / 1KB)) }
        return ('{0:N0} B' -f $v)
    }
    return ('{0:N2}' -f $v).TrimEnd('0').TrimEnd('.')
}

$skip = @('cycle', 't', 'frame')
$duration = if ($samples.Count) { [double]$samples[$samples.Count - 1]['t'] } else { 0 }
$warmup = if ($WarmupMinutes -ge 0) { $WarmupMinutes * 60 } else {
    [math]::Max(0.1 * $duration, [math]::Min(300, 0.3 * $duration))
}
$after = @($samples | Where-Object { $_['t'] -ge $warmup })
if ($MemoryMBPerHour -lt 0) { $MemoryMBPerHour = if ($seen.ContainsKey('heapBytes')) { 8 } else { 1 } }
$results = [System.Collections.Generic.List[object]]::new()
$failed = $false
$problems = [System.Collections.Generic.List[string]]::new()
if ($crashed) { $failed = $true; $problems.Add("the app exited before the time was up (exit code $exitCode)") }
if ($after.Count -lt 5) {
    $failed = $true
    $problems.Add("only $($after.Count) samples after the warm-up (of $($samples.Count)): too few for a trend")
}
if ($errors.Count -and -not $AllowErrors) {
    $failed = $true
    $problems.Add("the app logged $($errors.Count) [error] or [critical] lines (-AllowErrors to pass anyway)")
}
# Under 20 minutes after the warm-up, a slope says little about slow growth: the floors keep noise from failing it, and
# the report says the run was too short for a verdict on a slow leak.
$windowMinutes = if ($after.Count) { ($after[$after.Count - 1]['t'] - $after[0]['t']) / 60 } else { 0 }
$tooShort = $windowMinutes -lt 20

foreach ($n in $names) {
    if ($skip -contains $n -or $n -like 'cacheLimit.*' -or $n -like 'cacheBytesLimit.*' -or $after.Count -lt 5) { continue }
    $pts = @($after | Where-Object { $_.ContainsKey($n) })
    if ($pts.Count -lt 5) { continue }
    $xs = [double[]]@($pts | ForEach-Object { $_['t'] / 3600.0 }) # hours
    $ys = [double[]]@($pts | ForEach-Object { $_[$n] })
    $mx = ($xs | Measure-Object -Average).Average
    $my = ($ys | Measure-Object -Average).Average
    $sxx = 0.0; $sxy = 0.0
    for ($k = 0; $k -lt $xs.Count; $k++) { $sxx += ($xs[$k] - $mx) * ($xs[$k] - $mx); $sxy += ($xs[$k] - $mx) * ($ys[$k] - $my) }
    $slope = if ($sxx -gt 0) { $sxy / $sxx } else { 0 } # per hour
    $span = $xs[$xs.Count - 1] - $xs[0]
    $growth = $slope * $span
    $q = [math]::Max(1, [int][math]::Floor($ys.Count / 4))
    $firstQ = Get-Median ($ys[0..($q - 1)])
    $lastQ = Get-Median ($ys[($ys.Count - $q)..($ys.Count - 1)])
    $median = Get-Median $ys

    $ignored = @($Ignore | Where-Object { $n -like $_ }).Count -gt 0
    if ($n -eq 'privateBytes' -or $n -eq 'privateWS') {
        $limit = "$MemoryMBPerHour MB/h, +$MemoryFloorMB MB at least"
        $fail = $growth -gt [math]::Max($MemoryMBPerHour * 1MB * $span, $MemoryFloorMB * 1MB)
    } elseif ($n -eq 'heapBytes') {
        $limit = "$HeapMBPerHour MB/h, +$GrowthFloorKB KB at least"
        $fail = $growth -gt [math]::Max($HeapMBPerHour * 1MB * $span, $GrowthFloorKB * 1KB)
    } elseif ($n -eq 'luaHeap') {
        $limit = "$LuaKBPerHour KB/h, +$GrowthFloorKB KB at least"
        $fail = $growth -gt [math]::Max($LuaKBPerHour * 1KB * $span, $GrowthFloorKB * 1KB)
    } elseif (($n -match '^cache\.(.+)$' -and $seen.ContainsKey("cacheLimit.$($Matches[1])")) -or
              ($n -match '^cacheBytes\.(.+)$' -and $seen.ContainsKey("cacheBytesLimit.$($Matches[1])"))) {
        # A store with a hard bound (cap, LRU, budget): filling up to it is what it's for; past it is a failure.
        $bound = $(if ($n -like 'cacheBytes.*') { "cacheBytesLimit.$($Matches[1])" } else { "cacheLimit.$($Matches[1])" })
        $cap = ($pts | ForEach-Object { $_[$bound] } | Measure-Object -Maximum).Maximum
        $limit = '<= ' + (Format-Value $n $cap) + ' (its bound)'
        $fail = ($ys | Measure-Object -Maximum).Maximum -gt $cap
    } else {
        $tol = [math]::Max($CountTolerance, $RelativeTolerance * [math]::Abs($median))
        $limit = '+' + (Format-Value $n $tol) + ' over the run'
        # And a new high at the end: a store swept when it doubles (a sawtooth) or one that wobbles between two
        # states keeps its highs from the first half.
        $h = [math]::Max(1, [int][math]::Floor($ys.Count / 2))
        $firstHalfMax = ($ys[0..($h - 1)] | Measure-Object -Maximum).Maximum
        $lastQMax = ($ys[($ys.Count - $q)..($ys.Count - 1)] | Measure-Object -Maximum).Maximum
        $fail = $growth -gt $tol -and $lastQ -gt $firstQ -and $lastQMax -gt $firstHalfMax
    }
    if ($ignored) { $fail = $false; $limit = 'ignored' }
    if ($fail) { $failed = $true; $problems.Add("$n grows: $(Format-Value $n $slope)/h ($(Format-Value $n $ys[0]) -> $(Format-Value $n $ys[$ys.Count - 1]))") }
    $results.Add([pscustomobject]@{
        Counter = $n; Start = $ys[0]; End = $ys[$ys.Count - 1]; Min = ($ys | Measure-Object -Minimum).Minimum
        Max = ($ys | Measure-Object -Maximum).Maximum; SlopePerHour = $slope; Growth = $growth; Limit = $limit
        Verdict = if ($fail) { 'FAIL' } elseif ($ignored) { 'ignored' } else { 'ok' }
    })
}

# --- Report ------------------------------------------------------------------------------------------------------

$key = @('privateBytes', 'privateWS', 'heapBytes', 'luaHeap', 'luaRefs', 'elements', 'scriptObjects', 'imguiWindows', 'imguiTables',
    'imguiStorage', 'imguiTextures', 'bakedFonts', 'fontAtlasBytes', 'imageBytes', 'imageEntries', 'imageTextures')
$first = if ($samples.Count) { $samples[0] } else { @{} }
$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add("# Soak report: $(Split-Path -Leaf $OutDir)")
$lines.Add('')
$lines.Add("- Verdict: **$(if ($failed) { 'FAIL' } else { 'PASS' })**$(if ($tooShort) { (' (too short for a verdict on slow growth: {0:N1} min after the warm-up, under 20)' -f $windowMinutes) })")
$lines.Add(("- Duration: {0:N1} min, {1} samples ({2} after a {3:N1} min warm-up), {4} rounds" -f ($duration / 60),
    $samples.Count, $after.Count, ($warmup / 60), $(if ($samples.Count) { $samples[$samples.Count - 1]['cycle'] } else { 0 })))
if ($envText) { $lines.Add("- Environment: $envText") }
$lines.Add("- Log: $Log")
$lines.Add("- Warnings logged: $($warnings.Count), errors: $($errors.Count)")
foreach ($p in $problems) { $lines.Add("- Problem: $p") }
$lines.Add('')
$lines.Add('| Counter | First sample | After warm-up | End | Min..max after warm-up | Slope /h | Limit | Verdict |')
$lines.Add('|---|---|---|---|---|---|---|---|')
$ordered = @($results | Where-Object { $key -contains $_.Counter } | Sort-Object { $key.IndexOf($_.Counter) }) +
    @($results | Where-Object { $key -notcontains $_.Counter -and ($_.Verdict -ne 'ok' -or $_.Max -ne $_.Min) })
foreach ($r in $ordered) {
    $f = if ($first.ContainsKey($r.Counter)) { Format-Value $r.Counter $first[$r.Counter] } else { '' }
    $lines.Add(('| {0} | {1} | {2} | {3} | {4}..{5} | {6} | {7} | {8} |' -f $r.Counter, $f, (Format-Value $r.Counter $r.Start),
        (Format-Value $r.Counter $r.End), (Format-Value $r.Counter $r.Min), (Format-Value $r.Counter $r.Max),
        (Format-Value $r.Counter $r.SlopePerHour), $r.Limit, $r.Verdict))
}
$flat = @($results | Where-Object { $key -notcontains $_.Counter -and $_.Verdict -eq 'ok' -and $_.Max -eq $_.Min })
if ($flat.Count) {
    $lines.Add('')
    $lines.Add("Constant after the warm-up: " + (($flat | ForEach-Object { "$($_.Counter) $(Format-Value $_.Counter $_.End)" }) -join ', '))
}
if ($warnings.Count -or $errors.Count) {
    $lines.Add('')
    $lines.Add('Warnings and errors (first 20):')
    $lines.Add('')
    foreach ($w in @($errors + $warnings | Select-Object -First 20)) { $lines.Add("    $w") }
}
$report = Join-Path $OutDir 'report.md'
[IO.File]::WriteAllLines($report, $lines)

# --- Chart -------------------------------------------------------------------------------------------------------

$chartNames = @($key | Where-Object { $seen.ContainsKey($_) }) + @($results | Where-Object { $_.Verdict -eq 'FAIL' -and $key -notcontains $_.Counter } | ForEach-Object Counter)
$w = 360; $h = 120; $tmax = [math]::Max(1, $duration)
$html = [Text.StringBuilder]::new()
[void]$html.Append(@"
<!doctype html><html><head><meta charset="utf-8"><title>Soak $(Split-Path -Leaf $OutDir)</title>
<style>body{font:13px system-ui,sans-serif;margin:16px;background:#fff;color:#222}.g{display:flex;flex-wrap:wrap;gap:16px}
figure{margin:0}figcaption{margin-bottom:4px}svg{background:#f6f6f6;border:1px solid #ddd}.fail{color:#b00}
@media (prefers-color-scheme:dark){body{background:#1b1b1b;color:#ddd}svg{background:#262626;border-color:#444}}</style></head><body>
<h1>Soak: $(Split-Path -Leaf $OutDir) — $(if ($failed) { 'FAIL' } else { 'PASS' })</h1><p>$([Net.WebUtility]::HtmlEncode($envText))</p><div class="g">
"@)
foreach ($n in $chartNames) {
    $pts = @($samples | Where-Object { $_.ContainsKey($n) })
    if ($pts.Count -lt 2) { continue }
    $ys = [double[]]@($pts | ForEach-Object { $_[$n] })
    $lo = ($ys | Measure-Object -Minimum).Minimum; $hi = ($ys | Measure-Object -Maximum).Maximum
    if ($hi -eq $lo) { $hi = $lo + 1 }
    $poly = ($pts | ForEach-Object {
            # Invariant: SVG wants a decimal point, which -f in a comma-decimal culture wouldn't give.
            [string]::Format($inv, '{0:F1},{1:F1}', ($_['t'] / $tmax * $w), ($h - 4 - ($_[$n] - $lo) / ($hi - $lo) * ($h - 8)))
        }) -join ' '
    $r = $results | Where-Object Counter -eq $n
    $cls = if ($r -and $r.Verdict -eq 'FAIL') { ' class="fail"' } else { '' }
    $caption = "$n · $(Format-Value $n $lo) .. $(Format-Value $n ($ys | Measure-Object -Maximum).Maximum)"
    if ($r) { $caption += " · slope $(Format-Value $n $r.SlopePerHour)/h · $($r.Verdict)" }
    $warmW = [math]::Round($warmup / $tmax * $w, 1)
    $text = [Net.WebUtility]::HtmlEncode($caption)
    [void]$html.Append("<figure><figcaption$cls>$text</figcaption><svg width='$w' height='$h' viewBox='0 0 $w $h'>" +
        "<rect x='0' y='0' width='$warmW' height='$h' fill='#8882'/>" +
        "<polyline fill='none' stroke='#3b6ea8' stroke-width='1.5' points='$poly'/></svg></figure>")
}
[void]$html.Append('</div></body></html>')
[IO.File]::WriteAllText((Join-Path $OutDir 'chart.html'), $html.ToString())

$lines | ForEach-Object { Write-Host $_ }
Write-Host ''
Write-Host "soak: $csv, $report, $(Join-Path $OutDir 'chart.html')"
exit $(if ($failed) { 1 } else { 0 })
