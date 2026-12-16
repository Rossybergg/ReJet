# Make loader\res\rejet.ico from the RJ emblem (loader\res\rejet_emblem.png: the user's art, picked
# 2026-12-16): the emblem fitted to the width of each square icon size and centred, at the standard icon
# sizes (PNG-compressed icon entries). The same emblem at every size (the user's choice).
#   powershell -ExecutionPolicy Bypass -File tools\art\make_icon.ps1
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$src = [System.Drawing.Image]::FromFile("$root\loader\res\rejet_emblem.png")
$sizes = 256, 64, 48, 40, 32, 24, 20, 16
$images = @()
foreach ($n in $sizes) {
    $b = New-Object System.Drawing.Bitmap $n, $n, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($b)
    $g.CompositingQuality = 'HighQuality'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
    $dh = $n * $src.Height / $src.Width
    $attr = New-Object System.Drawing.Imaging.ImageAttributes
    $attr.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY) # no grey fringe from sampling past the edge
    $g.DrawImage($src, (New-Object System.Drawing.Rectangle 0, ([int][Math]::Round(($n - $dh) / 2)), $n, ([int][Math]::Round($dh))),
        0, 0, $src.Width, $src.Height, [System.Drawing.GraphicsUnit]::Pixel, $attr)
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $b.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $images += , @($n, $ms.ToArray())
    $b.Dispose()
}
$src.Dispose()
# ICO: header, one directory entry per size, then the PNG data
$out = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $out
$w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$images.Count)
$offset = 6 + 16 * $images.Count
foreach ($im in $images) {
    $n = $im[0]; $data = $im[1]
    $w.Write([byte]($n % 256)); $w.Write([byte]($n % 256)); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([UInt16]1); $w.Write([UInt16]32); $w.Write([UInt32]$data.Length); $w.Write([UInt32]$offset)
    $offset += $data.Length
}
foreach ($im in $images) { $w.Write($im[1]) }
[System.IO.File]::WriteAllBytes("$root\loader\res\rejet.ico", $out.ToArray())
"wrote loader\res\rejet.ico ($($out.Length) bytes)"
