[CmdletBinding()]
param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '../build/viewer'),
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
$compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
if (-not (Test-Path -LiteralPath $compiler)) {
    throw 'Install the .NET Framework 4.x C# compiler for Windows x64 first.'
}
$target = (New-Item -Force -ItemType Directory -Path $OutputDirectory).FullName
$program = Join-Path $target 'ECG12LiveViewer.exe'
$manifest = Join-Path $PSScriptRoot 'ECG12LiveViewer.manifest'
$files = @('ECG12LiveViewer.cs','ECG12Report.cs','EcgMeasurements.cs','SimulatorReplay.cs') |
    ForEach-Object { Join-Path $PSScriptRoot $_ }
& $compiler /nologo /codepage:65001 /optimize+ /target:winexe "/win32manifest:$manifest" "/out:$program" $files
if ($LASTEXITCODE -ne 0) { throw 'C# viewer build failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'App.config') -Destination "$program.config"
foreach ($file in 'ble_bridge.py','requirements.txt','NOTICE-MIT.txt') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $target $file)
}
Write-Output "Built $program"
if ($Test) {
    $checks = (New-Item -ItemType Directory -Force -Path (Join-Path $target 'checks')).FullName
    $csv = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../examples/skx2000-250sps.csv')).Path
    foreach ($task in @(
        @{Kind='parser'; Args="--parser-test `"$checks`""}
        @{Kind='replay'; Args="--replay-test `"$csv`" `"$checks`""}
    )) {
        $proc = Start-Process -FilePath $program -ArgumentList $task.Args -WindowStyle Hidden -Wait -PassThru
        if ($proc.ExitCode -ne 0) { throw ($task.Kind + ' test failed.') }
        $result = Get-Content -LiteralPath (Join-Path $checks ($task.Kind + '-test.txt')) -Raw
        if (-not $result.StartsWith('PASS:')) { throw 'Missing test result.' }
        Write-Output $result
    }
}
