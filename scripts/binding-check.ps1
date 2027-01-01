#requires -Version 7.2
# Compare native hook signatures and direct calls with the game file. Read-only.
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
$assignment = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../src/native_installation.cpp')
$bytes = [regex]::Match($assignment, 'constexpr Byte assign\[\]\{([^}]*)\}')
$address = [regex]::Match($assignment, 'install_chain\(host, 0x([0-9a-f]+), assign,')
if (!$bytes.Success -or !$address.Success) { throw 'Cannot read the category assignment binding.' }
$patterns.assign = [byte[]]([regex]::Matches($bytes.Groups[1].Value, '0x[0-9a-f]+') |
    ForEach-Object { [Convert]::ToByte($_.Value, 16) })
$targets += @{ offset = $address.Groups[1].Value; name = 'assign' }
# Read the same tables that supply the runtime guards.
function Get-SourceText($name) {
    Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot "../src/$name")
}
function Get-GuardBytes($text, $name) {
    $array = [regex]::Match($text, "constexpr (?:Byte|unsigned char) $name\[\]\{([^}]+)\}")
    if (!$array.Success) { throw "Missing byte array $name." }
    [byte[]]($array.Groups[1].Value.Split(',') | ForEach-Object { [byte]$_.Trim() })
}
foreach ($group in @(
    @{file='native_people_hooks.cpp'; prefix='\{Route::\w+,\s*'; count=34}
    @{file='native_utilities_hooks.cpp'; prefix='(?:bind_request\(host,\s*|\{)'; count=5}
    @{file='native_storage_hooks.cpp'; prefix='cabinUnload\('; count=2}
)) {
    $text = Get-SourceText $group.file
    $reads = [regex]::Matches($text, $group.prefix + '0x([\da-fA-F]+),\s*(\w+),\s*mbf_')
    if ($reads.Count -ne $group.count) { throw "Check the hook table in $($group.file)." }
    foreach ($read in $reads) {
        $key = "$($group.file)/$($read.Groups[2].Value)"
        $patterns[$key] = [byte[]](Get-GuardBytes $text $read.Groups[2].Value)
        $targets += @{offset=$read.Groups[1].Value; name=$key}
    }
}

foreach ($guard in @(
    @{file='native_waste.cpp'; name='copy'}
    @{file='waste_bins.hpp'; name='deposit'}
    @{file='native_waste.cpp'; name='cleanup'}
)) {
    $waste = Get-SourceText $guard.file
    $location = [regex]::Match($waste, "constexpr unsigned $($guard.name)Rva = 0x([\da-fA-F]+);")
    if (!$location.Success) { throw "Cannot find the waste binding $($guard.name)." }
    $key = "waste/$($guard.name)"
    $patterns[$key] = [byte[]](Get-GuardBytes $waste "$($guard.name)Entry")
    $targets += @{offset=$location.Groups[1].Value; name=$key}
}

$readPattern = '\{0x([\da-fA-F]+),\s*"((?:\\x[\da-fA-F]{2})+)"sv\}'
foreach ($file in 'cargo_progress.hpp','cargo_progress.cpp') {
    $reads = [regex]::Matches((Get-SourceText $file), $readPattern)
    if ($reads.Count -ne ($file.EndsWith('.hpp') ? 26 : 1)) { throw "Check cargo sites in $file." }
    foreach ($read in $reads) {
        $offset = $read.Groups[1].Value
        $patterns["cargo/$offset"] = [Convert]::FromHexString($read.Groups[2].Value.Replace('\x',''))
        $targets += @{offset=$offset; name="cargo/$offset"}
    }
}

# Each initial read can skip the powered path. Check its original branch target.
$pairs = [regex]::Matches((Get-SourceText 'cargo_progress.hpp'),
    "\{$readPattern,\s*$readPattern,\s*(0x[\da-fA-F]+|0)\}")
if ($pairs.Count -ne 13) { throw 'Check the cargo path table.' }
foreach ($pair in $pairs) {
    $offset = $pair.Groups[1].Value
    $code = $patterns["cargo/$offset"]
    $site = [Convert]::ToInt32($offset, 16)
    $next = $site + $code.Length
    $branch = if ($code[2] -eq 0x0F -and $code[3] -eq 0x85) {
        $site + 8 + [BitConverter]::ToInt32($code, 4)
    } elseif ($code[-2] -eq 0x76) {
        $next + [sbyte]$code[-1]
    } elseif ($code[-6] -eq 0x0F -and $code[-5] -eq 0x86) {
        $next + [BitConverter]::ToInt32($code, $code.Length - 4)
    } else { 0 }
    if ($branch -ne [int]$pair.Groups[5].Value) { throw "Wrong cargo branch at $offset." }
}

$production = Get-SourceText 'native_production.cpp'
$zipSource = Get-SourceText 'native_zip.cpp'
$zipHeader = Get-SourceText 'native_zip.hpp'
$zipAddresses = @{}
foreach ($item in [regex]::Matches($zipHeader, '(zipLoad\w+)\s*=\s*(0x[\da-fA-F]+)')) {
    $zipAddresses[$item.Groups[1].Value] = [int]$item.Groups[2].Value
}
foreach ($read in [regex]::Matches($zipSource, 'rip_read\(host, (0x[\da-fA-F]+), (\w+), (\w+)\)')) {
    $site = [int]$read.Groups[1].Value
    $opcode = [byte[]](Get-GuardBytes $zipSource $read.Groups[2].Value)
    $destination = $zipAddresses[$read.Groups[3].Value]
    if (!$destination) { throw 'Missing ZIP read target.' }
    $key = "zip/read/$site"
    $patterns[$key] = [byte[]]($opcode + [BitConverter]::GetBytes([int]($destination - $site - $opcode.Length - 4)))
    $targets += @{offset=$site.ToString('X'); name=$key}
}
if (@($patterns.Keys | Where-Object { $_ -like 'zip/read/*' }).Count -ne 2) { throw 'Check ZIP reads.' }
foreach ($guard in [regex]::Matches($zipSource, 'matches\(host, (0x[\da-fA-F]+), (pack\w+)\)')) {
    $site = [int]$guard.Groups[1].Value
    $name = $guard.Groups[2].Value
    $key = "zip/$name"
    $patterns[$key] = [byte[]](Get-GuardBytes $zipSource $name)
    $targets += @{offset=$site.ToString('X'); name=$key}
}
if (@($patterns.Keys | Where-Object { $_ -like 'zip/pack*' }).Count -ne 2) { throw 'Check ZIP packer guards.' }
$header = Get-SourceText 'native_production.hpp'
$addresses = @{}
foreach ($item in [regex]::Matches($header, '(\w+)\s*=\s*(0x[\da-fA-F]+)')) {
    $addresses[$item.Groups[1].Value] = [int]$item.Groups[2].Value
}
$patterns.workdayEntry = [byte[]](Get-GuardBytes $production 'workdayEntry')
$targets += @{offset=$addresses.mineWorkday.ToString('X'); name='workdayEntry'}
function Add-CallCheck([int]$site, [int]$destination) {
    if (!$site -or !$destination) { throw 'Missing production call address.' }
    $offset = $site.ToString('X')
    $patterns["call/$offset"] = [byte[]](@(0xE8) + [BitConverter]::GetBytes([int]($destination - $site - 5)))
    @{offset=$offset; name="call/$offset"}
}
# Check both original targets on disk, even when a plugin owns the import call at runtime.
$extractor = [regex]::Match($zipSource, 'call_to\(host, (0x[\da-fA-F]+), (0x[\da-fA-F]+)\)')
$importCall = [regex]::Match($zipSource, 'shared_import\(host, (0x[\da-fA-F]+), (0x[\da-fA-F]+)\)')
foreach ($call in $extractor, $importCall) {
    if (!$call.Success) { throw 'Check ZIP load calls.' }
    $targets += Add-CallCheck $call.Groups[1].Value $call.Groups[2].Value
}
$packer = [regex]::Match($zipSource, '\{(0x[\da-fA-F]+), (0x[\da-fA-F]+), std::bit_cast<const void\*>\(callback\), previous\}')
if (!$packer.Success) { throw 'Cannot find ZIP packer call.' }
$targets += Add-CallCheck $packer.Groups[1].Value $packer.Groups[2].Value
$calls = [regex]::Matches($production, 'calls_to\(host, (\w+), (\w+)\)')
if ($calls.Count -ne 6) { throw 'Check production call guards.' }
foreach ($call in $calls) {
    $targets += Add-CallCheck $addresses[$call.Groups[1].Value] $addresses[$call.Groups[2].Value]
}
$targets += Add-CallCheck $addresses.windowCall $addresses.windowRva
$rows = [regex]::Match($header, 'rowCalls\[\]\{([^}]+)\}').Groups[1].Value.Split(',')
if ($rows.Count -ne 8) { throw 'Check production row calls.' }
foreach ($row in $rows) { $targets += Add-CallCheck $row.Trim() $addresses.rowRva }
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
