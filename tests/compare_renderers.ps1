# Runs an imlui app once per renderer (IMLUI_RENDERER), screenshots its window's client area and compares each
# screenshot with the first one: the largest channel difference, how many pixels differ, the mean brightness (a gamma
# or sRGB mistake moves it), and a diff image (red where they differ). Windows only (user32, System.Drawing); needs a
# desktop session, and puts the window on top of the others while it copies the screen.
#
#   pwsh tests/compare_renderers.ps1 -Exe build/clang-debug/bin/imlui_smoke_host.exe
#        [-Script tests/data/renderer_compare.lua] [-Title "imlui renderer compare"]
#        [-Renderers opengl,direct3d12,vulkan] [-OutDir build/clang-debug/renderer_compare]
#
# See docs/development.md, "Comparing the renderers".
param(
    [Parameter(Mandatory)] [string]$Exe,
    [string]$Script = "$PSScriptRoot/data/renderer_compare.lua",
    [string]$Title = "imlui renderer compare",
    [string[]]$Renderers = @("opengl", "direct3d12", "vulkan"),
    [string]$OutDir = (Join-Path (Split-Path -Parent (Resolve-Path $Exe)) "../renderer_compare"),
    [int]$SettleMs = 2500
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
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);

    public static string Compare(string a, string b, string diff) {
        // No using statements: in PowerShell 7 they need a reference to an internal GDI+ assembly. The script is short-lived.
        var x = new Bitmap(a);
        var y = new Bitmap(b);
        if (x.Width != y.Width || x.Height != y.Height)
            return "sizes differ: " + x.Width + "x" + x.Height + " vs " + y.Width + "x" + y.Height;
        var d = new Bitmap(x.Width, x.Height);
        long n = 0, over2 = 0, over16 = 0, sa = 0, sb = 0;
        int max = 0;
        for (int j = 0; j < x.Height; j++)
            for (int i = 0; i < x.Width; i++) {
                Color p = x.GetPixel(i, j), q = y.GetPixel(i, j);
                int m = Math.Max(Math.Abs(p.R - q.R), Math.Max(Math.Abs(p.G - q.G), Math.Abs(p.B - q.B)));
                sa += p.R + p.G + p.B;
                sb += q.R + q.G + q.B;
                n++;
                if (m > max) max = m;
                if (m > 2) over2++;
                if (m > 16) over16++;
                d.SetPixel(i, j, m == 0 ? Color.FromArgb(p.R / 4, p.G / 4, p.B / 4)
                                        : Color.FromArgb(Math.Min(255, 64 + m * 8), 0, 0));
            }
        d.Save(diff, System.Drawing.Imaging.ImageFormat.Png);
        return String.Format("max channel difference {0}, pixels differing by more than 2: {1} ({2:F3} %), " +
                             "by more than 16: {3}, mean brightness {4:F2} vs {5:F2}",
                             max, over2, 100.0 * over2 / n, over16, sa / (3.0 * n), sb / (3.0 * n));
    }
}
"@

New-Item -ItemType Directory -Force $OutDir | Out-Null
$shots = @()
foreach ($renderer in $Renderers) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo (Resolve-Path $Exe)
    $psi.Arguments = "`"$(Resolve-Path $Script)`""
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.EnvironmentVariables["IMLUI_RENDERER"] = $renderer
    $process = [System.Diagnostics.Process]::Start($psi)
    $out = $process.StandardOutput.ReadToEndAsync()
    $err = $process.StandardError.ReadToEndAsync()
    try {
        $window = [IntPtr]::Zero
        $deadline = (Get-Date).AddSeconds(30)
        while ($window -eq [IntPtr]::Zero -and (Get-Date) -lt $deadline -and -not $process.HasExited) {
            Start-Sleep -Milliseconds 100
            $window = [ImluiCompare]::FindWindowW([NullString]::Value, $Title)
        }
        if ($window -eq [IntPtr]::Zero) { throw "no window titled '$Title' for $renderer" }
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
        $shots += $shot
    } finally {
        if (-not $process.HasExited) { $process.Kill() }
        $process.WaitForExit()
    }
    $log = ($out.Result + $err.Result) -split "`n" | Where-Object { $_ -match "renderer: |renderer .* (didn't start|instead of)" }
    "${renderer}: $(($log | ForEach-Object { $_.Trim() }) -join ' / ')"
}
for ($i = 1; $i -lt $shots.Count; $i++) {
    $name = "diff_$($Renderers[0])_$($Renderers[$i]).png"
    "$($Renderers[0]) vs $($Renderers[$i]): " + [ImluiCompare]::Compare($shots[0], $shots[$i], (Join-Path $OutDir $name))
}
"screenshots in $OutDir"
