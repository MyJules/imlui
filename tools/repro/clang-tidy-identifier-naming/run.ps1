# Builds the module `std` and the six modules here with clang++ from PATH, then runs clang-tidy on x.cppm, which crashes.
# Into the folder given (default: a temporary one). See README.md.
param([string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'clang-tidy-identifier-naming'))

$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products * -property installationPath
$std = Get-ChildItem "$vs/VC/Tools/MSVC/*/modules/std.ixx" | Select-Object -Last 1
New-Item -ItemType Directory -Force $Out | Out-Null
Set-Location $PSScriptRoot

# The crash depends on these flags too: without -O0 and -D_MBCS it doesn't come.
$flags = '-std=c++23', '-O0', '-ftrapv', '-D_DLL', '-D_MT', '-D_DEBUG', '-D_MBCS'
& clang++ @flags -Wno-everything -x c++-module --precompile $std.FullName -o "$Out/std.pcm"
if ($LASTEXITCODE -ne 0) { throw 'the module std' }
$modules = @("-fmodule-file=std=$Out/std.pcm")
foreach ($m in 'zstd', 'leak_report', 'log_mod', 'data', 'mount', 'packed_mount') {
    & clang++ @flags @modules -Wno-everything -c "$m.cppm" "-fmodule-output=$Out/$m.pcm" -o "$Out/$m.o"
    if ($LASTEXITCODE -ne 0) { throw $m }
    $modules += "-fmodule-file=$m=$Out/$m.pcm"
}
& clang-tidy '--checks=-*,readability-identifier-naming' '--config={}' x.cppm -- @flags @modules
Write-Host "clang-tidy: exit $LASTEXITCODE"
