# Verify an extracted Windows build, using only its runtime DLLs.
param([Parameter(Mandatory)][string]$Archive)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$zip = Get-Item -LiteralPath $Archive
$run = New-Item -ItemType Directory -Path (Join-Path $repo ("build\phase\verify-" + [guid]::NewGuid().ToString('N')))
$bin = Join-Path $run.FullName 'package'
[IO.Compression.ZipFile]::ExtractToDirectory($zip.FullName, $bin)
Write-Output "Extracted $($zip.Name) to $bin"

function Invoke-ReleaseCheck([string]$program, [string]$arguments, [string]$log) {
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = Join-Path $bin $program
    $start.WorkingDirectory = $run.FullName
    $start.Arguments = $arguments
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WindowStyle = 'Hidden'
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($key in @($start.EnvironmentVariables.Keys)) {
        if ($key -match '^(CAE_MKL|MKL|OMP_|KMP_|ONEAPI|QT_|QML|CSF_)') {
            $start.EnvironmentVariables.Remove($key)
        }
    }
    $start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    $process = [System.Diagnostics.Process]::Start($start)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit(120000)) {
            $process.Kill()
            throw "Timeout in $program $arguments"
        }
        $output = $stdout.Result + $stderr.Result
        $output | Set-Content -LiteralPath (Join-Path $run.FullName "$log.log") -Encoding UTF8
        Write-Output "$program $arguments exit=$($process.ExitCode)"
        if ($process.ExitCode -ne 0) { throw "$log failed. $output" }
        if ($log -eq 'cli' -and $output -notmatch 'Native CSR PCG iterations=\d+ converged') {
            throw 'Missing CLI solver report'
        }
        if ($log -eq 'workbench' -and $output -notmatch 'Workbench smoke test passed') {
            throw 'Missing desktop test report'
        }
    } finally {
        $process.Dispose()
    }
}

$withMKL = $zip.Name -match '-mkl-'
if ($withMKL) {
    Invoke-ReleaseCheck 'CAEStudio.exe' '--check-pardiso' 'pardiso'
} elseif (Get-ChildItem -LiteralPath $bin -File -Recurse | Where-Object { $_.Name -match '^(mkl.*|libiomp5md)\.dll$' }) {
    throw 'Unexpected Intel runtime in lightweight release'
}
foreach ($name in 'A','B') {
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project package\examples\$name.caeproj" $name
}
Invoke-ReleaseCheck 'cae-solve.exe' 'package\examples\plateB1.inp plateB1.results native reduction' 'cli'
if ((Get-Item -LiteralPath (Join-Path $run.FullName 'plateB1.results')).Length -lt 100) { throw 'No CLI results' }
# Only the external test driver is added after all shipped executable checks.
Copy-Item -LiteralPath (Join-Path $repo 'build\Release\WorkbenchSmoke.exe') -Destination $bin
New-Item -ItemType Directory -Path (Join-Path $run.FullName 'views') | Out-Null
Invoke-ReleaseCheck 'WorkbenchSmoke.exe' ('views "' + $repo + '\abaqus\job1-static" package\examples\plate-with-hole.cspart') 'workbench'
foreach ($name in 'AReopenU','AReopenS','BReopenU','BReopenS') {
    if ((Get-Item -LiteralPath (Join-Path $run.FullName "views\$name.png")).Length -lt 1000) {
        throw "Missing $name screenshot"
    }
}
Write-Output "Passed $($zip.Name)"
