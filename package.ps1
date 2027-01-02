# Run after CMake: Install (Release). Launch CAEStudio.exe from the extracted root.
param(
    [switch]$WithMKL,
    [string]$OneApiRoot = $env:ONEAPI_ROOT,
    [string]$InstallDir,
    [string]$BuildDir = (Join-Path $PSScriptRoot 'build')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (-not $WithMKL) {
    Write-Output 'Building the lightweight package without Intel runtimes. Use -WithMKL for standalone PARDISO.'
}

$build = (Resolve-Path -LiteralPath $BuildDir).Path
$dist = if ($InstallDir) { (Resolve-Path -LiteralPath $InstallDir).Path } else { Join-Path $build 'dist' }
if (Test-Path -LiteralPath (Join-Path $dist 'mkl')) {
    throw 'Unexpected dist\mkl directory. Install into a clean dist directory before packaging.'
}
$required = @(
    'CAEStudio.exe'
    'cae-solve.exe'
    'examples\A.caeproj'
    'examples\B.caeproj'
    'examples\A-v2.caeproj'
    'examples\B-v2.caeproj'
    'examples\VALIDATION.md'
    'README.md'
    'ARCHITECTURE.md'
    'qt.conf'
    'bin\bin.manifest'
    'bin\Qt6Core.dll'
    'bin\Qt6Gui.dll'
    'bin\Qt6Widgets.dll'
    'bin\Qt6OpenGL.dll'
    'bin\Qt6OpenGLWidgets.dll'
    'bin\Qt6Svg.dll'
    'bin\TKernel.dll'
    'bin\TKPrim.dll'
    'bin\TKBO.dll'
    'bin\TKMesh.dll'
    'licenses\OCCT\LICENSE_LGPL_21.txt'
    'licenses\OCCT\OCCT_LGPL_EXCEPTION.txt'
    'bin\vc_redist.x64.exe'
    'plugins\platforms\qwindows.dll'
)
foreach ($case in 'C','D') {
    $folder = "examples\$case"
    $required += "$folder\$case.caeproj", "$folder\$case.inp"
    $data = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $dist "$folder\$case.caeproj") | ConvertFrom-Json
    if ($data.version -ne 3 -or $data.result.file -notmatch '^caestudio-[a-f0-9]{32}\.results$') { throw "Missing v3 result reference for $case" }
    $required += "$folder\$($data.result.file)"
}
foreach ($relativePath in $required) {
    $file = Get-Item -LiteralPath (Join-Path $dist $relativePath) -ErrorAction SilentlyContinue
    if (-not $file -or $file.PSIsContainer -or $file.Length -eq 0) {
        throw "Missing or empty: $relativePath. Run CMake: Install in Release mode."
    }
}

# The root EXE resolves DLLs through this Windows private assembly.
$assembly = [xml](Get-Content -LiteralPath (Join-Path $dist 'bin\bin.manifest') -Raw -Encoding UTF8)
$dllNames = (Get-ChildItem -LiteralPath (Join-Path $dist 'bin') -File -Filter '*.dll').Name
if (Compare-Object -ReferenceObject $dllNames -DifferenceObject $assembly.assembly.file.name) {
    throw 'bin\bin.manifest does not match the deployed DLLs. Run CMake: Install again.'
}

# The install manifest lists the VTK libraries selected by CMake for this build.
$manifest = Join-Path $build 'install_manifest.txt'
$vtkLibraries = Get-Content -LiteralPath $manifest -Encoding UTF8 | Where-Object { $_ -match '[/\\]vtk[^/\\]+\.dll$' }
if (-not $vtkLibraries) {
    throw 'No VTK libraries in the install manifest. Run CMake: Install in Release mode.'
}
foreach ($library in $vtkLibraries) {
    $path = Join-Path $dist "bin\$(Split-Path -Leaf $library)"
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Missing VTK library: $path. Run CMake: Install again."
    }
}

$releaseExe = Join-Path $build 'Release\CAEStudio.exe'
$installedExe = Join-Path $dist 'CAEStudio.exe'
if ((Get-FileHash -LiteralPath $releaseExe).Hash -ne (Get-FileHash -LiteralPath $installedExe).Hash) {
    throw 'Installed EXE differs from the Release build. Run CMake: Install in Release mode.'
}
if ((Get-FileHash -LiteralPath (Join-Path $build 'Release\cae-solve.exe')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $dist 'cae-solve.exe')).Hash) {
    throw 'Installed CLI differs from the Release build.'
}
$debugDll = Get-ChildItem -LiteralPath $dist -Recurse -Filter '*.dll' -File |
    Where-Object { $_.Name -match '^(vtk.*-\d+\.\d+d|Qt6Cored|qwindowsd)\.dll$' } |
    Select-Object -First 1
if ($debugDll) {
    throw "Debug DLL found: $($debugDll.FullName). Install Release into a clean dist directory."
}

function Copy-PardisoRuntime([string]$destination) {
    $root = $OneApiRoot
    if (-not $root) {
        $root = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Intel\oneAPI'
    }
    $mkl = Join-Path $root 'mkl\2026.1'
    $compiler = Join-Path $root 'compiler\2026.1'
    $docs = Join-Path $compiler 'share\doc\compiler'
    $redist = Join-Path $docs 'credist.txt'
    if (-not (Test-Path -LiteralPath $redist -PathType Leaf) -or
        -not (Select-String -LiteralPath $redist -Pattern '/bin/libiomp5md\.dll\s*$' -Quiet)) {
        throw "Expected the Intel 2026.1 OpenMP redistribution list at $redist. Check -OneApiRoot."
    }

    # Keep all CPU dispatch variants, including ones not used by the build machine.
    $runtime = Join-Path $destination 'mkl'
    New-Item -ItemType Directory -Path $runtime | Out-Null
    $components = @('rt', 'core', 'intel_thread', 'vml_cmpt')
    foreach ($cpu in 'def', 'mc3', 'avx2', 'avx512', 'avx10') {
        $components += $cpu, "vml_$cpu"
    }
    foreach ($component in $components) {
        $dll = Get-Item -LiteralPath (Join-Path $mkl "bin\mkl_$component.3.dll")
        if ($dll.VersionInfo.FileVersion -notlike '2026.1.*') {
            throw "Expected oneMKL 2026.1 at $($dll.FullName)"
        }
        Copy-Item -LiteralPath $dll.FullName -Destination $runtime
    }
    Copy-Item -LiteralPath (Join-Path $compiler 'bin\libiomp5md.dll') -Destination $runtime

    $licenses = Join-Path $destination 'licenses\Intel'
    New-Item -ItemType Directory -Path $licenses -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $mkl 'share\doc\mkl\licensing') -Destination (Join-Path $licenses 'oneMKL') -Recurse
    Copy-Item -LiteralPath (Join-Path $docs 'licensing\c') -Destination (Join-Path $licenses 'compiler') -Recurse
    Copy-Item -LiteralPath (Join-Path $docs 'licensing\openmp') -Destination (Join-Path $licenses 'OpenMP') -Recurse
    Copy-Item -LiteralPath $redist -Destination $licenses
    foreach ($notice in 'oneMKL\license.rtf', 'oneMKL\third-party-programs.txt', 'compiler\LICENSE.rtf', 'OpenMP\third-party-programs.txt') {
        if ((Get-Item -LiteralPath (Join-Path $licenses $notice)).Length -eq 0) {
            throw "Empty Intel notice: $notice"
        }
    }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'resources\README-MKL.txt') -Destination $destination
}

function Test-PardisoPackage([string]$directory) {
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = Join-Path $directory 'CAEStudio.exe'
    $start.Arguments = '--check-pardiso'
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WindowStyle = 'Hidden'
    $start.WorkingDirectory = $env:SystemRoot
    foreach ($key in @($start.EnvironmentVariables.Keys)) {
        if ($key -match '^(CAE_MKL|MKL|OMP_|KMP_|ONEAPI|QT_)') {
            $start.EnvironmentVariables.Remove($key)
        }
    }
    $start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    $process = [System.Diagnostics.Process]::Start($start)
    try {
        if (-not $process.WaitForExit(60000)) {
            $process.Kill()
            $process.WaitForExit()
            throw 'PARDISO check timed out. Rebuild CAEStudio in Release mode.'
        }
        if ($process.ExitCode -ne 0) {
            throw "PARDISO check failed ($($process.ExitCode)). 2=unavailable, 3=incorrect result, 4=non-local DLLs, 5=solver error."
        }
        Write-Output 'PARDISO solve passed with packaged oneMKL and Intel OpenMP.'
    } finally {
        $process.Dispose()
    }
}

# Only publish the archive once compression has finished successfully.
$timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$variant = if ($WithMKL) { '-mkl' } else { '' }
$archive = Join-Path $build "CAEStudio-win64$variant-$timestamp.zip"
$temporary = Join-Path $build ([IO.Path]::GetRandomFileName())
$stage = $null
try {
    $source = $dist
    if ($WithMKL) {
        # Keep the regular dist directory free of optional DLLs across successive builds.
        $stage = New-Item -ItemType Directory -Path (Join-Path $build ([IO.Path]::GetRandomFileName()))
        $source = Join-Path $stage.FullName 'package'
        Copy-Item -LiteralPath $dist -Destination $source -Recurse
        Copy-PardisoRuntime $source
        Test-PardisoPackage $source
    }
    [IO.Compression.ZipFile]::CreateFromDirectory($source, $temporary)
    [IO.File]::Move($temporary, $archive)
} finally {
    if (Test-Path -LiteralPath $temporary) {
        Remove-Item -LiteralPath $temporary
    }
    if ($stage -and $stage.Parent.FullName -eq (Resolve-Path -LiteralPath $build).Path -and
        (Resolve-Path -LiteralPath $stage.FullName).Path -eq $stage.FullName) {
        Remove-Item -LiteralPath $stage.FullName -Recurse -Force
    }
}

$size = (Get-Item -LiteralPath $archive).Length / 1MB
Write-Output ('Created {0} ({1:N1} MiB)' -f $archive, $size)
