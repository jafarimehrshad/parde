# Measures what a running wallpaper costs: its own CPU, memory and GPU use, and
# the GPU use of Windows' desktop compositor (dwm), averaged over some seconds.
#
#   .\measure.ps1 -Seconds 60              the running Parde
#   .\measure.ps1 -Seconds 60 -NoApp       only the compositor, for comparison
#
# "Busiest engine" is the number Task Manager shows for a GPU.

param(
    [int]$Seconds = 30,
    [string]$Name = 'parde',
    [switch]$NoApp,
    [string]$Label = ''
)

# Windows counts ordinary CPU time in ticks and misses work that is over in a
# moment, which is all a light app does. Cycles are exact.
Add-Type -Namespace Parde -Name Cycles -MemberDefinition @'
[DllImport("kernel32.dll")] public static extern bool QueryProcessCycleTime(IntPtr process, out ulong cycles);
'@
function Get-Cycles($process) { $n = [uint64]0; [void][Parde.Cycles]::QueryProcessCycleTime($process.Handle, [ref]$n); [double]$n }

$cores = [Environment]::ProcessorCount
$hertz = 1e6 * (Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0').'~MHz'
$dwmId = (Get-Process dwm | Select-Object -First 1).Id
$app = $null
if (-not $NoApp) {
    $app = Get-Process $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $app) { Write-Error "$Name is not running"; exit 1 }
}

# dwm's CPU time is not readable without elevation, so it comes from a counter.
$paths = @('\GPU Engine(*)\Utilization Percentage', '\Process(dwm*)\% Processor Time')
$cyclesBefore = if ($app) { Get-Cycles $app } else { 0 }
$clock = [Diagnostics.Stopwatch]::StartNew()
$samples = @(Get-Counter $paths -SampleInterval 1 -MaxSamples $Seconds -ErrorAction SilentlyContinue)
$cyclesAfter = if ($app) { Get-Cycles $app } else { 0 }
$elapsed = $clock.Elapsed.TotalSeconds

$use = @{}
$dwmCpu = 0.0
foreach ($set in $samples) {
    foreach ($c in $set.CounterSamples) {
        if ($c.InstanceName -match '^pid_(\d+)_luid_\w+?_(0x\w+?)_phys_\d+_eng_(\d+)_engtype_(.*)$') {
            $id = [int]$Matches[1]
            $who = if ($id -eq $dwmId) { 'dwm' } elseif ($app -and $id -eq $app.Id) { $Name } else { continue }
            $use["$who|$($Matches[2])|$($Matches[4])#$($Matches[3])"] += $c.CookedValue
        } elseif ($c.Path -like '*% processor time') {
            $dwmCpu += $c.CookedValue
        }
    }
}

"--- $Label ($($samples.Count) samples, $([math]::Round($elapsed)) s)"
if ($app) {
    $app.Refresh()
    $cpu = ($cyclesAfter - $cyclesBefore) / $hertz / $elapsed
    '{0,-8} CPU {1:N2}% of all cores ({2:N1}% of one core), private memory {3:N0} MB, working set {4:N0} MB, threads {5}' -f `
        $Name, (100 * $cpu / $cores), (100 * $cpu), ($app.PrivateMemorySize64 / 1MB), ($app.WorkingSet64 / 1MB), $app.Threads.Count
}
'{0,-8} CPU {1:N2}% of all cores' -f 'dwm', ($dwmCpu / $samples.Count / $cores)
$use.GetEnumerator() | Where-Object { $_.Value / $samples.Count -ge 0.05 } | Sort-Object Name | ForEach-Object {
    $k = $_.Key.Split('|')
    '{0,-8} GPU {1} {2,-20} {3,6:N2}%' -f $k[0], $k[1], $k[2], ($_.Value / $samples.Count)
}
