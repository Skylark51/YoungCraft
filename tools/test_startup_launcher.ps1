param(
    [string]$Launcher = '',
    [string]$PackageDirectory = ''
)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
if (-not $Launcher) { $Launcher = Join-Path $project 'Youngcraft-Standalone.exe' }
if (-not $PackageDirectory) { $PackageDirectory = Join-Path $project 'dist' }
$Launcher = (Resolve-Path -LiteralPath $Launcher).Path
$PackageDirectory = (Resolve-Path -LiteralPath $PackageDirectory).Path
# Invoke verification methods without Main: no extraction, migration, or writes.
$assembly = [Reflection.Assembly]::LoadFile($Launcher)
$type = $assembly.GetType('YoungcraftStandalone', $true)
$flags = [Reflection.BindingFlags]'Static,NonPublic'
$resource = $type.GetMethod('ResourceBytes', $flags)
$read = $type.GetMethod('ReadManifest', $flags)
$verify = $type.GetMethod('VerifyCache', $flags)
$safe = $type.GetMethod('SafeRelative', $flags)
$manifest = $resource.Invoke($null, [object[]]@('YoungcraftStandalone.Manifest'))
$hash = $type.GetMethod('HashBytes', $flags).Invoke($null, [object[]]@(,$manifest))
$records = $read.Invoke($null, [object[]]@(,$manifest))
$verify.Invoke($null, [object[]]@($PackageDirectory, $hash, $records, $false, $false))
Write-Output 'PASS full package SHA256 verification'
$verify.Invoke($null, [object[]]@($PackageDirectory, $hash, $records, $false, $true))
Write-Output 'PASS startup-only SHA256 verification'
$runtime = $records.Values | Where-Object { $_.path -like 'mm_runtime/*' } | Select-Object -First 1
if (-not $runtime) { throw 'MM runtime fixture is missing.' }
$original = $runtime.sha256
try {
    $runtime.sha256 = '0' * 64
    $verify.Invoke($null, [object[]]@($PackageDirectory, $hash, $records, $false, $true))
    $rejected = $false
    try { $verify.Invoke($null, [object[]]@($PackageDirectory, $hash, $records, $false, $false)) }
    catch { $rejected = $_.Exception.InnerException.Message -like '*SHA256 mismatch*' }
    if (-not $rejected) { throw 'Full verification must reject a wrong engine hash.' }
    Write-Output 'PASS startup defers engines while full verification rejects wrong engine hashes'
} finally { $runtime.sha256 = $original }
foreach ($path in @('../escaped.exe', 'nested/file:stream', 'nested/NUL.exe', '/absolute.exe')) {
    $rejected = $false
    try { $safe.Invoke($null, [object[]]@($path)) }
    catch { $rejected = $true }
    if (-not $rejected) { throw "Unsafe path accepted: $path" }
}
Write-Output 'PASS traversal, ADS, device, and absolute paths rejected'
$rejected = $false
try { $verify.Invoke($null, [object[]]@($PackageDirectory, ('0' * 64), $records, $false, $true)) }
catch { $rejected = $_.Exception.InnerException.Message -like '*manifest SHA256 mismatch*' }
if (-not $rejected) { throw 'Manifest binding must be checked on the fast path.' }
Write-Output 'PASS manifest binding enforced on the fast path'
$startup = @($records.Values | Where-Object { $_.path -notlike 'mm_runtime/*' -and $_.path -notlike 'xtb_runtime/*' })
Write-Output "Startup files: $($startup.Count); startup bytes: $(($startup | Measure-Object size -Sum).Sum)"
