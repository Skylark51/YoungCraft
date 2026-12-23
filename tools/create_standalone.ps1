# Build one offline EXE from an already complete portable ZIP. Does not rebuild
# Youngcraft or modify the source portable package. Windows .NET Framework 4.5+
# is the only launcher prerequisite; all application runtimes stay in the ZIP.
[CmdletBinding()]
param(
    [string]$PackageZip = '',
    [string]$OutputPath = '',
    [string]$BuildDirectory = ''
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Invoke-HiddenNative.ps1')
if ([string]::IsNullOrWhiteSpace($PackageZip)) { $PackageZip = Join-Path (Split-Path -Parent $PSScriptRoot) 'Youngcraft-portable.zip' }
if ([string]::IsNullOrWhiteSpace($OutputPath)) { $OutputPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'Youngcraft-Standalone.exe' }
$PackageZip = (Resolve-Path -LiteralPath $PackageZip).Path
$OutputPath = [IO.Path]::GetFullPath($OutputPath)
# The desktop is the only place where the standalone uses the native filename.
if ([IO.Path]::GetFileName($OutputPath).Equals('Youngcraft.exe', [StringComparison]::OrdinalIgnoreCase)) {
    $desktop = [Environment]::GetFolderPath('Desktop')
    if (-not $desktop -or -not $OutputPath.Equals((Join-Path $desktop 'YoungCraft.exe'), [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Use Youngcraft-Standalone.exe outside the Windows Desktop to protect the native executable.'
    }
    if (Test-Path -LiteralPath $OutputPath -PathType Leaf) {
        $existing = Get-Item -LiteralPath $OutputPath -Force
        if ($existing.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Invalid Desktop launcher: $OutputPath" }
        $assembly = try { [Reflection.AssemblyName]::GetAssemblyName($OutputPath).Name } catch [BadImageFormatException] { $null }
        if ($assembly -ne 'Youngcraft-Standalone') { throw "The existing Desktop executable is not the Youngcraft single-file launcher: $OutputPath" }
    }
}
if ([IO.Path]::GetExtension($OutputPath) -ine '.exe') { throw 'OutputPath must have an .exe extension.' }
$compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
if (-not (Test-Path -LiteralPath $compiler)) {
    $compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework/v4.0.30319/csc.exe'
}
if (-not (Test-Path -LiteralPath $compiler)) { throw 'Windows .NET Framework C# compiler was not found.' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
# Build files stay flat in the existing project directory.
if (-not $BuildDirectory) { $BuildDirectory = Join-Path (Split-Path -Parent $PSScriptRoot) '.build' }
$stage = (Resolve-Path -LiteralPath $BuildDirectory -ErrorAction Stop).Path
$snapshot = Join-Path $stage 'standalone-build-payload.zip'
$manifest = Join-Path $stage 'standalone-build-manifest.json'
$hashPath = Join-Path $stage 'standalone-build.sha256'
$temporaryExe = Join-Path $stage 'Youngcraft-Standalone.exe'
# Resolve-Path retains 8.3 aliases. Compare both existing parent directories
# through the same filesystem alias before creating any build files.
$pathAliases = New-Object -ComObject Scripting.FileSystemObject
$buildKey = Join-Path $pathAliases.GetFolder($stage).ShortPath 'Youngcraft-Standalone.exe'
$outputKey = Join-Path $pathAliases.GetFolder((Split-Path -Parent $OutputPath)).ShortPath ([IO.Path]::GetFileName($OutputPath))
Write-Verbose "Standalone build path: $temporaryExe; requested: $OutputPath; keys: $buildKey; $outputKey"
if ($buildKey.Equals($outputKey, [StringComparison]::OrdinalIgnoreCase)) { throw 'OutputPath must be outside the build file path.' }
$publishPath = Join-Path (Split-Path -Parent $OutputPath) 'standalone-publish.tmp'
$buildFiles = @($snapshot, $manifest, $hashPath, $temporaryExe, $publishPath)
foreach ($file in $buildFiles) { if (Test-Path -LiteralPath $file) { throw "Build file already exists: $file" } }
if (-not (Test-Path -LiteralPath (Split-Path -Parent $OutputPath) -PathType Container)) { throw 'Output directory must already exist.' }
$publish = $null
try {
    # Snapshot with read sharing only: packaging cannot rewrite our input midway.
    $source = [IO.File]::Open($PackageZip, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $destination = [IO.File]::Create($snapshot)
        try { $source.CopyTo($destination) } finally { $destination.Dispose() }
    } finally { $source.Dispose() }
    $archive = [IO.Compression.ZipFile]::OpenRead($snapshot)
    try {
        $entries = @($archive.Entries | Where-Object { $_.FullName -ieq 'package-manifest.json' })
        if ($entries.Count -ne 1) { throw 'Portable ZIP must contain exactly one root package-manifest.json.' }
        if ($entries[0].Length -gt 32MB) { throw 'Package manifest is too large.' }
        $input = $entries[0].Open()
        try {
            $output = [IO.File]::Create($manifest)
            try { $input.CopyTo($output) } finally { $output.Dispose() }
        } finally { $input.Dispose() }
        $info = Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($info.schema -ne 1 -or -not ($info.files | Where-Object { $_.path -ieq 'Youngcraft.exe' })) {
            throw 'Portable manifest schema 1 with a root Youngcraft.exe is required.'
        }
    } finally { $archive.Dispose() }
    $payload = $snapshot
    $packer = 'C:\Program Files\Adobe\Acrobat DC\Acrobat\plug_ins\Preflight\UnpackTool\7za.exe'
    if (!(Test-Path -LiteralPath $packer)) {
        $packer = (Get-Command 7z.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
    }
    $compact = Join-Path (Split-Path -Parent $PSScriptRoot) 'Youngcraft-portable.7z'
    $fresh = (Test-Path -LiteralPath $compact) -and
        (Get-Item -LiteralPath $compact).LastWriteTimeUtc -ge (Get-Item -LiteralPath $PackageZip).LastWriteTimeUtc
    if ([IO.Path]::GetFileName($OutputPath) -ieq 'YoungCraft.exe' -and ($fresh -or $packer)) {
        $root = Split-Path -Parent $PSScriptRoot
        $payload = Join-Path $root 'Youngcraft-portable.7z'
        if (!(Test-Path $payload) -or (Get-Item $PackageZip).LastWriteTimeUtc -gt (Get-Item $payload).LastWriteTimeUtc) {
            $next = "$payload.pending"
            if (Test-Path $next) { throw "File already exists: $next" }
            Push-Location $root
            try {
                $compressionExit = Invoke-YoungcraftNative -FilePath $packer -Arguments @('a', '-t7z', '-mx=9', '-ms=on', '-m0=BCJ2', '-m1=LZMA2:d=64m', '-m2=LZMA:d=4m', '-m3=LZMA:d=4m', '-mb0:1', '-mb0s1:2', '-mb0s2:3', $next, './dist/*')
                if ($compressionExit -ne 0) { throw 'Compression failed' }
                if (Test-Path $payload) { [IO.File]::Replace($next,$payload,[NullString]::Value) }
                else { [IO.File]::Move($next,$payload) }
            } finally { Pop-Location }
        }
        $tarInfo = [Diagnostics.ProcessStartInfo]::new()
        $tarInfo.FileName = Join-Path $env:WINDIR 'System32/tar.exe'
        $tarInfo.Arguments = '-xOf "' + $payload + '" package-manifest.json'
        $tarInfo.UseShellExecute = $false
        $tarInfo.CreateNoWindow = $true
        $tarInfo.RedirectStandardOutput = $true
        $tarInfo.RedirectStandardError = $true
        $tar = [Diagnostics.Process]::Start($tarInfo)
        $sha256 = [Security.Cryptography.SHA256]::Create()
        try {
            $tarError = $tar.StandardError.ReadToEndAsync()
            $embeddedHash = [BitConverter]::ToString($sha256.ComputeHash($tar.StandardOutput.BaseStream)).Replace('-', '')
            $tar.WaitForExit()
            if ($tar.ExitCode -ne 0) { throw ('Archive manifest read failed: ' + $tarError.Result) }
            if ($embeddedHash -ne (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash) { throw 'Archive manifest mismatch' }
        } finally {
            $sha256.Dispose()
            $tar.Dispose()
        }
    }
    [IO.File]::WriteAllText($hashPath, (Get-FileHash -LiteralPath $payload -Algorithm SHA256).Hash.ToLowerInvariant(), [Text.Encoding]::ASCII)
    $arguments = @(
        '/nologo', '/target:winexe', '/platform:anycpu', '/optimize+',
        "/out:$temporaryExe", '/reference:System.Windows.Forms.dll',
        '/reference:System.IO.Compression.dll', '/reference:System.IO.Compression.FileSystem.dll',
        '/reference:System.Web.Extensions.dll',
        "/resource:$payload,YoungcraftStandalone.Payload",
        "/resource:$manifest,YoungcraftStandalone.Manifest",
        "/resource:$hashPath,YoungcraftStandalone.PayloadHash"
    )
    $icon = Join-Path (Split-Path -Parent $PSScriptRoot) 'resources/youngcraft.ico'
    if (Test-Path -LiteralPath $icon) { $arguments += "/win32icon:$icon" }
    $arguments += (Join-Path $PSScriptRoot 'YoungcraftStandalone.cs')
    $compilerExit = Invoke-YoungcraftNative -FilePath $compiler -Arguments $arguments
    if ($compilerExit -ne 0) { throw "Standalone compilation failed: $compilerExit" }
    $parent = [IO.Path]::GetDirectoryName($OutputPath)
    # Prevent output junctions/symlinks from redirecting publishing elsewhere.
    $ancestor = $OutputPath
    while ($ancestor) {
        if ((Test-Path -LiteralPath $ancestor) -and ((Get-Item -LiteralPath $ancestor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Standalone output cannot traverse reparse points: $ancestor"
        }
        $ancestor = [IO.Path]::GetDirectoryName($ancestor)
    }
    $publish = $publishPath
    [IO.File]::Copy($temporaryExe, $publish, $false)
    if ([IO.File]::Exists($OutputPath)) { [IO.File]::Replace($publish, $OutputPath, [NullString]::Value) }
    else { [IO.File]::Move($publish, $OutputPath) }
    $publish = $null
    Write-Output "Standalone: $OutputPath"
    Write-Output "Payload SHA256: $([IO.File]::ReadAllText($hashPath))"
} finally {
    if ($publish -and [IO.File]::Exists($publish)) { [IO.File]::Delete($publish) }
    foreach ($file in @($snapshot, $manifest, $hashPath, $temporaryExe)) {
        if (Test-Path -LiteralPath $file -PathType Leaf) { Remove-Item -LiteralPath $file -Force }
    }
}
