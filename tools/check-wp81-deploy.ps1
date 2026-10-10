# Would the Windows Phone 8.1 deployment tool take this package?
#
# Before it installs anything, "Windows Phone Application Deployment (8.1)"
# runs a "deployment optimization" over the package: every .dll, .exe and
# .winmd goes to the SDK's crossgen (MDILXAPCompile). A native image is
# passed over; a .winmd crossgen cannot load stops the deployment with
# "Deployment optimization failed due to an assembly that's not valid" -
# for one, a public WinRT type outside the namespace its .winmd is named
# after (QtXaml.Q in WhatsApp.winmd, docs\qt-architecture.md).
#
# This runs the same step here, without a phone:
#
#     tools\check-wp81-deploy.ps1                   the newest package in src\app\bin\wp81
#     tools\check-wp81-deploy.ps1 -Package x.appx
#
# Exit code 0: the tool will go on to install it; 1: it will refuse; 2: no
# Windows Phone 8.1 SDK here (nothing checked).
param([string]$Package)

$sdk = Join-Path ${env:ProgramFiles(x86)} 'Microsoft SDKs\Windows Phone\v8.1\Tools\MDILXAPCompile'
if (-not (Test-Path (Join-Path $sdk 'MDILXAPCompile.exe'))) {
    Write-Host "check-wp81-deploy: no Windows Phone 8.1 SDK tools at $sdk, nothing checked"
    exit 2
}
if (-not $Package) {
    $bin = Join-Path (Split-Path -Parent $PSScriptRoot) 'src\app\bin\wp81'
    $newest = Get-ChildItem $bin -Recurse -Filter *.appx -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -notmatch '\\Dependencies\\' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $newest) { Write-Host "check-wp81-deploy: no package under $bin"; exit 1 }
    $Package = $newest.FullName
}
$Package = (Resolve-Path $Package).Path

$work = Join-Path ([System.IO.Path]::GetTempPath()) ('wp81-deploy-check-' + [System.Guid]::NewGuid().ToString('N'))
$in = Join-Path $work 'in'
$out = Join-Path $work 'out'
$log = Join-Path $work 'mdil.log'
New-Item -ItemType Directory -Force $out | Out-Null
try {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($Package, $in)
    # crossgen's own complaints about native images go to the console: the
    # log has the verdicts
    & (Join-Path $sdk 'MDILXAPCompile.exe') "/In:$in" "/Out:$out" "/Config:$(Join-Path $sdk 'MDILXapCompileInput.xml')" "/Log:$log" /AppX 2>&1 | Out-Null
    $code = $LASTEXITCODE
    Write-Host "check-wp81-deploy: $Package"
    $file = ''
    $refused = @()
    foreach ($line in [System.IO.File]::ReadAllLines($log)) {
        if ($line -match '^Processing file: (.*)$') { $file = Split-Path -Leaf $Matches[1] }
        elseif ($line -match 'rejected .* as not a managed assembly') { Write-Host ("  {0,-24} native" -f $file) }
        elseif ($line -match '^Error processing assembly') { $refused += $file }
        elseif ($line -match '^Raw error code: (\d+)') { Write-Host ("  {0,-24} REFUSED (0x{1:X8})" -f $file, [uint32]$Matches[1]) }
        elseif ($line -match '^File .* output ' -and $file -match '\.(dll|exe|winmd)$') { Write-Host ("  {0,-24} ok" -f $file) }
    }
    if ($code -ne 0) {
        Write-Host "check-wp81-deploy: the deployment tool will refuse this package (MDILXAPCompile exit code $code): $($refused -join ', ')"
        exit 1
    }
    Write-Host 'check-wp81-deploy: ok'
    exit 0
} finally {
    if (Test-Path $work) { [System.IO.Directory]::Delete($work, $true) }
}
