[CmdletBinding()]
param([switch]$Lightning)

$ErrorActionPreference = 'Stop'
$release = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\generated\outputs\Release'))
$exe = Join-Path $release 'GE3.exe'

if (!(Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "Build CG4.sln in Release x64 first. Game executable is missing from $release."
}

$launch = [Diagnostics.ProcessStartInfo]::new($exe)
$launch.WorkingDirectory = $release
$launch.UseShellExecute = $false
$launch.Arguments = '--rail-shooter'
foreach ($name in @($launch.EnvironmentVariables.Keys)) {
    if ($name -like 'GE3_*') { $launch.EnvironmentVariables.Remove($name) }
}
$launch.EnvironmentVariables['GE3_REAR_PURSUIT_PREVIEW'] = if ($Lightning) { '2' } else { '3' }
[Diagnostics.Process]::Start($launch) | Out-Null
