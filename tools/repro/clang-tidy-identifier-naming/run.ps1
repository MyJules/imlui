# Builds the module `std` and the six modules here with clang++ from PATH, then runs clang-tidy on x.cppm.
# With the same sources the crash comes or not depending on the length of the folders' paths. So this tries the output
# folder given (default: a temporary one), then folders in it with names of 1, 2, 3, ... letters, until clang-tidy
# crashes or -Tries folders were tried. It exits 0 when it saw the crash, and 1 when it didn't. See README.md.
param(
    [string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'clang-tidy-identifier-naming'),
    [int]$Tries = 25
)

$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products * -property installationPath
$std = Get-ChildItem "$vs/VC/Tools/MSVC/*/modules/std.ixx" | Select-Object -Last 1
Set-Location $PSScriptRoot

# The crash depends on these flags too.
$flags = '-std=c++23', '-O0', '-ftrapv', '-D_DLL', '-D_MT', '-D_DEBUG', '-D_MBCS'
$names = 'zstd', 'leak_report', 'log_mod', 'data', 'mount', 'packed_mount'

# Builds the modules into $folder and runs clang-tidy; returns its exit code and leaves its output in $script:output.
function Invoke-Tidy([string]$folder) {
    New-Item -ItemType Directory -Force $folder | Out-Null
    & clang++ @flags -Wno-everything -x c++-module --precompile $std.FullName -o "$folder/std.pcm" | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'the module std' }
    $modules = @("-fmodule-file=std=$folder/std.pcm")
    foreach ($m in $names) {
        & clang++ @flags @modules -Wno-everything -c "$m.cppm" "-fmodule-output=$folder/$m.pcm" -o "$folder/$m.o" | Out-Host
        if ($LASTEXITCODE -ne 0) { throw $m }
        $modules += "-fmodule-file=$m=$folder/$m.pcm"
    }
    $script:output = & clang-tidy '--checks=-*,readability-identifier-naming' '--config={}' x.cppm -- @flags @modules 2>&1
    return $LASTEXITCODE
}

for ($i = 0; $i -lt $Tries; $i++) {
    $folder = if ($i -eq 0) { $Out } else { Join-Path $Out ('x' * $i) }
    $code = Invoke-Tidy $folder
    Write-Host "output folder of $($folder.Length) characters: clang-tidy exit $code"
    if ($code -eq -1073741819) { # 0xC0000005, an access violation
        $script:output | ForEach-Object { Write-Host "$_" }
        exit 0
    }
    # The BMIs of a folder that didn't crash are of no use, and std.pcm is large.
    foreach ($m in @('std') + $names) { Remove-Item "$folder/$m.pcm", "$folder/$m.o" -ErrorAction Ignore }
}
Write-Host "No crash in $Tries folders: try another -Out, or a copy of this folder somewhere else."
exit 1
