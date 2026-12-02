# Runs an imlui app once per renderer (IMLUI_RENDERER), screenshots its window's client area and compares each
# screenshot with the first one: the largest channel difference, how many pixels differ, the mean brightness (a gamma
# or sRGB mistake moves it), and a diff image (red where they differ). Windows only (user32, System.Drawing); needs a
# desktop session, and puts the window on top of the others while it copies the screen.
#
#   pwsh tests/compare_renderers.ps1 -Exe build/clang-debug/bin/imlui_smoke_host.exe
#        [-Script tests/data/renderer_compare.lua] [-Renderers opengl,direct3d12,vulkan]
#        [-OutDir build/clang-debug/renderer_compare] [-MaxDifferingPixels 200] [-MaxBrightnessDelta 0.5]
#
# Exits with 1 when a renderer didn't run as asked (the window fell back to another one, or logged no renderer), or
# when a screenshot differs from the first by more than the limits; 0 otherwise.
# See docs/development.md, "Comparing the renderers".
#Requires -Version 7.2
param(
    [Parameter(Mandatory)] [string]$Exe,
    [string]$Script = "$PSScriptRoot/data/renderer_compare.lua",
    [string[]]$Renderers = @("opengl", "direct3d12", "vulkan"),
    [string]$OutDir = (Join-Path (Split-Path -Parent (Resolve-Path $Exe)) "../renderer_compare"),
    [int]$SettleMs = 2500,
    # Pixels differing by more than 2 in a channel: Windows 11's rounded corners (the compositor's) differ by about 20.
    [int]$MaxDifferingPixels = 200,
    # The mean brightness (0-255) may differ by this much.
    [double]$MaxBrightnessDelta = 0.5
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing.Common, System.Drawing.Primitives @"
using System;
using System.Drawing;
using System.Runtime.InteropServices;
public static class ImluiCompare {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    delegate bool EnumProc(IntPtr h, IntPtr lParam);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc proc, IntPtr lParam);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);

    // The process's visible top-level window without an owner (the app's window, not a tooltip or popup of its own).
    public static IntPtr WindowOf(int pid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, _) => {
            uint owner;
            GetWindowThreadProcessId(h, out owner);
            if (owner == (uint)pid && IsWindowVisible(h) && GetWindow(h, 4 /* GW_OWNER */) == IntPtr.Zero) {
                found = h;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public class Result {
        public string Error;
        public int Max;
        public long Over2, Over16, Pixels;
        public double MeanA, MeanB;
    }

    public static Result Compare(string a, string b, string diff) {
        // No using statements: in PowerShell 7 they need a reference to an internal GDI+ assembly. The script is short-lived.
        var x = new Bitmap(a);
        var y = new Bitmap(b);
        var r = new Result();
        if (x.Width != y.Width || x.Height != y.Height) {
            r.Error = "sizes differ: " + x.Width + "x" + x.Height + " vs " + y.Width + "x" + y.Height;
            return r;
        }
        var d = new Bitmap(x.Width, x.Height);
        long sa = 0, sb = 0;
        for (int j = 0; j < x.Height; j++)
            for (int i = 0; i < x.Width; i++) {
                Color p = x.GetPixel(i, j), q = y.GetPixel(i, j);
                int m = Math.Max(Math.Abs(p.R - q.R), Math.Max(Math.Abs(p.G - q.G), Math.Abs(p.B - q.B)));
                sa += p.R + p.G + p.B;
                sb += q.R + q.G + q.B;
                r.Pixels++;
                if (m > r.Max) r.Max = m;
                if (m > 2) r.Over2++;
                if (m > 16) r.Over16++;
                d.SetPixel(i, j, m == 0 ? Color.FromArgb(p.R / 4, p.G / 4, p.B / 4)
                                        : Color.FromArgb(Math.Min(255, 64 + m * 8), 0, 0));
            }
        d.Save(diff, System.Drawing.Imaging.ImageFormat.Png);
        r.MeanA = sa / (3.0 * r.Pixels);
        r.MeanB = sb / (3.0 * r.Pixels);
        return r;
    }
}
"@

# What the window logs for each renderer it can be asked for ("renderer: " and its description).
$expected = @{
    opengl     = "renderer: OpenGL"
    gpu        = "renderer: SDL_GPU"
    direct3d12 = "renderer: SDL_GPU direct3d12"
    vulkan     = "renderer: SDL_GPU vulkan"
    metal      = "renderer: SDL_GPU metal"
}

New-Item -ItemType Directory -Force $OutDir | Out-Null
$shots = @()
$failures = @()
# `pwsh -File` passes `-Renderers opengl,gpu` as one string.
$Renderers = @($Renderers | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
foreach ($renderer in $Renderers) {
    if (-not $expected.ContainsKey($renderer.ToLower())) {
        $failures += "${renderer}: not a renderer ($($expected.Keys -join ', '))"
        continue
    }
    $psi = New-Object System.Diagnostics.ProcessStartInfo (Resolve-Path $Exe)
    $psi.Arguments = "`"$(Resolve-Path $Script)`""
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.EnvironmentVariables["IMLUI_RENDERER"] = $renderer
    $process = [System.Diagnostics.Process]::Start($psi)
    $out = $process.StandardOutput.ReadToEndAsync()
    $err = $process.StandardError.ReadToEndAsync()
    $shot = $null
    try {
        $window = [IntPtr]::Zero
        $deadline = (Get-Date).AddSeconds(30)
        while ($window -eq [IntPtr]::Zero -and (Get-Date) -lt $deadline -and -not $process.HasExited) {
            Start-Sleep -Milliseconds 100
            $window = [ImluiCompare]::WindowOf($process.Id)
        }
        if ($window -eq [IntPtr]::Zero) { throw "no window of process $($process.Id) for $renderer" }
        # Topmost, so nothing covers it while the screen is copied (the process ends right after). Not activated: a
        # window that gets the focus may show a focus ring on its first control, in one run and not the other.
        [ImluiCompare]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x0003 -bor 0x0010 -bor 0x0040) | Out-Null
        Start-Sleep -Milliseconds $SettleMs
        $shot = Join-Path $OutDir "$renderer.png"
        # The client area as it is on screen (what the compositor shows, whatever the renderer).
        $r = New-Object ImluiCompare+RECT
        [ImluiCompare]::GetClientRect($window, [ref]$r) | Out-Null
        $origin = New-Object ImluiCompare+POINT
        [ImluiCompare]::ClientToScreen($window, [ref]$origin) | Out-Null
        $bitmap = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save($shot, [System.Drawing.Imaging.ImageFormat]::Png)
        $graphics.Dispose()
        $bitmap.Dispose()
    } finally {
        if (-not $process.HasExited) { $process.Kill() }
        $process.WaitForExit()
    }
    $lines = ($out.Result + $err.Result) -split "`n" | ForEach-Object { $_.Trim() }
    $log = $lines | Where-Object { $_ -match "renderer: |renderer .* (didn't start|instead of)" }
    "${renderer}: $($log -join ' / ')"
    # A renderer that fell back (or never said which it is) would compare another renderer with the first.
    $want = $expected[$renderer.ToLower()]
    if ($lines | Where-Object { $_ -match "renderer .* instead of " }) {
        $failures += "${renderer}: the window fell back to another renderer"
    } elseif (-not ($lines | Where-Object { $_ -match "renderer: " })) {
        $failures += "${renderer}: the window logged no renderer"
    } elseif (-not ($lines | Where-Object { $_.Contains($want) })) {
        $failures += "${renderer}: the window didn't log '$want'"
    } else {
        $shots += [pscustomobject]@{ Renderer = $renderer; Shot = $shot }
    }
}
for ($i = 1; $i -lt $shots.Count; $i++) {
    $a = $shots[0]; $b = $shots[$i]
    $name = "diff_$($a.Renderer)_$($b.Renderer).png"
    $c = [ImluiCompare]::Compare($a.Shot, $b.Shot, (Join-Path $OutDir $name))
    $pair = "$($a.Renderer) vs $($b.Renderer)"
    if ($c.Error) {
        "${pair}: $($c.Error)"
        $failures += "${pair}: $($c.Error)"
        continue
    }
    "{0}: max channel difference {1}, pixels differing by more than 2: {2} ({3:F3} %), by more than 16: {4}, mean brightness {5:F2} vs {6:F2}" -f `
        $pair, $c.Max, $c.Over2, (100.0 * $c.Over2 / $c.Pixels), $c.Over16, $c.MeanA, $c.MeanB
    if ($c.Over2 -gt $MaxDifferingPixels) {
        $failures += "${pair}: $($c.Over2) pixels differ by more than 2 (limit $MaxDifferingPixels)"
    }
    if ([math]::Abs($c.MeanA - $c.MeanB) -gt $MaxBrightnessDelta) {
        $failures += "${pair}: the mean brightness differs by $('{0:F2}' -f [math]::Abs($c.MeanA - $c.MeanB)) (limit $MaxBrightnessDelta)"
    }
}
"screenshots in $OutDir"
if ($failures) {
    $failures | ForEach-Object { "FAIL: $_" }
    exit 1
}
"PASS"
exit 0
