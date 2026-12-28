#requires -Version 7.2
# Export the connection icons on Windows with PowerShell in STA mode.
using namespace System.Windows
using namespace System.Windows.Media
using namespace System.Windows.Media.Imaging

[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore
$target = Join-Path $PSScriptRoot 'media_soviet/gui/mbf/connections'
New-Item -ItemType Directory -Force -Path $target | Out-Null

# A shared arrow points into the equipment. Turn it 180 degrees for output.
$arrow = [Geometry]::Parse('M 52,44 L 52,12 62,22 79,5 91,17 74,34 84,44 Z')
$rim = [Pen]::new([Brush]'#FFF3D7', 9)
$edge = [Pen]::new([Brush]'#221E1A', 6)
$rim.LineJoin = $edge.LineJoin = [PenLineJoin]::Round

function Export-ConnectionIcon([BitmapImage]$Equipment, [string]$Name, [string]$Direction) {
    $visual = [DrawingVisual]::new()
    $drawing = $visual.RenderOpen()
    if (!$Direction) {
        $drawing.DrawImage($Equipment, [Rect]::new(0, 0, 96, 96))
    } else {
        $drawing.DrawImage($Equipment, [Rect]::new(0, 12, 84, 84))
        $fill = [Brush]'#75EA4D'
        if ($Direction -eq 'output') {
            $drawing.PushTransform([RotateTransform]::new(180, 71.5, 24.5))
            $fill = [Brush]'#FF932B'
        }
        $drawing.DrawGeometry($null, $rim, $arrow)
        $drawing.DrawGeometry($null, $edge, $arrow)
        $drawing.DrawGeometry($fill, $null, $arrow)
        if ($Direction -eq 'output') { $drawing.Pop() }
        $Name += "_$Direction"
    }
    $drawing.Close()
    $bitmap = [RenderTargetBitmap]::new(96, 96, 96, 96, [PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $png = [PngBitmapEncoder]::new()
    $png.Frames.Add([BitmapFrame]::Create($bitmap))
    $stream = [IO.File]::Create((Join-Path $target "$Name.png"))
    try { $png.Save($stream) } finally { $stream.Dispose() }
}

foreach ($family in 'heating_small','heating_big','waterpipe','sewage','steam','pipe','bulk','conveyor') {
    $heating = $family.StartsWith('heating_')
    $image = [BitmapImage]::new()
    $image.BeginInit()
    $image.UriSource = [Uri]::new((Join-Path $PSScriptRoot "source/$family.png"))
    $image.DecodePixelWidth = if ($heating) { 96 } else { 84 }
    $image.CacheOption = [BitmapCacheOption]::OnLoad
    $image.EndInit()
    if ($heating) {
        Export-ConnectionIcon $image $family ''
    } else {
        Export-ConnectionIcon $image $family 'input'
        Export-ConnectionIcon $image $family 'output'
    }
}
