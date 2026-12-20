# Runs zpilot's scripted capture and checks every reference frame it writes.
# A missing or black frame is evidence that the renderer broke; a frame on a different
# screen than its name says comes back as the exit code, and means the script did.
param(
    [Parameter(Mandatory)] [string] $Exe,
    [Parameter(Mandatory)] [string] $WorkDir,
    [switch] $Headless
)

$ErrorActionPreference = 'Stop'

# Windows reads the frames with System.Drawing. .NET decodes no PNG anywhere else, so other
# systems compile this reader of what libfiles writes: 8-bit RGB or RGBA, not interlaced.
if ($IsWindows) {
    Add-Type -AssemblyName System.Drawing
} else {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.IO.Compression;

public struct ZPilotPixel { public byte R; public byte G; public byte B; }

public sealed class ZPilotPng : IDisposable
{
    readonly byte[] pixels;
    readonly int channels;

    public int Width { get; }
    public int Height { get; }

    ZPilotPng(int width, int height, int channels, byte[] pixels)
    {
        Width = width;
        Height = height;
        this.channels = channels;
        this.pixels = pixels;
    }

    static int BigEndian(byte[] b, int at) => b[at] << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3];

    public static ZPilotPng FromFile(string path)
    {
        var file = File.ReadAllBytes(path);
        int width = 0, height = 0, channels = 0;
        var compressed = new MemoryStream();
        for (var at = 8; at + 8 <= file.Length;)
        {
            var length = BigEndian(file, at);
            var type = System.Text.Encoding.ASCII.GetString(file, at + 4, 4);
            var data = at + 8;
            if (type == "IHDR")
            {
                width = BigEndian(file, data);
                height = BigEndian(file, data + 4);
                if (file[data + 8] != 8 || file[data + 12] != 0 || (file[data + 9] != 2 && file[data + 9] != 6))
                    throw new InvalidDataException(path + " is not an 8-bit RGB or RGBA PNG");
                channels = file[data + 9] == 6 ? 4 : 3;
            }
            else if (type == "IDAT") compressed.Write(file, data, length);
            else if (type == "IEND") break;
            at = data + length + 4;
        }
        if (channels == 0) throw new InvalidDataException(path + " has no PNG header");

        var stride = width * channels;
        var rows = new MemoryStream();
        compressed.Position = 0;
        using (var inflate = new ZLibStream(compressed, CompressionMode.Decompress)) inflate.CopyTo(rows);
        var raw = rows.GetBuffer();
        if (rows.Length < (long)(stride + 1) * height) throw new InvalidDataException(path + " is cut short");

        var pixels = new byte[stride * height];
        for (var y = 0; y < height; ++y)
        {
            var filter = raw[y * (stride + 1)];
            var from = y * (stride + 1) + 1;
            var to = y * stride;
            for (var i = 0; i < stride; ++i)
            {
                var a = i >= channels ? pixels[to + i - channels] : 0;
                var b = y > 0 ? pixels[to - stride + i] : 0;
                var c = i >= channels && y > 0 ? pixels[to - stride + i - channels] : 0;
                var p = a + b - c;
                var predicted = filter switch
                {
                    0 => 0,
                    1 => a,
                    2 => b,
                    3 => (a + b) >> 1,
                    4 => Math.Abs(p - a) <= Math.Abs(p - b) && Math.Abs(p - a) <= Math.Abs(p - c) ? a
                       : Math.Abs(p - b) <= Math.Abs(p - c) ? b : c,
                    _ => throw new InvalidDataException(path + " has an unknown PNG filter"),
                };
                pixels[to + i] = (byte)(raw[from + i] + predicted);
            }
        }
        return new ZPilotPng(width, height, channels, pixels);
    }

    public ZPilotPixel GetPixel(int x, int y)
    {
        var at = (y * Width + x) * channels;
        return new ZPilotPixel { R = pixels[at], G = pixels[at + 1], B = pixels[at + 2] };
    }

    public void Dispose() { }
}
'@
}

# Mean and peak luminance over a sparse grid of pixels.
function Measure-Frame([string] $path) {
    $bmp = if ($IsWindows) { [System.Drawing.Bitmap]::FromFile($path) } else { [ZPilotPng]::FromFile($path) }
    try {
        $sum = 0.0; $peak = 0; $n = 0
        for ($y = 4; $y -lt $bmp.Height; $y += 17) {
            for ($x = 4; $x -lt $bmp.Width; $x += 17) {
                $p = $bmp.GetPixel($x, $y)
                $l = 0.2126 * $p.R + 0.7152 * $p.G + 0.0722 * $p.B
                $sum += $l
                if ($l -gt $peak) { $peak = $l }
                $n++
            }
        }
        [pscustomobject]@{ Mean = $sum / $n; Peak = $peak; W = $bmp.Width; H = $bmp.Height }
    }
    finally {
        $bmp.Dispose()
    }
}

# kShots in src/app.c is the list of frames; read it rather than repeat it.
$main = Join-Path $PSScriptRoot '..' 'src' 'app.c'
$expected = @(Select-String -Path $main -Pattern '"shots/([^"]+)\.png"' -AllMatches |
    ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value })
if ($expected.Count -eq 0) {
    Write-Host "FAIL  no shots found in $main"
    exit 1
}

$run = Join-Path $WorkDir 'captures' ('run-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $run -ErrorAction Stop
$shots = Join-Path $run 'shots'

# The third act ends a run, so the capture writes a save file: its own, beside
# the shots. The player's log must come through untouched: profile.c keeps it in
# the roaming application data, %APPDATA% on Windows, ~/Library/Preferences on macOS and the XDG configuration folder
# on Linux.
# -profile keeps the capture's settings - its renderer's crash guard among them - in
# the run as well, and the player's settings, in the local application data, must
# come through untouched too.
$runProfile = Join-Path $shots 'profile.dat'
$roaming = if ($IsWindows) { $env:APPDATA } elseif ($IsMacOS) { Join-Path $HOME 'Library/Preferences' } elseif ($env:XDG_CONFIG_HOME) { $env:XDG_CONFIG_HOME } else {
    Join-Path $HOME '.config'
}
$local = if ($IsWindows) { $env:LOCALAPPDATA } elseif ($IsMacOS) { Join-Path $HOME 'Library/Application Support' } elseif ($env:XDG_DATA_HOME) { $env:XDG_DATA_HOME } else {
    Join-Path $HOME '.local' 'share'
}
$playerFiles = @(
    (Join-Path $roaming 'zpilot' 'profile.dat'),
    (Join-Path $roaming 'z-pilot' 'profile.dat'),
    (Join-Path $local 'zpilot' 'zpilot.ini')
)
function Get-Stamp([string] $path) {
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        '{0}:{1}' -f (Get-Item -LiteralPath $path).LastWriteTimeUtc.Ticks, (Get-FileHash -LiteralPath $path).Hash
    } else { $null }
}
$playerBefore = @{}
foreach ($file in $playerFiles) { $playerBefore[$file] = Get-Stamp $file }

$start = [Diagnostics.ProcessStartInfo]::new()
$start.FileName = (Resolve-Path -LiteralPath $Exe).Path
$start.ArgumentList.Add($(if ($Headless) { '--capture-headless' } else { '-capture' }))
$start.ArgumentList.Add("-profile:$run")
$start.WorkingDirectory = $run
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
$p = [Diagnostics.Process]::new()
$p.StartInfo = $start
$null = $p.Start()
$stdout = $p.StandardOutput.ReadToEndAsync()
$stderr = $p.StandardError.ReadToEndAsync()
# A desktop draws the 1700 frames in 10-20 seconds. A runner without a GPU draws
# the window on a software adapter instead, which is slower.
if (-not $p.WaitForExit(600000)) {
    $p.Kill($true)
    $p.WaitForExit()
    Write-Host 'FAIL  capture run hung (more than 600 s)'
    exit 1
}
$output = $stdout.GetAwaiter().GetResult()
$errors = $stderr.GetAwaiter().GetResult()
Write-Host $output
if ($errors) { [Console]::Error.WriteLine($errors) }
$exitCode = $p.ExitCode
$p.Dispose()
# From 100 up, the exit code names the first shot that caught the wrong screen
# or planet (ZP_WRONG_SHOT_EXIT in src/app.c) - a key the script pressed did not land.
$wrong = $exitCode - 100
if ($wrong -ge 0 -and $wrong -lt $expected.Count) {
    Write-Host "FAIL  $($expected[$wrong]) is not on the screen or planet kShots names for it ($shots)"
    exit 1
}
if ($exitCode -ne 0) {
    Write-Host "FAIL  capture run exited with code $exitCode"
    exit 1
}

$failures = 0
$checks = 0
if ($Headless) {
    $checks++
    if (-not $output.Contains('capture: hidden window verified')) {
        Write-Host 'FAIL  capture did not verify its hidden native window'
        $failures++
    }
}
$checks++
if (-not (Test-Path $runProfile) -or (Get-Item $runProfile).Length -le 16) {
    Write-Host "  profile.dat    MISSING - the third act wrote no save file to $shots"
    $failures++
}
foreach ($file in $playerFiles) {
    $checks++
    if ((Get-Stamp $file) -ne $playerBefore[$file]) {
        Write-Host ('  {0,-14} the capture changed the player''s {1}' -f (Split-Path -Leaf $file), $file)
        $failures++
    }
}
foreach ($name in $expected) {
    $checks++
    $file = Join-Path $shots "$name.png"
    if (-not (Test-Path $file)) {
        Write-Host ('  {0,-14} MISSING' -f $name)
        $failures++
        continue
    }
    $m = Measure-Frame $file
    # A working frame is never uniformly black, and always has bright HUD strokes.
    $ok = ($m.Peak -gt 60) -and ($m.Mean -gt 1.0) -and ($m.W -ge 320)
    Write-Host ('  {0,-14} {1,4}x{2} mean {3,6:N2} peak {4,3} {5}' -f
        $name, $m.W, $m.H, $m.Mean, [int]$m.Peak, $(if ($ok) { 'ok' } else { 'BLANK' }))
    if (-not $ok) { $failures++ }
}

if ($failures -gt 0) {
    Write-Host "FAIL  $checks checks, $failures failed ($shots)"
    exit 1
}
Write-Host "PASS  $checks checks, 0 failed; $($expected.Count) frames checked, save file kept in $shots"
