# Draws the Eden Node Lab icon (a budding neuron: a core node sprouting child nodes) and writes a
# multi-size .ico (PNG-compressed entries, 16-256 px) plus a 512 px PNG.
param([string]$Out = (Join-Path $PSScriptRoot "..\assets"))
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
New-Item -ItemType Directory -Force $Out | Out-Null

function Draw-Icon([int]$size) {
    $bmp = New-Object System.Drawing.Bitmap $size, $size
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = "AntiAlias"
    $g.Clear([System.Drawing.Color]::Transparent)
    $s = $size / 256.0
    # rounded dark tile
    $r = [int](56 * $s); $rect = New-Object System.Drawing.RectangleF (8*$s), (8*$s), (240*$s), (240*$s)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $path.AddArc($rect.X, $rect.Y, $d, $d, 180, 90)
    $path.AddArc($rect.Right - $d, $rect.Y, $d, $d, 270, 90)
    $path.AddArc($rect.Right - $d, $rect.Bottom - $d, $d, $d, 0, 90)
    $path.AddArc($rect.X, $rect.Bottom - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, ([System.Drawing.Color]::FromArgb(255, 21, 28, 33)), ([System.Drawing.Color]::FromArgb(255, 12, 17, 21)), 45
    $g.FillPath($bg, $path)
    $eden = [System.Drawing.Color]::FromArgb(255, 222, 90, 138)   # Eden pink
    $gold = [System.Drawing.Color]::FromArgb(255, 255, 210, 63)   # nodenite gold
    $blue = [System.Drawing.Color]::FromArgb(255, 95, 132, 232)   # standard-AI blue
    $core = @(112, 140); $kids = @(@(60, 70, $gold), @(190, 66, $eden), @(196, 178, $blue), @(66, 196, $eden), @(128, 44, $blue))
    $wire = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(230, 200, 211, 217)), ([float](9 * $s))
    $wire.StartCap = "Round"; $wire.EndCap = "Round"
    foreach ($k in $kids) { $g.DrawLine($wire, [float]($core[0]*$s), [float]($core[1]*$s), [float]($k[0]*$s), [float]($k[1]*$s)) }
    foreach ($k in $kids) {
        $rad = 20 * $s
        $g.FillEllipse((New-Object System.Drawing.SolidBrush $k[2]), [float]($k[0]*$s - $rad), [float]($k[1]*$s - $rad), [float](2*$rad), [float](2*$rad))
    }
    # the budding core: big node with a bud splitting off
    $rad = 44 * $s
    $g.FillEllipse((New-Object System.Drawing.SolidBrush $eden), [float]($core[0]*$s - $rad), [float]($core[1]*$s - $rad), [float](2*$rad), [float](2*$rad))
    $rad2 = 22 * $s
    $g.FillEllipse((New-Object System.Drawing.SolidBrush $gold), [float](150*$s - $rad2), [float](116*$s - $rad2), [float](2*$rad2), [float](2*$rad2))
    $g.Dispose()
    return $bmp
}

$sizes = 16, 24, 32, 48, 64, 128, 256
$pngs = @()
foreach ($sz in $sizes) {
    $bmp = Draw-Icon $sz
    $ms = New-Object IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngs += ,($ms.ToArray())
    $bmp.Dispose()
}
(Draw-Icon 512).Save((Join-Path $Out "eden_node.png"), [System.Drawing.Imaging.ImageFormat]::Png)

# ICO container: header, one directory entry per size, then the PNG blobs
$ico = New-Object IO.MemoryStream
$w = New-Object IO.BinaryWriter $ico
$w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dim = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
    $w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([UInt16]1); $w.Write([UInt16]32)
    $w.Write([UInt32]$pngs[$i].Length); $w.Write([UInt32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush()
[IO.File]::WriteAllBytes((Join-Path $Out "eden_node.ico"), $ico.ToArray())
Write-Host "  icon -> $Out\eden_node.ico"
