param(
    [Parameter(Mandatory = $true)][string]$InstalledExe,
    [ValidateRange(2,1000)][int]$Pages = 200,
    [Parameter(Mandatory = $true)][string]$Report
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $InstalledExe).Path
$root = Join-Path $env:RUNNER_TEMP ([Guid]::NewGuid().ToString())
$reportPath = [IO.Path]::GetFullPath((Join-Path $PWD $Report))
New-Item -ItemType Directory -Force $root, (Split-Path -Parent $reportPath) | Out-Null
$peak = 0L
try {
    $argsList = @('--book-benchmark', "$Pages", ('"{0}"' -f $root))
    $proc = Start-Process -FilePath $exe -ArgumentList $argsList -PassThru -WorkingDirectory (Split-Path -Parent $exe)
    $watch = [Diagnostics.Stopwatch]::StartNew()
    while (!$proc.WaitForExit(1000)) {
        $proc.Refresh()
        try { $peak = [Math]::Max($peak, $proc.PeakWorkingSet64) } catch {}
        if ($watch.Elapsed.TotalMinutes -gt [Math]::Max(25, 25 * $Pages / 200)) {
            Stop-Process -Id $proc.Id -Force
            throw 'Book benchmark timed out'
        }
    }
    $result = Join-Path $root 'benchmark.json'
    if (Test-Path -LiteralPath $result) {
        $metrics = Get-Content -LiteralPath $result -Raw | ConvertFrom-Json
        $metrics | Add-Member -NotePropertyName sampledAppPeakWorkingSetBytes -NotePropertyValue $peak
        $metrics | Add-Member -NotePropertyName memoryScope -NotePropertyValue 'MaenPDF process only; excludes child OCR processes'
        $metrics | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $reportPath -Encoding utf8
        Get-Content -LiteralPath $reportPath | Write-Host
    }
    if ($proc.ExitCode -ne 0 -or !(Test-Path -LiteralPath $reportPath)) {
        throw "Book benchmark failed with code $($proc.ExitCode)"
    }
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force
}
