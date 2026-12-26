$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$schema=Join-Path $root 'schema/equipment.schema.json'
$example=Get-Content -Raw -LiteralPath (Join-Path $root 'examples/equipment.jsonc')
if (!(Get-Command Test-Json).Parameters.ContainsKey('Options')) {throw 'Use PowerShell with Test-Json -Options.'}
function Test-DefinitionSchema([string]$Content){
    try {
        return Test-Json -Json $Content -SchemaFile $schema -Options IgnoreComments,AllowTrailingCommas -ErrorAction Stop
    }catch{ return $false }
}
$cases=@(
@('complete', $true,$example),
@('standard', $true, '{"version":1,"equipment":[{"id":"sample:engine","category":"demo:shared","slots":3}]}'),
@('empty', $false, '{"version":1,"equipment":[]}'),
@('unknown', $false,$example.Replace('"slots"','"slot"')),
@('limit', $false,$example.Replace('"limit": 1','"limit": 0')),
@('float slots', $false,$example.Replace('"slots": 2','"slots": 1.01')),
@('overlarge', $false,$example.Replace('"slots": 2','"slots": 4294967296')),
@('version', $false,$example.Replace('"version": 1','"version": 7')),
@('blank', $false,$example.Replace('"Main drive"','""')),
@('malformed ID', $false,$example.Replace('sample:drive','sample:drv:')),
@('missing message', $false,$example.Replace('"message":','"title":')),
@('missing bounds', $false,$example.Replace('"min": 1,','')),
@('two checks', $false,$example.Replace('"min": 0.1','"equipment":"sample:engine", "min": 1')),
@('float count', $false,$example.Replace('"equipment": "sample:drive", "min": 1','"equipment": "sample:drive", "min": 1.5')),
@('duplicate exclusions', $false,$example.Replace('"limit": 1','"excludes":["a:b","a:b"]')),
@('keep electricity', $true,$example.Replace('"electricity":"scale"','"electricity":"keep"')),
@('missing electricity', $false,$example.Replace(',"electricity":"scale"','')),
@('invalid electricity', $false,$example.Replace('"electricity":"scale"','"electricity":"half"')),
@('number electricity', $false,$example.Replace('"electricity":"scale"','"electricity":1')),
@('misplaced electricity', $false,$example.Replace('mbf:production_rate','heat:tank_capacity')),
@('other property', $true,$example.Replace('mbf:production_rate','heat:tank_capacity').Replace(',"electricity":"scale"','')),
@('building wear', $true,$example.Replace('"input": "machine"','"input": "building"')),
@('default share', $true,$example.Replace(', "repairShare": 0.25','')),
@('zero share', $true,$example.Replace('"repairShare": 0.25','"repairShare": 0')),
@('full share', $true,$example.Replace('"repairShare": 0.25','"repairShare": 1')),
@('unknown wear input', $false,$example.Replace('"input": "machine"','"input": "use"')),
@('missing wear input', $false,$example.Replace('"input": "machine", ','')),
@('unknown wear field', $false,$example.Replace('"repairShare"','"share"')),
@('negative share', $false,$example.Replace('"repairShare": 0.25','"repairShare": -0.1')),
@('large share', $false,$example.Replace('"repairShare": 0.25','"repairShare": 1.1')),
@('text share', $false,$example.Replace('"repairShare": 0.25','"repairShare": "0.25"')),
@('wear not object', $false,$example.Replace('{"input": "machine", "repairShare": 0.25}','"machine"'))
)
$report=foreach($case in $cases){
$ok=Test-DefinitionSchema $case[2]
if($ok -ne $case[1]){throw "Unexpected schema result $($case[0]) = $ok"}
[pscustomobject]@{test=$case[0];accepted=$ok}
}
$report
