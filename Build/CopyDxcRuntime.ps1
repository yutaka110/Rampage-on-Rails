[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SdkBin,
    [Parameter(Mandatory = $true)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$compilerSource = Join-Path $SdkBin 'dxcompiler.dll'
$validatorSource = Join-Path $SdkBin 'dxil.dll'
$compilerOutput = Join-Path $OutputDirectory 'dxcompiler.dll'
$validatorOutput = Join-Path $OutputDirectory 'dxil.dll'
$internalValidatorStamp = Join-Path $OutputDirectory 'dxcompiler.internal-validator.sha256'

if (-not (Test-Path -LiteralPath $compilerSource -PathType Leaf)) {
    throw "DXC runtime is missing: $compilerSource"
}

$hasExternalValidator = Test-Path -LiteralPath $validatorSource -PathType Leaf
if (-not $hasExternalValidator) {
    # Older SDK builds use Windows version numbers such as 10.0.19041.
    # DXC release versions started always using the internal validator in 1.8.2505.
    $info = (Get-Item -LiteralPath $compilerSource).VersionInfo
    $version = [version]::new($info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart)
    if ($version.Major -ne 1 -or $version -lt [version]'1.8.2505.0') {
        throw "DXC $version is missing its companion validator: $validatorSource"
    }
}

Copy-Item -LiteralPath $compilerSource -Destination $compilerOutput -Force
if ($hasExternalValidator) {
    Copy-Item -LiteralPath $validatorSource -Destination $validatorOutput -Force
    if (Test-Path -LiteralPath $internalValidatorStamp -PathType Leaf) {
        Remove-Item -LiteralPath $internalValidatorStamp -Force
    }
} else {
    if (Test-Path -LiteralPath $validatorOutput -PathType Leaf) {
        Remove-Item -LiteralPath $validatorOutput -Force
    }
    $sha256 = [System.Security.Cryptography.SHA256]::Create()
    try {
        $hash = [BitConverter]::ToString($sha256.ComputeHash([System.IO.File]::ReadAllBytes($compilerOutput))).Replace('-', '')
    } finally {
        $sha256.Dispose()
    }
    Set-Content -LiteralPath $internalValidatorStamp -Value $hash -Encoding ASCII
    Write-Output "DXC $version uses its internal validator."
}
