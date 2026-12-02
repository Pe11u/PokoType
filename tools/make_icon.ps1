Add-Type -AssemblyName System.Drawing

function New-RoundRect([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

function New-PokoBitmap([int]$size, [hashtable]$c) {
    $bmp = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.ScaleTransform($size / 32.0, $size / 32.0)

    $side = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($c.Side))
    $top  = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($c.Top))
    $ink  = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($c.Ink))
    $pen  = New-Object System.Drawing.Pen ([System.Drawing.ColorTranslator]::FromHtml($c.Ink)), 1.5
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'

    $g.FillPath($side, (New-RoundRect 2 6 28 24 7))
    $g.FillPath($top,  (New-RoundRect 4 3 24 21 6.5))
    $g.FillEllipse($ink, 9.3, 10.4, 3.6, 3.6)
    $g.FillEllipse($ink, 19.1, 10.4, 3.6, 3.6)
    $g.DrawArc($pen, 13.2, 11.6, 5.6, 5.2, 25, 130)

    $g.Dispose()
    return $bmp
}

function Get-IcoImageBytes([System.Drawing.Bitmap]$bmp) {
    $n = $bmp.Width
    if ($n -ge 256) {
        $ms = New-Object System.IO.MemoryStream
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        return ,$ms.ToArray()
    }
    $rect = New-Object System.Drawing.Rectangle(0, 0, $n, $n)
    $data = $bmp.LockBits($rect, 'ReadOnly', [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $px = New-Object byte[] ($n * $n * 4)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $px, 0, $px.Length)
    $bmp.UnlockBits($data)

    $maskRow = [int]([math]::Floor(($n + 31) / 32)) * 4
    $ms = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter($ms)
    $w.Write([int]40); $w.Write([int]$n); $w.Write([int]($n * 2))
    $w.Write([int16]1); $w.Write([int16]32); $w.Write([int]0)
    $w.Write([int]($px.Length + $maskRow * $n))
    $w.Write([int]0); $w.Write([int]0); $w.Write([int]0); $w.Write([int]0)
    for ($y = $n - 1; $y -ge 0; $y--) { $w.Write($px, $y * $n * 4, $n * 4) }
    $w.Write((New-Object byte[] ($maskRow * $n)))
    $w.Flush()
    return ,$ms.ToArray()
}

function Write-Ico([string]$path, [hashtable]$colors) {
    $sizes = 16, 20, 24, 32, 40, 48, 64, 256
    $images = foreach ($s in $sizes) { ,(Get-IcoImageBytes (New-PokoBitmap $s $colors)) }
    $fs = [System.IO.File]::Create($path)
    $w = New-Object System.IO.BinaryWriter($fs)
    $w.Write([int16]0); $w.Write([int16]1); $w.Write([int16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $dim = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
        $w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)
        $w.Write([int16]1); $w.Write([int16]32)
        $w.Write([int]$images[$i].Length); $w.Write([int]$offset)
        $offset += $images[$i].Length
    }
    foreach ($img in $images) { $w.Write($img) }
    $w.Dispose(); $fs.Dispose()
    Write-Host "wrote $path"
}

$res = Join-Path (Split-Path $PSScriptRoot -Parent) 'res'
Write-Ico (Join-Path $res 'poko.ico')     @{ Side = '#E9809F'; Top = '#FFD3DE'; Ink = '#5B3945' }
Write-Ico (Join-Path $res 'poko_off.ico') @{ Side = '#8E8E96'; Top = '#D9D9DE'; Ink = '#5E5E66' }
