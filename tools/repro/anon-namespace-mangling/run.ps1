# Builds the two cases twice, with clang++ from PATH, into the folder given (default: a temporary one):
#   - BMI-only (`--precompile`, what CMake runs for the modules of an installed package, CMAKE_CXX_COMPILE_BMI): the
#     importer emits the anonymous-namespace entities of both modules under its own file's hash;
#   - one-phase (`-fmodule-output`, what CMake runs for a module of the project itself): a reduced BMI, no repro.
# Prints what each step did. See README.md.
param([string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'anon-namespace-mangling'))

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
New-Item -ItemType Directory -Force $Out | Out-Null
$std = '-std=c++23'

function Invoke-Clang([string]$What, [string[]]$Arguments) {
    $output = & clang++ @Arguments 2>&1
    $code = $LASTEXITCODE
    Write-Host ("{0}: exit {1}" -f $What, $code)
    $output | Select-String -Pattern 'error:' | ForEach-Object { Write-Host "    $($_.Line.Trim())" }
    return $code -eq 0
}

& clang++ --version | Select-Object -First 2 | ForEach-Object { Write-Host $_ }
foreach ($case in 'entry', 'cache') {
    foreach ($mode in 'precompile', 'module-output') {
        Write-Host "`n== $case, $mode"
        $ok = $true
        $objects = @()
        foreach ($m in 'a', 'b') {
            $src = Join-Path $here "${case}_$m.cppm"
            $pcm = Join-Path $Out "${case}_${m}_$mode.pcm"
            $obj = Join-Path $Out "${case}_${m}_$mode.o"
            if ($mode -eq 'precompile') {
                $ok = $ok -and (Invoke-Clang "  ${case}_$m BMI" @($std, '--precompile', $src, '-o', $pcm))
                $ok = $ok -and (Invoke-Clang "  ${case}_$m object" @($std, '-c', $pcm, '-o', $obj))
            } else {
                $ok = $ok -and (Invoke-Clang "  ${case}_$m" @($std, '-x', 'c++-module', '-c', $src, "-fmodule-output=$pcm", '-o', $obj))
            }
            $objects += $obj
        }
        $main = Join-Path $Out "main_${case}_$mode.o"
        $maps = 'a', 'b' | ForEach-Object { "-fmodule-file=${case}_$_=$(Join-Path $Out "${case}_${_}_$mode.pcm")" }
        $ok = $ok -and (Invoke-Clang "  main_$case" (@($std) + $maps + @('-c', (Join-Path $here "main_$case.cpp"), '-o', $main)))
        if (-not $ok) { continue }
        $exe = Join-Path $Out "main_${case}_$mode.exe"
        if (-not (Invoke-Clang '  link' (@($main) + $objects + @('-o', $exe)))) { continue }
        & $exe
        Write-Host ("  run: exit {0}" -f $LASTEXITCODE)
    }
}
