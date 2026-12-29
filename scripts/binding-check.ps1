#requires -Version 7.2
# Compare the order overlay, native priority and ZIP save checks with the game file. Read-only.
# The unit tests use synthetic memory. Only this script finds a wrong byte in the source.
[CmdletBinding()]
param([string]$Exe = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe')
$ErrorActionPreference = 'Stop'
$expected = '3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28'
if ((Get-FileHash -LiteralPath $Exe -Algorithm SHA256).Hash -ne $expected) { throw 'Unsupported game build.' }
$data = [IO.File]::ReadAllBytes($Exe)
$pe = [BitConverter]::ToInt32($data, 0x3c)
$count = [BitConverter]::ToUInt16($data, $pe + 6)
$table = $pe + 24 + [BitConverter]::ToUInt16($data, $pe + 20)
$sections = 0..($count - 1) | ForEach-Object {
    $at = $table + 40 * $_
    @{ rva = [BitConverter]::ToInt32($data, $at + 12); size = [BitConverter]::ToInt32($data, $at + 16)
       file = [BitConverter]::ToInt32($data, $at + 20) }
}
$source = ('native_actions.cpp', 'native_priority.hpp' | ForEach-Object {
    Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot "../src/$_")
}) -join "`n"
$patterns = @{}
foreach ($m in [regex]::Matches($source, 'constexpr Byte (\w+)\[\]\{([^}]*)\}')) {
    $patterns[$m.Groups[1].Value] = [byte[]]([regex]::Matches($m.Groups[2].Value, '0x[0-9a-f]+') |
        ForEach-Object { [Convert]::ToByte($_.Value, 16) })
}
$checks = [regex]::Matches($source, 'matches\(0x([0-9a-f]+), (\w+)\)')
if ($checks.Count -eq 0 -or $checks.Count -ne $patterns.Count) { throw 'Cannot read the patterns from the source.' }
$inventory = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../src/native_inventory.cpp')
$flag = [regex]::Match($inventory, 'constexpr size_t zipFlag = 0x([0-9a-f]+);')
$zip = [regex]::Match($inventory, 'constexpr Byte check\[\]\{([^}]*)\};\s+for \(auto rva : \{([^}]*)\}\)')
if (!$flag.Success -or !$zip.Success) { throw 'Cannot read the ZIP flag checks from the source.' }
$patterns.zip = [byte[]]([regex]::Matches($zip.Groups[1].Value, '0x[0-9a-f]+') |
    ForEach-Object { [Convert]::ToByte($_.Value, 16) })
if ($patterns.zip.Length -ne 7 -or
    [BitConverter]::ToUInt32($patterns.zip, 2) -ne [Convert]::ToUInt32($flag.Groups[1].Value, 16)) {
    throw 'The ZIP flag offset differs from the native field check.'
}
$sites = [regex]::Matches($zip.Groups[2].Value, '0x([0-9a-f]+)U')
if ($sites.Count -ne 2) { throw 'Expected two ZIP flag checks.' }
$targets = foreach ($m in $checks) { @{ offset = $m.Groups[1].Value; name = $m.Groups[2].Value } }
$targets += foreach ($m in $sites) { @{ offset = $m.Groups[1].Value; name = 'zip' } }
$failed = 0
foreach ($target in $targets) {
    $rva = [Convert]::ToInt32($target.offset, 16)
    $want = $patterns[$target.name]
    $s = $sections | Where-Object { $rva -ge $_.rva -and $rva + $want.Length -le $_.rva + $_.size }
    if (!$s) { throw "RVA $($target.offset) is not in the file." }
    $at = $rva - $s.rva + $s.file
    $same = [Convert]::ToHexString($data, $at, $want.Length) -eq [Convert]::ToHexString($want)
    if (!$same) { $failed++ }
    '{0} {1} {2}' -f $target.offset, $target.name, ($same ? 'match' : 'DIFFERENT')
}
if ($failed) { throw "$failed patterns are different from the game file." }
