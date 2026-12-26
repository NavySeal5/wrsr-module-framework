$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$schema=Join-Path $root 'schema/building.schema.json'
if (!(Get-Command Test-Json).Parameters.ContainsKey('Options')) {throw 'Use PowerShell with Test-Json -Options.'}
function Test-Building([string]$Content){
    try {
        return Test-Json -Json $Content -SchemaFile $schema -Options IgnoreComments,AllowTrailingCommas -ErrorAction Stop
    }catch{ return $false }
}
$spots='"connections":[{"id":"a","accepts":["PIPE_OUTPUT"],"position":[0,0,1],"directionPoint":[0,0,0]}]'
function New-Case([string]$Costs){ return '{'+$spots+',"connectionCosts":'+$Costs+'}' }
$cases=@(
@('free default', $true,(New-Case '{"DEFAULT":"FREE"}')),
@('bill', $true,(New-Case '{"PIPE_OUTPUT":{"workdays":5,"materials":{"steel":1}}}')),
@('work only', $true,(New-Case '{"DEFAULT":{"workdays":1}}')),
@('unknown key', $false,(New-Case '{"PIPE":"FREE"}')),
@('unknown text', $false,(New-Case '{"DEFAULT":"free"}')),
@('no workdays', $false,(New-Case '{"DEFAULT":{}}')),
@('zero workdays', $false,(New-Case '{"DEFAULT":{"workdays":0}}')),
@('other material', $true,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"wood":1,"my.mod-resource_2":1}}}')),
@('long material', $true,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa":1}}}')),
@('material length', $false,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa":1}}}')),
@('material text', $false,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"two words":1}}}')),
@('not cargo', $false,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"eletric":1}}}')),
@('nine materials', $true,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"a":1,"b":1,"c":1,"d":1,"e":1,"f":1,"g":1,"h":1,"i":1}}}')),
@('ten materials', $false,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"a":1,"b":1,"c":1,"d":1,"e":1,"f":1,"g":1,"h":1,"i":1,"j":1}}}')),
@('tonnes', $false,(New-Case '{"DEFAULT":{"workdays":1,"materials":{"steel":1000001}}}')),
@('bill property', $false,(New-Case '{"DEFAULT":{"workdays":1,"money":1}}'))
)
foreach($file in Get-ChildItem (Join-Path $root 'examples/buildings') -Recurse -Filter mbf.building.jsonc){
    $cases+=,@("example $($file.Directory.Name)", $true,(Get-Content -Raw -LiteralPath $file.FullName))
}
foreach($case in $cases){
    $actual=Test-Building $case[2]
    if($actual -ne $case[1]){throw "Unexpected schema result for $($case[0])"}
    [pscustomobject]@{test=$case[0];accepted=$actual}
}
