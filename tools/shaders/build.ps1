# Compiles a fragment shader for every renderer and writes them as a C++ module: SPIR-V (Vulkan), DXBC (Direct3D 12) and
# GLSL (OpenGL 3.3 and ES 3.0). The module is checked in, so a build needs none of this; run it after a change of the
# shader's source, on Windows:
#
#   pwsh tools/shaders/build.ps1
#
# It takes glslc and spirv-opt from Android's NDK (IMLUI_ANDROID_ROOT/ndk, or -ShaderTools: the folder they are in; the
# Vulkan SDK has them as well) and Windows' own HLSL compiler, d3dcompiler_47.dll, which every Windows has.
param(
    [string]$Source = "$PSScriptRoot/../../src/imlui/features/video/shaders/picture.frag",
    [string]$Output = "$PSScriptRoot/../../src/imlui/features/video/picture_shader_code.cppm",
    [string]$Module = 'imlui.features.video.picture_shader_code',
    [string]$Namespace = 'imlui::video::picture_shader_code',
    [string]$ShaderTools
)
$ErrorActionPreference = 'Stop'

if (-not $ShaderTools) {
    $glslc = Get-ChildItem "$env:IMLUI_ANDROID_ROOT/ndk/*/shader-tools/*/glslc.exe" -ErrorAction Ignore |
        Sort-Object FullName | Select-Object -Last 1
    if (-not $glslc) { throw 'no glslc: set IMLUI_ANDROID_ROOT, or pass -ShaderTools' }
    $ShaderTools = $glslc.DirectoryName
}
$work = Join-Path ([IO.Path]::GetTempPath()) "imlui-shaders-$PID"
New-Item -ItemType Directory $work | Out-Null

function Invoke-Tool([string]$Name, [string[]]$Arguments) {
    & (Join-Path $ShaderTools $Name) @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Name failed" }
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class HlslCompiler {
    [ComImport, Guid("8BA5FB08-5195-40e2-AC58-0D989C3A0102"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface Blob { [PreserveSig] IntPtr Pointer(); [PreserveSig] UIntPtr Size(); }
    [StructLayout(LayoutKind.Sequential)] struct Macro { public string Name; public string Value; }
    [DllImport("d3dcompiler_47.dll", CharSet = CharSet.Ansi)]
    static extern int D3DCompile(byte[] source, UIntPtr size, string name, [In] Macro[] macros, IntPtr include,
                                 string entry, string target, uint flags, uint effectFlags, out Blob code, out Blob errors);
    [DllImport("d3dcompiler_47.dll")]
    static extern int D3DStripShader(byte[] code, UIntPtr size, uint flags, out Blob stripped);
    static byte[] Bytes(Blob blob) {
        var bytes = new byte[(int)blob.Size()];
        Marshal.Copy(blob.Pointer(), bytes, 0, bytes.Length);
        return bytes;
    }
    public static byte[] Compile(byte[] source, string name, string define) {
        const uint strict = 1 << 11, best = 1 << 15, warningsAreErrors = 1 << 18;
        var macros = new[] { new Macro { Name = define, Value = "1" }, new Macro() };
        Blob code, errors, stripped;
        int hr = D3DCompile(source, (UIntPtr)source.Length, name, macros, IntPtr.Zero, "main", "ps_5_1",
                            strict | best | warningsAreErrors, 0, out code, out errors);
        if (hr < 0) throw new Exception(errors != null ? System.Text.Encoding.ASCII.GetString(Bytes(errors)) : hr.ToString("X"));
        byte[] whole = Bytes(code);
        hr = D3DStripShader(whole, (UIntPtr)whole.Length, 1 | 2 | 4, out stripped); // reflection, debug, test blobs
        if (hr < 0) throw new Exception("D3DStripShader: " + hr.ToString("X"));
        return Bytes(stripped);
    }
}
"@

function Format-Bytes([string]$Name, [byte[]]$Bytes) {
    $text = [Text.StringBuilder]::new("alignas(4) inline constexpr std::uint8_t $Name[] = {")
    $line = 1000
    foreach ($byte in $Bytes) {
        $next = "$byte,"
        if ($line + $next.Length -gt 118) {
            [void]$text.Append("`n    ")
            $line = 4
        }
        [void]$text.Append($next)
        $line += $next.Length
    }
    return $text.Append("`n};").ToString()
}

try {
    $file = (Resolve-Path $Source).Path
    Invoke-Tool 'glslc' @('-fshader-stage=frag', '-std=450', '--target-env=vulkan1.0', '-DIMLUI_SPIRV', '-O', '-Werror',
        $file, '-o', "$work/plain.spv")
    Invoke-Tool 'spirv-opt' @('-Os', '--strip-debug', "$work/plain.spv", '-o', "$work/small.spv")
    Invoke-Tool 'spirv-val' @('--target-env', 'vulkan1.0', "$work/small.spv")
    $spirv = [IO.File]::ReadAllBytes("$work/small.spv")

    $dxbc = [HlslCompiler]::Compile([IO.File]::ReadAllBytes($file), (Split-Path $file -Leaf), 'IMLUI_HLSL')

    # GLSL is compiled by the driver: the source without its comments and the other languages' parts. Compiled here once
    # as well, for its errors (ES 3.0's as 3.1, the least glslc takes).
    foreach ($version in '330', '310es') {
        $front = $version -eq '330' ? "#version 330`n" : "#version 310 es`nprecision highp float;`nprecision highp sampler2D;`n"
        Set-Content "$work/$version.frag" ($front + [IO.File]::ReadAllText($file))
        Invoke-Tool 'glslc' @('-fshader-stage=frag', '--target-env=opengl', '-fauto-map-locations', '-fauto-bind-uniforms',
            '-Werror', "$work/$version.frag", '-o', "$work/$version.spv")
    }
    Invoke-Tool 'glslc' @('-E', '-fshader-stage=frag', '-std=330', $file, '-o', "$work/plain.glsl")
    $glsl = (Get-Content "$work/plain.glsl" | Where-Object { $_.Trim() -and $_ -notmatch '^\s*#' } |
        ForEach-Object { $_.Trim() }) -join "`n"

    $name = Split-Path $file -Leaf
    $text = @"
// Made by tools/shaders/build.ps1 from shaders/$name`: not to be edited. The shader for Vulkan (SPIR-V), Direct3D 12
// (DXBC) and OpenGL (GLSL without its #version).
export module $Module;

import std;

// clang-format off
export namespace $Namespace {

$(Format-Bytes 'spirv' $spirv)

$(Format-Bytes 'dxbc' $dxbc)

inline constexpr std::string_view glsl = R"glsl($glsl
)glsl";

} // namespace $Namespace
// clang-format on
"@
    [IO.File]::WriteAllText($Output, $text.Replace("`r`n", "`n") + "`n")
    Write-Host "$Output`: SPIR-V $($spirv.Length), DXBC $($dxbc.Length), GLSL $($glsl.Length) bytes"
} finally {
    Remove-Item -Recurse -Force $work
}