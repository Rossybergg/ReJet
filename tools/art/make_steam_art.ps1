# Make Steam library artwork for ReJet as a non-Steam game (a Steam Deck's library, or Steam on
# a PC), from the README's gameplay screenshot and ReJet's banner, into dist\steam (git-ignored):
#   cover.png 600x900, wide.png 920x430, hero.png 1920x620 and logo.png (the icon is ReJet.exe's own).
# Steam: right-click ReJet > Manage > Set custom artwork, or copy them into Steam's grid folder.
#   powershell -ExecutionPolicy Bypass -File tools\art\make_steam_art.ps1
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = "$root\dist\steam"
New-Item -ItemType Directory -Force $out | Out-Null
$shot = [System.Drawing.Image]::FromFile("$root\docs\images\gameplay.png")   # 1600x900
$badge = [System.Drawing.Image]::FromFile("$root\docs\images\banner.png")    # 1600x420, transparent

function New-Canvas($w, $h) {
    $b = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
    return @($b, $g)
}
# the screenshot region (sx, sy, sw, sh) filling the whole canvas
function Draw-Shot($g, $w, $h, $sx, $sy, $sw, $sh) {
    $g.DrawImage($shot, (New-Object System.Drawing.Rectangle 0, 0, $w, $h),
        (New-Object System.Drawing.Rectangle $sx, $sy, $sw, $sh), [System.Drawing.GraphicsUnit]::Pixel)
}
# a dark fade over the bottom part, so the badge reads
function Draw-Fade($g, $w, $h, $from) {
    $r = New-Object System.Drawing.Rectangle 0, $from, $w, ($h - $from)
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush($r, [System.Drawing.Color]::FromArgb(0, 0, 0, 0),
        [System.Drawing.Color]::FromArgb(200, 0, 0, 0), 90.0)
    $g.FillRectangle($br, $r)
}
function Draw-Badge($g, $cx, $cy, $width) {
    $h = $width * $badge.Height / $badge.Width
    $g.DrawImage($badge, [single]($cx - $width / 2), [single]($cy - $h / 2), [single]$width, [single]$h)
}
function Save($b, $g, $name) {
    $g.Dispose(); $b.Save("$out\$name", [System.Drawing.Imaging.ImageFormat]::Png); $b.Dispose()
}

# cover (portrait): the skater in mid-air over the street, the badge low down
$b, $g = New-Canvas 600 900
Draw-Shot $g 600 900 510 0 600 900
Draw-Fade $g 600 900 560
Draw-Badge $g 300 790 540
Save $b $g "cover.png"

# wide capsule: the street and the bridge, the badge across the middle
$b, $g = New-Canvas 920 430
Draw-Shot $g 920 430 160 200 1280 598
Draw-Fade $g 920 430 230
Draw-Badge $g 460 340 600
Save $b $g "wide.png"

# hero (behind the logo on the game's page): the picture alone, no badge
$b, $g = New-Canvas 1920 620
Draw-Shot $g 1920 620 0 190 1600 517
Save $b $g "hero.png"

# logo (drawn over the hero): the badge on its own, transparent
$b, $g = New-Canvas 1280 336
$g.DrawImage($badge, 0, 0, 1280, 336)
Save $b $g "logo.png"


$shot.Dispose(); $badge.Dispose()
Get-ChildItem $out | Select-Object Name, Length
