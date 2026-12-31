$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$schema=Join-Path $root 'schema/profiles.schema.json'
$example=Get-Content -Raw -LiteralPath (Join-Path $root 'examples/package/buildings.jsonc')
if (!(Get-Command Test-Json).Parameters.ContainsKey('Options')) {throw 'Use PowerShell with Test-Json -Options.'}
function Test-ProfileExample([string]$Content){
    try {
        return Test-Json -Json $Content -SchemaFile $schema -Options IgnoreComments,AllowTrailingCommas -ErrorAction Stop
    }catch{ return $false }
}
function Edit-Example([string]$Old,[string]$New){
    if (!$example.Contains($Old)) {throw "The example does not contain $Old"}
    return $example.Replace($Old,$New)
}
$cases=@(
@('complete', $true,$example),
@('workshop asset', $true,(Edit-Example 'coal_processing' '1234/My building')),
@('type zero', $true,(Edit-Example '"type": 6' '"type": 0')),
@('no type', $true,(Edit-Example '"type": 6,' '')),
@('base zero', $true,(Edit-Example '"type": 6' '"type": 6, "baseProduction": 0')),
@('base one', $true,(Edit-Example '"type": 6' '"type": 6, "baseProduction": 1')),
@('base half', $true,(Edit-Example '"type": 6' '"type": 6, "baseProduction": 0.5')),
@('base below', $false,(Edit-Example '"type": 6' '"type": 6, "baseProduction": -0.1')),
@('base above', $false,(Edit-Example '"type": 6' '"type": 6, "baseProduction": 1.1')),
@('base text', $false,(Edit-Example '"type": 6' '"type": 6, "baseProduction": "0"')),
@('empty', $false,'{}'),
@('no profiles', $false,'{"version":1,"profiles":[]}'),
@('unknown', $false,(Edit-Example '"asset"' '"assets"')),
@('version', $false,(Edit-Example '"version": 1' '"version": 2')),
@('asset slash', $false,(Edit-Example 'coal_processing' 'coal/processing')),
@('asset length', $false,(Edit-Example 'coal_processing' ('a'*64))),
@('negative type', $false,(Edit-Example '"type": 6' '"type": -1')),
@('capacity', $false,(Edit-Example '"capacity": 4' '"capacity": 129')),
@('count', $false,(Edit-Example '"count": 1' '"count": 0')),
@('label length', $false,(Edit-Example 'Machines' ('a'*32))),
@('label text', $false,(Edit-Example 'Machines' 'Mašiny')),
@('details length', $false,(Edit-Example 'Output +20%. Electricity use goes up.' ('a'*60))),
@('effect length', $false,(Edit-Example '["Output +20%"]' ('["'+('a'*29)+'"]'))),
@('effect count', $false,(Edit-Example '["Output +20%"]' '["a","b","c"]')),
@('requirements', $true,(Edit-Example '"effects": ["Output +20%"]' ('"requirements": ["'+('a'*160)+'","B","C","D","E","F","G","H"]'))),
@('empty requirements', $false,(Edit-Example '"effects": ["Output +20%"]' '"requirements": []')),
@('blank requirement', $false,(Edit-Example '"effects": ["Output +20%"]' '"requirements": ["  "]')),
@('invalid requirement', $false,(Edit-Example '"effects": ["Output +20%"]' '"requirements": ["a\nb"]')),
@('requirement length', $false,(Edit-Example '"effects": ["Output +20%"]' ('"requirements": ["'+('a'*161)+'"]'))),
@('requirement count', $false,(Edit-Example '"effects": ["Output +20%"]' '"requirements": ["A","B","C","D","E","F","G","H","I"]')),
@('workdays', $false,(Edit-Example '"workdays": 4' '"workdays": 0')),
@('tonnes', $false,(Edit-Example '"steel": 1.5' '"steel": 1000001')),
@('other material', $true,(Edit-Example '"steel"' '"wood"')),
@('material text', $false,(Edit-Example '"steel"' '"two words"')),
@('material length', $false,(Edit-Example '"steel"' ('"'+('a'*32)+'"'))),
@('not cargo', $false,(Edit-Example '"steel"' '"workers"')),
@('ten materials', $false,(Edit-Example '"steel": 1.5' '"a":1,"b":1,"c":1,"d":1,"e":1,"f":1,"g":1,"h":1,"i":1,"j":1'))
)
foreach($name in 'steel','bricks','boards','prefabpanels','concrete','gravel','asphalt','mcomponents','ecomponents'){
    $cases+=,@("material $name", $true,('{"version":1,"profiles":[{"asset":"a","groups":[{"category":"a:b","label":"B","capacity":1}],"modules":[{"equipment":"a:c","details":"C","bill":{"workdays":1,"materials":{"'+$name+'":1}}}]}]}'))
}
function New-Replacement([string]$List){
    return '{"version":1,"profiles":[{"asset":"a","groups":[{"category":"a:b","label":"B","capacity":1}],"modules":[{"equipment":"a:c","details":"C"},{"equipment":"a:d","details":"D","replacements":'+$List+'}]}]}'
}
$old='{"equipment":"a:c","bill":{"workdays":1,"materials":{"steel":1}}}'
$cases+=,@('replacement', $true,(New-Replacement "[$old]"))
$cases+=,@('no replacements', $false,(New-Replacement '[]'))
$cases+=,@('replacement without bill', $false,(New-Replacement '[{"equipment":"a:c"}]'))
$cases+=,@('replacement without equipment', $false,(New-Replacement '[{"bill":{"workdays":1}}]'))
$cases+=,@('replacement field', $false,(New-Replacement '[{"equipment":"a:c","bill":{"workdays":1},"level":1}]'))
$cases+=,@('replacement workdays', $false,(New-Replacement '[{"equipment":"a:c","bill":{"workdays":0}}]'))
foreach($case in $cases){
    $actual=Test-ProfileExample $case[2]
    if($actual -ne $case[1]){throw "Unexpected schema result for $($case[0])"}
    [pscustomobject]@{test=$case[0];accepted=$actual}
}
