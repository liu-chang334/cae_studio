# Run after CMake: Install (Release). Launch CAEStudio.exe from the extracted root.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

$build = Join-Path $PSScriptRoot 'build'
$dist = Join-Path $build 'dist'
$required = @(
    'CAEStudio.exe'
    'qt.conf'
    'bin\bin.manifest'
    'bin\Qt6Core.dll'
    'bin\Qt6Gui.dll'
    'bin\Qt6Widgets.dll'
    'bin\Qt6OpenGL.dll'
    'bin\Qt6OpenGLWidgets.dll'
    'bin\Qt6Svg.dll'
    'bin\vc_redist.x64.exe'
    'plugins\platforms\qwindows.dll'
)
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
$debugDll = Get-ChildItem -LiteralPath $dist -Recurse -Filter '*.dll' -File |
    Where-Object { $_.Name -match '^(vtk.*-\d+\.\d+d|Qt6Cored|qwindowsd)\.dll$' } |
    Select-Object -First 1
if ($debugDll) {
    throw "Debug DLL found: $($debugDll.FullName). Install Release into a clean dist directory."
}

# Only publish the archive once compression has finished successfully.
$timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$archive = Join-Path $build "CAEStudio-win64-$timestamp.zip"
$temporary = Join-Path $build ([IO.Path]::GetRandomFileName())
try {
    [IO.Compression.ZipFile]::CreateFromDirectory($dist, $temporary)
    [IO.File]::Move($temporary, $archive)
} finally {
    if (Test-Path -LiteralPath $temporary) {
        Remove-Item -LiteralPath $temporary
    }
}

$size = (Get-Item -LiteralPath $archive).Length / 1MB
Write-Output ('Created {0} ({1:N1} MiB)' -f $archive, $size)
