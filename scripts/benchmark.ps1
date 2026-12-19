#requires -Version 7.2
param([ValidateRange(1,1000)][int]$Repetitions = 5)
$ErrorActionPreference = 'Stop'
& "$PSScriptRoot/verify.ps1" -Preset bench
$dir = Join-Path $PSScriptRoot '../build/bench'
& "$dir/offline_benchmark.exe" "--benchmark_repetitions=$Repetitions" '--benchmark_out_format=json' "--benchmark_out=$dir/results.json"
if ($LASTEXITCODE) { throw 'Benchmark failed.' }
