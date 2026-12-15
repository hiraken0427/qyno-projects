# Run in a disposable Windows x64 runner with a verified release candidate.
param(
    [Parameter(Mandatory)][string] $Version,
    [Parameter(Mandatory)][string] $Assets,
    [Parameter(Mandatory)][string] $Output
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Expected a stable version' }
$Assets = (Resolve-Path -LiteralPath $Assets).Path
$Output = (New-Item -ItemType Directory -Force -Path $Output).FullName
$compiler = Join-Path $Assets 'qyc-windows-x64.exe'
$manifest = Get-Content -LiteralPath "$Assets\manifest.json" -Raw | ConvertFrom-Json
$target = $manifest.targets.'windows-x64'
if ($manifest.version -ne $Version -or $manifest.channel -ne 'stable' -or
    $manifest.commit -ne $env:SOURCE_SHA -or $target.size -ne (Get-Item $compiler).Length -or
    $target.sha256 -ne (Get-FileHash $compiler).Hash) { throw 'Unexpected compiler' }

function Invoke-Setup([string]$File, [string[]]$Options) {
    $proc = Start-Process -FilePath $File -ArgumentList (@('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') + $Options) -Wait -PassThru
    if ($proc.ExitCode -ne 0) { throw "Setup failed with exit code $($proc.ExitCode)" }
}

$tools = Join-Path $env:RUNNER_TEMP 'inno'
$download = "$tools.exe"
Invoke-WebRequest 'https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe' -OutFile $download
if ((Get-FileHash $download).Hash -ne '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0') {
    throw 'Unexpected Inno Setup download'
}
Invoke-Setup $download @('/CURRENTUSER','/NOICONS',('/DIR="{0}"' -f $tools))
& "$tools\ISCC.exe" "/DVersion=$Version" "/DAssets=$Assets" "/O$Output" "$PSScriptRoot\qyno.iss"
if ($LASTEXITCODE -ne 0) { throw 'Setup compilation failed' }
$setup = "$Output\QYNO-$Version-x64-setup.exe"
$folder = Join-Path $env:APPDATA 'qyc'
if ((Test-Path $folder) -or (Test-Path 'HKCU:\Software\QYNO\Setup')) { throw 'Expected an empty runner' }
function Read-UserPath {
    (Get-Item 'HKCU:\Environment').GetValue('Path', $null, 'DoNotExpandEnvironmentNames')
}
$before = Read-UserPath
foreach ($enable in @($true,$false)) {
    $options = @('/MERGETASKS="!vscode"')
    if (!$enable) { $options = @('/MERGETASKS="!vscode,!associate,!addtopath"') }
    Invoke-Setup $setup $options
    if ((Get-FileHash "$folder\qyc.exe").Hash -ne $target.sha256) { throw 'Installed compiler hash mismatch' }
    $after = Read-UserPath
    if ($enable -and @($after.Split(';') | Where-Object { $_ -eq $folder }).Count -ne 1) { throw 'Expected one PATH entry' }
    if (!$enable -and $before -cne $after) { throw 'Unexpected PATH change' }
    Invoke-Setup "$folder\unins000.exe" @()
    if ((Test-Path "$folder\qyc.exe") -or $before -cne (Read-UserPath)) { throw 'Uninstall failed' }
}
"hash=$((Get-FileHash $setup).Hash.ToLowerInvariant())" >> $env:GITHUB_OUTPUT
