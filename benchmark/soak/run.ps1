<#
  THE SOAK TEST on Windows: builds nothing, runs what `sharpc -P benchmark\soak -O` made (build\outputs\soak) with the INSTALLED Sharp.

      powershell -File benchmark\soak\run.ps1 -Folder C:\soak\run1 -Seconds 86400 -Rate 10000

  Starts the server, waits until it answers, starts the load generator, and waits for it to end (or for Ctrl+C). Then both
  are stopped - only the two processes this script started, with whatever they started - and the paths of the files are
  printed. The files (server.jsonl, load.jsonl, events.jsonl) are written as the run goes: look at them while it runs
  with  sharp build\outputs\soak monitor <folder>  (the monitor), or at the end.

  -Port, -Accounts, -Users, -Workers, -BurstEvery ... are the settings of src\load\load_config.sharp. The server gets
  2 GB for its objects (-ServerMemory 2g); the load generator keeps the VM's default.
#>
param(
    [Parameter(Mandatory = $true)] [string] $Folder,
    [int] $Seconds = 86400,
    [int] $Rate = 10000,
    [int] $Users = 1000,
    [int] $Accounts = 5000,
    [int] $Workers = 16,
    [int] $Port = 8080,
    [int] $BurstEvery = 3600,
    [int] $BurstFor = 120,
    [int] $BurstX = 3,
    [int] $QuietEvery = 21600,
    [int] $QuietFor = 120,
    [int] $Chaos = 7,
    [int] $Report = 10,
    [int] $Relogin = 400,
    [int] $Seed = 1,
    [string] $ServerMemory = '2g'      # the most the server's objects may take (sharp -mem): 2 gigabytes
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$program = Join-Path $here 'build\outputs\soak'
if (-not (Test-Path $program)) { throw "not built: run  sharpc -P $here -O  first" }
$sharp = Join-Path $env:LOCALAPPDATA 'Sharp\bin\sharp.exe'
New-Item -ItemType Directory -Force -Path $Folder | Out-Null
foreach ($name in 'server.jsonl', 'load.jsonl', 'events.jsonl') {
    if (Test-Path (Join-Path $Folder $name)) { throw "$Folder already holds an earlier run ($name): a run starts in an empty folder, so the charts start empty too" }
}

function Quote($text) { return '"' + $text + '"' }

function Stop-Tree($process) {
    if ($process -and -not $process.HasExited) { & taskkill /PID $process.Id /T /F | Out-Null }
}

$version = & $sharp -V 2>&1 | Select-Object -First 1
"Sharp: $version"

$server = Start-Process -FilePath $sharp -PassThru -WindowStyle Hidden -WorkingDirectory $here `
    -ArgumentList @("-mem", $ServerMemory, (Quote $program), 'server', (Quote $Folder), $Port, $Accounts) `
    -RedirectStandardOutput (Join-Path $Folder 'server.out.txt') -RedirectStandardError (Join-Path $Folder 'server.err.txt')
$load = $null
try {
    $up = $false
    for ($i = 0; $i -lt 60 -and -not $up; $i++) {
        Start-Sleep -Milliseconds 500
        try { $up = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$Port/health" -TimeoutSec 2).Content -eq 'ok' } catch { }
    }
    if (-not $up) { throw "the server did not answer on port $Port (see $Folder\server.err.txt)" }
    "server is up (process $($server.Id)); starting the load for $Seconds seconds at $Rate requests a second"
    $load = Start-Process -FilePath $sharp -PassThru -WindowStyle Hidden -WorkingDirectory $here `
        -ArgumentList @((Quote $program), 'load', (Quote $Folder), "url=http://127.0.0.1:$Port", "rate=$Rate", "users=$Users", "accounts=$Accounts",
                        "workers=$Workers", "seconds=$Seconds", "seed=$Seed", "burst_every=$BurstEvery", "burst_for=$BurstFor",
                        "burst_x=$BurstX", "quiet_every=$QuietEvery", "quiet_for=$QuietFor", "chaos=$Chaos", "report=$Report",
                        "relogin=$Relogin") `
        -RedirectStandardOutput (Join-Path $Folder 'load.out.txt') -RedirectStandardError (Join-Path $Folder 'load.err.txt')
    while (-not $load.HasExited) {
        Start-Sleep -Seconds 5
        if ($server.HasExited) { "the SERVER ended (exit code $($server.ExitCode)): see $Folder\server.err.txt"; break }
    }
    if ($load.HasExited) { "the load ended with exit code $($load.ExitCode)" }
} finally {
    Stop-Tree $load
    Stop-Tree $server
    if (Test-Path (Join-Path $Folder 'load.jsonl')) {
        try { & $sharp $program summary $Folder | Out-Null; "summary: $Folder\summary.md" } catch { "the summary could not be written: $_" }
    }
    "stopped. Files in $Folder : server.jsonl, load.jsonl, events.jsonl (and the programs' own output: *.out.txt, *.err.txt)"
}
