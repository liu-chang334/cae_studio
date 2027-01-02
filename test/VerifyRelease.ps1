# Verify an extracted Windows build, using only its runtime DLLs.
param(
    [Parameter(Mandatory)][string]$Archive,
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$build = (Resolve-Path -LiteralPath $BuildDir).Path
$zip = Get-Item -LiteralPath $Archive
$run = New-Item -ItemType Directory -Path (Join-Path $build ("verify-" + [guid]::NewGuid().ToString('N')))
$bin = Join-Path $run.FullName 'package'
[IO.Compression.ZipFile]::ExtractToDirectory($zip.FullName, $bin)
Write-Output "bytes=$($zip.Length) SHA256=$((Get-FileHash -LiteralPath $zip.FullName).Hash)"
Write-Output "Extracted $($zip.Name) to $bin"

function Invoke-ReleaseCheck([string]$program, [string]$arguments, [string]$log, [int]$expected = 0) {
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
        if ($key -match '^(CAE_MKL|MKL|OMP_|KMP_|ONEAPI|INTEL|I_MPI|TBB|QT_|QML|CSF_|OCCT|CASROOT|OpenCASCADE|VTK)') {
            $start.EnvironmentVariables.Remove($key)
        }
    }
    $start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    $start.StandardOutputEncoding = [Text.Encoding]::UTF8
    $start.StandardErrorEncoding = [Text.Encoding]::UTF8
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
        Write-Output "$program $arguments exit=$($process.ExitCode) expected=$expected"
        if ($process.ExitCode -ne $expected) { throw "$log failed. $output" }
        if ($log -like 'cli*' -and $output -notmatch 'Native CSR PCG iterations=\d+ converged') {
            throw 'Missing CLI solver report'
        }
        if ($log -like 'cli*' -or $log -like 'intel*') {
            if ($output -notmatch 'relative=([0-9.eE+\-]+)') { throw "No residual in $log" }
            $rho = [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture)
            if (-not ($rho -ge 0 -and $rho -lt 1e-9)) { throw "Residual $rho" }
            if ($log -like 'intel*' -and $output -notmatch 'PARDISO') { throw "Unexpected solver in $log" }
            Write-Output $output.Trim()
        }
        if ($log -eq 'workbench' -and $output -notmatch 'Workbench smoke test passed') {
            throw 'Missing desktop test report'
        }
    } finally {
        $process.Dispose()
    }
}

foreach ($file in 'CAEStudio.exe','cae-solve.exe','qt.conf','plugins\platforms\qwindows.dll','bin\bin.manifest',
                  'bin\Qt6Svg.dll','bin\TKMesh.dll','bin\TKernel.dll','examples\plate-with-hole.cspart','examples\plateB1.inp') {
    if ((Get-Item -LiteralPath (Join-Path $bin $file)).Length -eq 0) { throw "Empty package resource $file" }
}
foreach ($program in 'CAEStudio.exe','cae-solve.exe') {
    if ((Get-FileHash -LiteralPath (Join-Path $build "Release\$program")).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $bin $program)).Hash) { throw "Unexpected EXE $program" }
}
if (Test-Path -LiteralPath (Join-Path $bin 'WorkbenchSmoke.exe')) { throw 'Test driver already present' }
$withMKL = $zip.Name -match '-mkl-'
if ($withMKL) {
    Invoke-ReleaseCheck 'CAEStudio.exe' '--check-pardiso' 'pardiso'
    # bundledRuntimeLoaded compares each loaded module path with <exe>/mkl.
    foreach ($dll in 'mkl_rt.3.dll','mkl_core.3.dll','mkl_intel_thread.3.dll','libiomp5md.dll') {
        $runtime = Get-Item -LiteralPath (Join-Path $bin "mkl\$dll")
        Write-Output "Validated loaded module $($runtime.FullName) $($runtime.VersionInfo.FileVersion)"
    }
} elseif (Get-ChildItem -LiteralPath $bin -File -Recurse | Where-Object { $_.Name -match '^(mkl.*|libiomp5md)\.dll$' }) {
    throw 'Unexpected Intel runtime in lightweight release'
}
function Test-ExampleVersion([string]$rel, [int]$version) {
    $data = Get-Content -LiteralPath (Join-Path $run.FullName $rel) -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($data.version -ne $version) { throw "Wrong version $rel" }
}
foreach ($name in 'A','B') {
    Test-ExampleVersion "package\examples\$name.caeproj" 1
    Test-ExampleVersion "package\examples\$name-v2.caeproj" 2
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project package\examples\$name.caeproj" "v1-$name"
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project package\examples\$name-v2.caeproj" "v2-$name"
}
foreach ($name in 'C','D') {
    $base = "package\examples\$name\$name"
    Test-ExampleVersion "$base.caeproj" 3
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-recovery $base.caeproj" "restore-$name"
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project $base.caeproj" "solve-$name"
    Invoke-ReleaseCheck 'cae-solve.exe' "$base.inp $name.results native reduction" "cli-$name"
    if ($withMKL) {
        Invoke-ReleaseCheck 'cae-solve.exe' "$base.inp $name-mkl.results pardiso reduction" "intel-$name"
    }
    $fixture = Join-Path $run.FullName "damaged-$name.caeproj"
    Copy-Item -LiteralPath (Join-Path $run.FullName "$base.caeproj") -Destination $fixture
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-recovery damaged-$name.caeproj" "missing-$name" 15
    $leaf = (Get-Content -Raw -LiteralPath $fixture -Encoding UTF8 | ConvertFrom-Json).result.file
    if ($leaf -notmatch '^caestudio-[a-f0-9]{32}\.results$') { throw "Unexpected result reference $leaf" }
    [IO.File]::WriteAllText((Join-Path $run.FullName $leaf), 'truncated')
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-recovery damaged-$name.caeproj" "corrupt-$name" 15
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project damaged-$name.caeproj" "repair-$name"
}
Invoke-ReleaseCheck 'cae-solve.exe' 'package\examples\plateB1.inp plateB1.results native reduction' 'cli'
if ((Get-Item -LiteralPath (Join-Path $run.FullName 'plateB1.results')).Length -lt 100) { throw 'No CLI results' }
# Only the external test driver is added after all shipped executable checks.
Copy-Item -LiteralPath (Join-Path $build 'Release\WorkbenchSmoke.exe') -Destination $bin
New-Item -ItemType Directory -Path (Join-Path $run.FullName 'views') | Out-Null
Invoke-ReleaseCheck 'WorkbenchSmoke.exe' ('views "' + $repo + '\abaqus\job1-static" package\examples\plate-with-hole.cspart') 'workbench'
foreach ($name in 'A','B','C','D') {
    Test-ExampleVersion "views\$name.caeproj" 3
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-recovery views\$name.caeproj" "gui-restore-$name"
    Invoke-ReleaseCheck 'CAEStudio.exe' "--check-project views\$name.caeproj" "gui-recompute-$name"
    if ((Get-Item -LiteralPath (Join-Path $run.FullName "views\$name-export.results")).Length -lt 100) { throw "Missing export $name" }
}
foreach ($name in 'BReload','CRestored','DRead','DSwitch','DRestored') {
    $ref = $name.Substring(0,1)
    $hash = (Get-FileHash -LiteralPath (Join-Path $run.FullName "views\$name.csv")).Hash
    if ($hash -ne (Get-FileHash -LiteralPath (Join-Path $run.FullName "views\$ref.csv")).Hash) { throw "CSV mismatch $name" }
    Write-Output "CSV $name equals $ref SHA256=$hash"
}
$log = Get-Content -LiteralPath (Join-Path $run.FullName 'workbench.log') -Raw -Encoding UTF8
foreach ($line in 'C to D native GUI same mesh validated','GUI export C','GUI export D',
                   'damaged / missing result downgraded','controlled failure outcome retained',
                   'source switch cancel and native to INP to restored D passed',
                   'B UI tree/menu/toolbox/viewport/prompt/results passed','stale callback rejected',
                   'modes frames=5','playback frames=21','identical bytes=','pressure +2 / -2 MPa',
                   'active viewport close and recreate passed','model node and cell ID picks passed','audit results placeholders=') {
    if (-not $log.Contains($line)) { throw "Incomplete desktop test: $line" }
}
if ((Get-Item -LiteralPath (Join-Path $run.FullName 'views\commands.tsv')).Length -lt 1024) {
    throw 'Missing command inventory'
}
$coverage = Import-Csv -LiteralPath (Join-Path $run.FullName 'views\coverage.tsv') -Delimiter ( [char]9 )
if (-not $coverage -or ($coverage | Where-Object { $_.status -eq 'not run' -or ($_.status -eq 'reserved' -and [int]$_.triggered -ne 0) })) {
    throw 'Release action coverage failed'
}
Write-Output "Workbench action entries checked: $($coverage.Count)"
foreach ($name in 'empty','layout920','layout1440','layout1920','layout2548','plate','Property','assembly','step',
                    'MultiPick','BCManager','CPressureDual','CDataCheck','DataCheckIssues','DRestored','DQuery','MissingResult',
                    'DamagedResult','SwitchedINP','LoadPicking','Seed8','BMesh','JobMonitor','Dual','Section','Modes','Playback','AReopenU','AReopenS','BReopenU','BReopenS') {
    if ((Get-Item -LiteralPath (Join-Path $run.FullName "views\$name.png")).Length -lt 1000) {
        throw "Missing $name screenshot"
    }
}
Write-Output "Passed $($zip.Name)"
