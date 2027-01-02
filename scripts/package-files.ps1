# Run from the repository root.
param([Parameter(Mandatory)][string]$Dll)
$icons = 'media_soviet/gui/mbf/connections'
$files = [ordered]@{
    'plugins/ModularFramework.dll' = $dll
    'plugins/ModularFramework.ini' = 'config/ModularFramework.ini'
    'THIRD-PARTY-LICENSES.txt' = 'build/Release/THIRD-PARTY-LICENSES.txt'
    'INSTALL.txt' = 'INSTALL.txt'
    'LICENSE' = 'LICENSE'
    'README.txt' = 'docs/player-guide.txt'
    'previewimage.png' = 'artwork/thumbnail/previewimage.png'
}
foreach ($group in 'connections','transformers') {
    foreach ($png in Get-ChildItem "artwork/$group/$icons/*.png") {
        $files.Add("$icons/$($png.Name)", $png.FullName)
    }
}
if ($files.Count -ne 23) { throw 'Expected 16 icons.' }
$files
