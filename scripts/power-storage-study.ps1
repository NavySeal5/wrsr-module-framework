#requires -Version 7.2
# Offline example for docs/power-storage.md. One source and one receiver.
# All amounts use native recipe units. The example has no conversion loss.
$ErrorActionPreference = 'Stop'

function Measure-StorageStep {
    param([decimal]$Opening, [decimal]$Generated, [decimal]$Battery,
          [decimal]$Step, [decimal]$Demand, [decimal]$Line, [decimal]$Factor)
    # Generated is the amount already accepted by the native recipe.
    # Demand, Line and the battery rate are amounts per simulation time unit.
    $rating = 0.25d
    $capacity = 3d
    $rate = 0.10d
    $stock = $Opening + $Generated
    if ($stock -gt $rating) { throw 'The example exceeds the native buffer.' }
    $limit = [Math]::Min($rating, [Math]::Min($Demand, $Line)) * $Step
    $native = [Math]::Min($stock, $limit) * $Factor
    $stock -= $native
    $out = [Math]::Min($limit - $native, [Math]::Min($Battery, $rate * $Step))
    $charge = 0d
    if ($out -eq 0) {
        # Keep the opening stock and at least half the native buffer.
        $extra = [Math]::Max(0d, $stock - [Math]::Max($Opening, $rating / 2d))
        $charge = [Math]::Min($extra, [Math]::Min($capacity - $Battery, $rate * $Step))
    }
    $stock -= $charge
    $remaining = $Battery + $charge - $out
    $sent = $native + $out
    if ($stock -lt 0 -or $remaining -lt 0 -or $remaining -gt $capacity -or
        $sent -gt $limit -or $Opening + $Battery + $Generated -ne $stock + $remaining + $sent) {
        throw 'Power limit or energy balance error.'
    }
    [pscustomobject]@{ Stock = $stock; Battery = $remaining; Sent = $sent }
}

function Test-StorageStep {
    param($Case, $Inputs, $Stock, $Battery, $Sent)
    $result = Measure-StorageStep @Inputs
    if ($result.Stock -ne $Stock -or $result.Battery -ne $Battery -or $result.Sent -ne $Sent) {
        throw "$Case failed. $result"
    }
    "PASS $Case"
}

# Each row gives the inputs in parameter order, then final stock, charge and delivery.
Test-StorageStep 'Surplus'         @(0.20d, 0.025d, 0, 0.1d, 0.05d, 1, 1) 0.21d 0.01d 0.005d
Test-StorageStep 'Reserve floor'   @(0.11d, 0.020d, 0, 0.1d, 0,    1, 1) 0.125d 0.005d 0
Test-StorageStep 'Full battery'    @(0.20d, 0.025d, 3, 0.1d, 0,    1, 1) 0.225d 3 0
Test-StorageStep 'Plant at rating' @(0.20d, 0.025d, 3, 0.1d, 1,    1, 1) 0.20d 3 0.025d
Test-StorageStep 'Partial supply'  @(0.10d, 0,     1, 0.1d, 0.20d, 1, 0.8d) 0.084d 0.996d 0.020d
Test-StorageStep 'Line limit'      @(0.05d, 0,     1, 0.1d, 1, 0.04d, 0) 0.05d 0.996d 0.004d
Test-StorageStep 'Disconnected'    @(0.05d, 0,     1, 0.1d, 1,    0, 0) 0.05d 1 0
Test-StorageStep 'Pause'           @(0.05d, 0,     1, 0,   1,    1, 0) 0.05d 1 0
Test-StorageStep 'Empty battery'   @(0.05d, 0,     0, 0.1d, 1,    1, 0) 0.05d 0 0

foreach ($step in 0.1d, 0.25d) {
    $charge = 3d
    $total = 0d
    for ($time = 0d; $time -lt 30d; $time += $step) {
        $result = Measure-StorageStep 0 0 $charge $step 1 1 0
        $total += $result.Sent
        $charge = $result.Battery
    }
    if ($charge -ne 0 -or $total -ne 3) { throw "Incorrect delivery at step $step" }
    "PASS Stopped plant delivered $total units in 30 time units at step $step"
}
