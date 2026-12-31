#requires -Version 7.2
param([ValidateRange(1,1000)][int]$Repeat = 10, [switch]$Full)
$ErrorActionPreference = 'Stop'
# Repeat the offline tests in separate processes.
& "$PSScriptRoot/verify.ps1" -Preset RelWithDebInfo -Full:$Full -Repeat $Repeat
