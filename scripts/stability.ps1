#requires -Version 7.2
param([ValidateRange(1,1000)][int]$Repeat = 10, [switch]$Full)
$ErrorActionPreference = 'Stop'
# Phase 1 tests process repeatability. Long simulated runs require the future core.
& "$PSScriptRoot/verify.ps1" -Preset RelWithDebInfo -Full:$Full -Repeat $Repeat
