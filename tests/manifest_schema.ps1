$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$schema=Join-Path $root 'schema/manifest.schema.json'
$example=Get-Content -Raw -LiteralPath (Join-Path $root 'examples/manifest.jsonc')
if (!(Get-Command Test-Json).Parameters.ContainsKey('Options')) {throw 'Use PowerShell with Test-Json -Options.'}
function Test-ManifestExample([string]$Content){
    try {
        return Test-Json -Json $Content -SchemaFile $schema -Options IgnoreComments,AllowTrailingCommas -ErrorAction Stop
    }catch{ return $false }
}
$cases=@(
@('complete', $true,$example),
@('standard', $true, '{"format":1,"id":"normal","version":"1.0.2","definitions":["中文/parts.json"]}'),
@('dependency', $true, $example.Replace('"requires": []','"requires": [{"id":"drive","min":"1.0.0","before":"2.0.0"}]')),
@('empty', $false, '{}'),
@('unknown', $false,$example.Replace('"format"','"formats"')),
@('wrong format', $false,$example.Replace('"format": 1','"format": 2')),
@('version', $false,$example.Replace('0.1.0','1.2')),
@('leading zero', $false,$example.Replace('0.1.0','1.02.0')),
@('plugin only', $true,$example.Replace('["equipment.jsonc"]','[]')),
@('no definitions', $false,'{"format":1,"id":"normal","version":"1.0.2"}'),
@('buildings', $true,'{"format":1,"id":"normal","version":"1.0.2","definitions":[],"buildings":["b.jsonc"]}'),
@('buildings only', $false,'{"format":1,"id":"normal","version":"1.0.2","buildings":["b.jsonc"]}'),
@('building path', $false,'{"format":1,"id":"normal","version":"1.0.2","definitions":[],"buildings":["../b.jsonc"]}'),
@('duplicate buildings', $false,'{"format":1,"id":"normal","version":"1.0.2","definitions":[],"buildings":["b.json","b.json"]}'),
@('blank', $false,$example.Replace('"sample"','""')),
@('bad namespace', $false,$example.Replace('"sample"','"a:b"')),
@('duplicate files', $false,$example.Replace('["equipment.jsonc"]','["a.json","a.json"]')),
@('absolute', $false,$example.Replace('equipment.jsonc','C:/parts.jsonc')),
@('parent', $false,$example.Replace('equipment.jsonc','parts/../other.json')),
@('code', $false,$example.Replace('equipment.jsonc','tool.exe')),
@('dependency range', $false,$example.Replace('"optional": []','"optional": [{"id":"abc","min":"0.1"}]')),
@('empty dependency', $false,$example.Replace('"optional": []','"optional": [{}]')),
@('conflict', $false,$example.Replace('"conflicts": []','"conflicts": ["x","x"]'))
)
foreach($case in $cases){
    $actual=Test-ManifestExample $case[2]
    if($actual -ne $case[1]){throw "Unexpected schema result for $($case[0])"}
    [pscustomobject]@{test=$case[0];accepted=$actual}
}
