[CmdletBinding()]
param(
    [string]$ProjectRoot = '',
    [string]$BuildDir = '',
    [string]$DistDir = '',
    [string]$ZipPath = '',
    [string]$StandalonePath = '',
    [string]$Python = 'python',
    [string]$MmRuntimeDir = '',
    [string]$ApplicationPath = '',
    [string]$PrebuiltQtRoot = '',
    [switch]$DesktopUpdate,
    [switch]$ReuseMmRuntime,
    [switch]$InitializeCiPackageDirectories
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Invoke-HiddenNative.ps1')
. (Join-Path $PSScriptRoot 'PortableManifest.ps1')
if ([string]::IsNullOrWhiteSpace($ProjectRoot)) { $ProjectRoot = Split-Path -Parent $PSScriptRoot }
$ProjectRoot = (Resolve-Path -LiteralPath $ProjectRoot).Path
if ([string]::IsNullOrWhiteSpace($BuildDir)) { $BuildDir = Join-Path $ProjectRoot 'build-current' }
if ([string]::IsNullOrWhiteSpace($DistDir)) { $DistDir = Join-Path $ProjectRoot 'dist' }
if ([string]::IsNullOrWhiteSpace($ZipPath)) { $ZipPath = Join-Path $ProjectRoot 'Youngcraft-portable.zip' }
if ([string]::IsNullOrWhiteSpace($StandalonePath)) { $StandalonePath = Join-Path $ProjectRoot 'Youngcraft-Standalone.exe' }
$expectedDist = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'dist'))
$actualDist = [IO.Path]::GetFullPath($DistDir)
if ($InitializeCiPackageDirectories) {
    if ($env:GITHUB_ACTIONS -cne 'true' -or -not $env:GITHUB_WORKSPACE -or $env:RUNNER_OS -ne 'Windows' -or
        -not $ProjectRoot.Equals([IO.Path]::GetFullPath($env:GITHUB_WORKSPACE), [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Package directory initialization is allowed only in the GitHub Windows workspace.'
    }
}
function Assert-YoungcraftPackageDirectory([string]$Path) {
    $absolute = [IO.Path]::GetFullPath($Path)
    if (-not $absolute.Equals($actualDist, [StringComparison]::OrdinalIgnoreCase) -and
        -not $absolute.StartsWith($actualDist + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "Package directory is outside dist: $absolute"
    }
    if (Test-Path -LiteralPath $absolute -PathType Container) { return }
    if (-not $InitializeCiPackageDirectories) { throw "Existing package directory required: $absolute" }
    # User approval is limited to standard distribution folders on GitHub CI.
    [void][IO.Directory]::CreateDirectory($absolute)
}
if (-not $actualDist.Equals($expectedDist, [StringComparison]::OrdinalIgnoreCase)) {
    throw "배포 대상은 프로젝트의 dist 폴더여야 합니다: $actualDist"
}

if ($PrebuiltQtRoot) {
    if (-not $ApplicationPath) { throw 'Prebuilt packaging requires ApplicationPath.' }
    $windeployqt = Join-Path $PrebuiltQtRoot 'bin/windeployqt.exe'
    if (-not (Test-Path -LiteralPath $windeployqt)) { throw 'Qt deployment tool missing.' }
} else {
    $cache = Join-Path $BuildDir 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache)) { throw "CMake build cache가 없습니다: $cache" }
    $qtLine = Get-Content -LiteralPath $cache -Encoding UTF8 | Where-Object { $_ -match '^Qt6_DIR:[^=]+=' } | Select-Object -First 1
    if (-not $qtLine) { throw 'Qt6_DIR을 CMakeCache에서 찾지 못했습니다.' }
    $qtCmakeDir = ($qtLine -split '=', 2)[1]
    $qtRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $qtCmakeDir))
    $windeployqt = Join-Path $qtRoot 'bin/windeployqt.exe'
    if (-not (Test-Path -LiteralPath $windeployqt)) { throw "windeployqt가 없습니다: $windeployqt" }

    $cmakeLine = Get-Content -LiteralPath $cache -Encoding UTF8 | Where-Object { $_ -match '^CMAKE_COMMAND:INTERNAL=' } | Select-Object -First 1
    $cmake = if ($cmakeLine) { ($cmakeLine -split '=', 2)[1] } else { 'cmake' }
    $buildExit = Invoke-YoungcraftNative -FilePath $cmake -Arguments @("--build", $BuildDir, "--config", "Release", "--target", "Youngcraft")
    if ($buildExit -ne 0) { throw "Release 빌드 실패: $buildExit" }
}
$application = if ($ApplicationPath) {
    [IO.Path]::GetFullPath($ApplicationPath)
} else {
    $outputLine = Get-Content -LiteralPath $cache -Encoding UTF8 |
        Where-Object { $_ -match '^YOUNGCRAFT_RUNTIME_OUTPUT_DIRECTORY:[^=]+=' } | Select-Object -First 1
    $outputDirectory = if ($outputLine) { ($outputLine -split '=', 2)[1] } else { $ProjectRoot }
    if (-not [IO.Path]::IsPathRooted($outputDirectory)) { $outputDirectory = Join-Path $ProjectRoot $outputDirectory }
    Join-Path $outputDirectory 'Youngcraft.exe'
}
if (-not (Test-Path -LiteralPath $application)) { throw "실행 파일이 없습니다: $application" }

if (-not $ReuseMmRuntime -and -not $MmRuntimeDir) {
    $mmBuildExit = Invoke-YoungcraftNative -FilePath (Join-Path $env:WINDIR 'System32/WindowsPowerShell/v1.0/powershell.exe') -Arguments @(
        '-NoProfile', '-NonInteractive', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass',
        '-File', (Join-Path $ProjectRoot 'tools/build_mm_runtime.ps1'), '-ProjectRoot', $ProjectRoot, '-Python', $Python)
    if ($mmBuildExit -ne 0) { throw "MM runtime 빌드 실패: $mmBuildExit" }
}
$mmSource = if ($MmRuntimeDir) { (Resolve-Path -LiteralPath $MmRuntimeDir).Path } else { Join-Path $ProjectRoot 'build-mm-runtime/YoungcraftMM' }
if (-not (Test-Path -LiteralPath (Join-Path $mmSource 'YoungcraftMM.exe'))) {
    throw "MM worker가 없습니다: $mmSource"
}

# Refresh the designated existing distribution in place. Never create staging
# or backup directories; copy runtime files only into existing directories.
$stage = $actualDist
Assert-YoungcraftPackageDirectory $stage
if ($InitializeCiPackageDirectories) {
    foreach ($name in @('generic','imageformats','networkinformation','platforms','styles','tls','iconengines','resources','licenses')) {
        Assert-YoungcraftPackageDirectory (Join-Path $stage $name)
    }
}
function Copy-YoungcraftRuntimeTree([string]$SourceRoot, [string]$TargetRoot) {
    Assert-YoungcraftPackageDirectory $TargetRoot
    foreach ($file in Get-ChildItem -LiteralPath $SourceRoot -Recurse -File) {
        $relative = $file.FullName.Substring($SourceRoot.TrimEnd('\').Length + 1)
        $target = Join-Path $TargetRoot $relative
        Assert-YoungcraftPackageDirectory (Split-Path -Parent $target)
    }
    foreach ($file in Get-ChildItem -LiteralPath $SourceRoot -Recurse -File) {
        $relative = $file.FullName.Substring($SourceRoot.TrimEnd('\').Length + 1)
        $target = Join-Path $TargetRoot $relative
        if ($DesktopUpdate -and [IO.File]::Exists($target) -and
            [IO.File]::GetLastWriteTimeUtc($target) -eq $file.LastWriteTimeUtc -and
            ([IO.FileInfo]::new($target)).Length -eq $file.Length) { continue }
        Copy-Item -LiteralPath $file.FullName -Destination $target -Force
    }
}
try {
    Copy-Item -LiteralPath $application -Destination (Join-Path $stage 'Youngcraft.exe') -Force
    $askpass = Join-Path (Split-Path -Parent $application) 'YoungcraftSshAskpass.exe'
    if (-not (Test-Path -LiteralPath $askpass)) { throw 'SSH password helper is missing.' }
    Copy-Item -LiteralPath $askpass -Destination (Join-Path $stage 'YoungcraftSshAskpass.exe') -Force
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'resources/gaussian-remote.json') -Destination (Join-Path $stage 'youngcraft-server.json') -Force
    $deployExit = Invoke-YoungcraftNative -FilePath $windeployqt -Arguments @("--release", "--compiler-runtime", "--no-translations", "--dir", $stage, (Join-Path $stage 'Youngcraft.exe'))
    if ($deployExit -ne 0) { throw "windeployqt 실패: $deployExit" }
    # Some Qt SDKs do not discover MSVC's redistributables in windeployqt.
    # Use the permitted app-local CRT files so no VC installer is required.
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vsRoot = ''
    $vsExit = Invoke-YoungcraftNative -FilePath $vswhere -Arguments @('-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath') -OutputText ([ref]$vsRoot)
    if ($vsExit -ne 0) { throw 'MSVC installation lookup failed.' }
    if (-not $vsRoot) { throw 'MSVC redistributable installation was not found.' }
    $redistRoot = Join-Path $vsRoot 'VC/Redist/MSVC'
    $crtDirectories = Get-ChildItem -LiteralPath $redistRoot -Directory | ForEach-Object {
        $crtPath = Join-Path $_.FullName 'x64/Microsoft.VC143.CRT'
        if (Test-Path -LiteralPath $crtPath) { Get-Item -LiteralPath $crtPath }
    }
    $crtDirectory = $crtDirectories | Sort-Object FullName -Descending | Select-Object -First 1
    if (-not $crtDirectory) { throw 'Microsoft.VC143.CRT redistributables were not found.' }
    Get-ChildItem -LiteralPath $crtDirectory.FullName -Filter '*.dll' | Copy-Item -Destination $stage -Force
    Copy-YoungcraftRuntimeTree $mmSource (Join-Path $stage 'mm_runtime')
    $xtbSource = Join-Path $ProjectRoot 'xtb_runtime'
    # Retain both engines: their gradients and optimization results differ.
    # Only source archives and build artifacts are unnecessary at runtime.
    foreach ($required in @('xtb.exe', 'libiomp5md.dll', 'licenses/COPYING', 'licenses/COPYING.LESSER', 'licenses/Intel-Simplified-License.pdf', 'RUNTIME.txt', 'gfnff/xtb.exe', 'gfnff/libopenblas.dll', 'gfnff/libgcc_s_seh-1.dll', 'gfnff/libgfortran-5.dll', 'gfnff/libquadmath-0.dll', 'gfnff/libgomp-1.dll', 'gfnff/libwinpthread-1.dll', 'gfnff/licenses/COPYING', 'gfnff/licenses/COPYING.LESSER', 'gfnff/RUNTIME.md')) {
        if (-not (Test-Path -LiteralPath (Join-Path $xtbSource $required))) { throw "xTB runtime 파일 누락: $required" }
    }
    # Only runtime files are required. Source tarballs under sources/ and
    # xtb-source-*.tar.gz are retained in the source tree for license compliance.
    $xtbDest = Join-Path $stage 'xtb_runtime'
    Assert-YoungcraftPackageDirectory $xtbDest
    foreach ($item in @('xtb.exe', 'libiomp5md.dll', 'share', 'licenses', 'RUNTIME.txt', 'gfnff/xtb.exe', 'gfnff/libopenblas.dll', 'gfnff/libgcc_s_seh-1.dll', 'gfnff/libgfortran-5.dll', 'gfnff/libquadmath-0.dll', 'gfnff/libgomp-1.dll', 'gfnff/libwinpthread-1.dll', 'gfnff/licenses', 'gfnff/RUNTIME.md')) {
        $source = Join-Path $xtbSource $item
        if (-not (Test-Path -LiteralPath $source)) { throw "xTB runtime 구성요소 누락: $item" }
        $destination = Join-Path $xtbDest $item
        if (Test-Path -LiteralPath $source -PathType Container) { Copy-YoungcraftRuntimeTree $source $destination }
        else {
            Assert-YoungcraftPackageDirectory (Split-Path -Parent $destination)
            Copy-Item -LiteralPath $source -Destination $destination -Force
        }
    }
    Copy-YoungcraftRuntimeTree (Join-Path $ProjectRoot 'lab_fragments') (Join-Path $stage 'lab_fragments')
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'README.md') -Destination (Join-Path $stage 'README.md') -Force
    # Built-in fragments are already embedded by resources/fragments.qrc.
    $licenses = Join-Path $stage 'licenses'
    if (-not (Test-Path -LiteralPath $licenses -PathType Container)) { throw 'Existing license directory required.' }
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'licenses/Avogadro-fragments-BSD-3-Clause.txt') -Destination $licenses -Force
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'third_party/gemmi/LICENSE.txt') -Destination (Join-Path $licenses 'Gemmi-MPL-2.0.txt') -Force
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'third_party/gemmi/include/gemmi/third_party/tao/LICENSE') -Destination (Join-Path $licenses 'PEGTL-MIT.txt') -Force
    Copy-Item -LiteralPath (Join-Path $ProjectRoot 'third_party/gemmi/FAST_FLOAT_LICENSE_MIT.txt') -Destination (Join-Path $licenses 'fast_float-MIT.txt') -Force

    # The patcher verifies the payload before touching any installed files.
    # Paths in the manifest are normalized to '/' separators.
    $fileRecords = @(Get-YoungcraftPortableFileRecords -Root $stage | Where-Object { $_.path -ne 'package-manifest.json' })
    $packageInfo = [ordered]@{ schema = 1; files = $fileRecords }
    $packageInfo | ConvertTo-Json -Depth 5 |
        Set-Content -LiteralPath (Join-Path $stage 'package-manifest.json') -Encoding UTF8

    if ($DesktopUpdate) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $pending = "$ZipPath.pending"
        if ([IO.File]::Exists($pending)) { throw "Pending archive exists: $pending" }
        try {
            [IO.Compression.ZipFile]::CreateFromDirectory($actualDist,$pending,[IO.Compression.CompressionLevel]::Fastest,$false)
            if ([IO.File]::Exists($ZipPath)) { [IO.File]::Replace($pending,$ZipPath,[NullString]::Value) }
            else { [IO.File]::Move($pending,$ZipPath) }
        } finally { if ([IO.File]::Exists($pending)) { [IO.File]::Delete($pending) } }
    } else {
        Compress-Archive -Path (Join-Path $actualDist '*') -DestinationPath $ZipPath -CompressionLevel Optimal -Force
    }
} finally {
    # The existing distribution directory remains in place.
}

$worker = Join-Path $actualDist 'mm_runtime/YoungcraftMM.exe'
if (-not (Test-Path -LiteralPath $worker)) { throw "배포본에 MM worker가 없습니다: $worker" }
Write-Host "portable 완료: $actualDist"
Write-Host "MM worker: $worker"
Write-Host "xTB runtime: $(Join-Path $actualDist 'xtb_runtime/xtb.exe')"
Write-Host "ZIP: $ZipPath"
if ($DesktopUpdate) { return }
& (Join-Path $PSScriptRoot 'create_standalone.ps1') -PackageZip $ZipPath -OutputPath $StandalonePath -BuildDirectory $BuildDir
