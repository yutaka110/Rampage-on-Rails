[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$release = [IO.Path]::GetFullPath((Join-Path $repoRoot '..\generated\outputs\Release'))
$sourceExe = Join-Path $release 'GE3.exe'
$sourceResources = Join-Path $release 'Resources'
$courseRelativePath = 'Resources\courses\ShortCompleteRun.course'

if (!(Test-Path -LiteralPath $sourceExe -PathType Leaf) -or
    !(Test-Path -LiteralPath (Join-Path $release $courseRelativePath) -PathType Leaf)) {
    throw "Build CG4.sln in Release x64 first. Game or course files are missing from $release."
}

$tempRoot = (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
$previewPath = Join-Path $tempRoot ('Rampage-Miniboss-' + [IO.Path]::GetRandomFileName())
$previewDirectory = New-Item -ItemType Directory -Path $previewPath
$game = $null

try {
    Copy-Item -LiteralPath $sourceExe -Destination $previewPath
    Copy-Item -LiteralPath $sourceResources -Destination $previewPath -Recurse
    Get-ChildItem -LiteralPath $release -Filter '*.dll' -File | Copy-Item -Destination $previewPath
    New-Item -ItemType Directory -Path (Join-Path $previewPath 'logs') | Out-Null

    # Keep the route and carrier deployment while removing the earlier waves that gate it.
    $course = Join-Path $previewPath $courseRelativePath
    $lines = [IO.File]::ReadAllLines($course) | Where-Object {
        $fields = $_ -split '\|'
        switch ($fields[0]) {
            'wave'            { $fields[1] -eq 'short-mothership' }
            'enemy_placement' { $fields[4] -eq 'short-mothership' }
            'encounter_beat'   { $fields[4] -eq 'short-mothership' }
            'event'           { $fields[2] -ne 'enemy_wave' }
            default           { $true }
        }
    }
    [IO.File]::WriteAllLines($course, [string[]]$lines, [Text.UTF8Encoding]::new($false))

    $launch = [Diagnostics.ProcessStartInfo]::new((Join-Path $previewPath 'GE3.exe'))
    $launch.WorkingDirectory = $previewPath
    $launch.UseShellExecute = $false
    $launch.EnvironmentVariables['GE3_SUNFALL_PREVIEW_DISTANCE'] = '3290'
    $launch.EnvironmentVariables['GE3_SUNFALL_PREVIEW_FREEZE'] = '0'
    $previewOverrides = @(
        'GE3_REAR_PURSUIT_PREVIEW', 'GE3_COURSE_FRAME_EXPORT',
        'GE3_HEAVY_TUTORIAL_AUDIT', 'GE3_BASIC_TUTORIAL_AUDIT', 'GE3_POST_BOSS_AUDIT'
    )
    foreach ($name in $previewOverrides) {
        $launch.EnvironmentVariables.Remove($name)
    }

    $game = [Diagnostics.Process]::Start($launch)
    $game.WaitForExit()
    if ($game.ExitCode -ne 0) {
        throw "GE3 exited with code $($game.ExitCode)."
    }
} finally {
    # An interrupted console may leave the game running and using the copy.
    if ($null -eq $game -or $game.HasExited) {
        $finishedPreview = Get-Item -LiteralPath $previewPath -ErrorAction SilentlyContinue
        if ($finishedPreview -and $finishedPreview.FullName -eq $previewDirectory.FullName -and
            $finishedPreview.Parent.FullName.TrimEnd('\') -eq $tempRoot.TrimEnd('\') -and
            !($finishedPreview.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Remove-Item -LiteralPath $finishedPreview.FullName -Recurse -Force -ErrorAction Continue
        }
    }
}
