param(
    [Parameter(Mandatory)] [string] $Installer,
    [Parameter(Mandatory)] [string] $Stage,
    [switch] $RequireSignature
)
$ErrorActionPreference = 'Stop'
# Run only on a clean, disposable account. Never replace an existing installation.
$desktop = Join-Path $env:LOCALAPPDATA 'Programs\Agent World\Desktop'
$state = Join-Path $env:LOCALAPPDATA 'Agent World'
$link = Join-Path ([Environment]::GetFolderPath('Programs')) 'Agent World.lnk'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentWorld'
foreach ($path in @($desktop, $state, $link, $key)) {
    if (Test-Path -LiteralPath $path) { throw 'Windows install test needs an unused account.' }
}
function Assert-TrustedBinary([string] $Path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate) {
        throw "Missing trusted timestamped signature on $Path"
    }
    if ($signature.SignerCertificate.Thumbprint -ne $script:signer) { throw 'Unexpected publisher' }
}
$setup = (Resolve-Path -LiteralPath $Installer).Path
if ($RequireSignature) {
    $script:signer = (Get-AuthenticodeSignature -LiteralPath $setup).SignerCertificate.Thumbprint
    Assert-TrustedBinary $setup
}
$install = Start-Process -FilePath $setup -ArgumentList '/S' -Wait -PassThru
if ($install.ExitCode -ne 0 -or !(Test-Path $key) -or !(Test-Path $link)) { throw 'Incomplete install' }
$version = (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../vcpkg.json') | ConvertFrom-Json).'version-string'
if (!$version -or (Get-ItemPropertyValue -LiteralPath $key -Name DisplayVersion) -ne $version) {
    throw 'Installed Windows version differs from the release manifest'
}
foreach ($source in Get-ChildItem -LiteralPath $Stage -Recurse -File) {
    $relative = [IO.Path]::GetRelativePath((Resolve-Path -LiteralPath $Stage).Path, $source.FullName)
    if ($relative -eq 'VERSION') { continue }
    $file = Join-Path $desktop $relative
    if ((Get-FileHash -LiteralPath $file).Hash -ne (Get-FileHash -LiteralPath $source.FullName).Hash) {
        throw "Installed file differs from package: $relative"
    }
    if ($RequireSignature -and $source.Extension -eq '.exe') { Assert-TrustedBinary $file }
}
if (Test-Path $state) { throw 'Installer created a user profile without consent' }
& "$desktop\bin\agent-world.exe" simulate
if ($LASTEXITCODE -ne 0) { throw 'Installed relay failed' }
$uninstall = Join-Path $desktop 'Uninstall.exe'
if ($RequireSignature) { Assert-TrustedBinary $uninstall }
$remove = Start-Process -FilePath $uninstall -ArgumentList '/S' -Wait -PassThru
if ($remove.ExitCode -ne 0 -or (Test-Path $key) -or (Test-Path $link) -or (Test-Path "$desktop\bin")) {
    throw 'Incomplete uninstall'
}
if (!(Test-Path "$state\world.sqlite3")) { throw 'Uninstall deleted user history' }
