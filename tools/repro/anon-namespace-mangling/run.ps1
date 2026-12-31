# Builds the four cases with clang++ from PATH, each twice, in copies under the folder given (default: a temporary one):
#   - with a full BMI (`--precompile`, what CMake runs for the modules of an installed package): shows the bug;
#   - with a reduced BMI (`-fmodule-output`, clang 22's default): doesn't.
# Prints each case's errors, or its output and exit code. README.md has the same commands for a shell.
param([string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'anon-namespace-mangling'))

$ErrorActionPreference = 'Stop'
$std = '-std=c++20'

function Invoke-Clang([string[]]$Arguments) {
    $output = & clang++ @Arguments 2>&1
    $ok = $LASTEXITCODE -eq 0
    if (-not $ok) {
        $output | Select-String -Pattern 'error:|note: previous' | ForEach-Object { Write-Host "$($_.Line.Trim())" }
    }
    return $ok
}

function Invoke-Case([string]$Mode, [string[]]$Modules) {
    $maps = @()
    $objects = @()
    foreach ($m in $Modules) {
        if ($Mode -eq 'full') {
            if (-not (Invoke-Clang $std, '--precompile', "$m.cppm", '-o', "$m.pcm")) { return }
            if (-not (Invoke-Clang $std, '-c', "$m.pcm", '-o', "$m.o")) { return }
        } elseif (-not (Invoke-Clang $std, '-c', "$m.cppm", "-fmodule-output=$m.pcm", '-o', "$m.o")) { return }
        $maps += "-fmodule-file=$m=$m.pcm"
        $objects += "$m.o"
    }
    if (-not (Invoke-Clang (@($std) + $maps + @('-c', 'main.cpp', '-o', 'main.o')))) { return }
    if (-not (Invoke-Clang (@('main.o') + $objects + @('-o', 'main.exe')))) { return }
    & ./main.exe | ForEach-Object { Write-Host $_ }
    Write-Host "exit $LASTEXITCODE"
}

& clang++ --version | Select-Object -First 2 | ForEach-Object { Write-Host $_ }
foreach ($case in 'one-module', 'same-name', 'same-type', 'type-name') {
    foreach ($mode in 'full', 'reduced') {
        Write-Host "`n== $case, $mode BMI"
        $folder = Join-Path $Out "$case-$mode"
        New-Item -ItemType Directory -Force $folder | Out-Null
        Copy-Item (Join-Path $PSScriptRoot "$case/*") $folder
        Push-Location $folder
        try {
            Invoke-Case $mode @(Get-ChildItem '*.cppm' | ForEach-Object BaseName)
        } finally { Pop-Location }
    }
}
