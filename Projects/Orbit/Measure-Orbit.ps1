# Run against the Windows export. All generated scenes and reports stay in a fresh temporary copy.
[CmdletBinding()]
param(
    [string]$BuildDirectory = (Join-Path $PSScriptRoot 'Builds/Orbit/Windows-x64'),
    [ValidateRange(1, 100000)]
    [int]$Frames = 6000
)

$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath (Join-Path $BuildDirectory 'Orbit.exe') -PathType Leaf)) {
    throw 'Build Orbit for Windows before running this check.'
}
$destination = Join-Path ([System.IO.Path]::GetTempPath()) ('ZealOrbit-' + [guid]::NewGuid().ToString('N'))
Copy-Item -LiteralPath $BuildDirectory -Destination $destination -Recurse
Write-Output "Results in $destination"
$executable = Join-Path $destination 'Orbit.exe'
$scenePath = Join-Path $destination 'Assets/Scenes/Principal.zealscene'
$scene = Get-Content -LiteralPath $scenePath -Raw | ConvertFrom-Json
$actor = $scene.objects[0] | ConvertTo-Json -Depth 20
$scene.editorView.camera.position = @(0, 3.8, 11)
$scene.editorView.camera.pitch = -9
foreach ($count in 1, 8, 32) {
    $center = [math]::Min(3.5, ($count - 1) * 0.5)
    $scene.objects = @(foreach ($index in 0..($count - 1)) {
        $robot = $actor | ConvertFrom-Json
        $robot.id = $index + 1
        $robot.name = "Orbit $index"
        $x = (($index % 8) - $center) * 1.65
        $z = -3 * [math]::Floor($index / 8)
        $robot.transform.position = @($x, 0, $z)
        $robot
    })
    $positions = @($scene.objects | ForEach-Object { $_.transform.position -join ',' } | Sort-Object -Unique)
    if ($positions.Count -ne $count) { throw 'Duplicate actor positions' }
    [System.IO.File]::WriteAllText($scenePath, ($scene | ConvertTo-Json -Depth 25), [System.Text.UTF8Encoding]::new($false))
    $log = Join-Path $destination "actors-$count.log"
    $errors = Join-Path $destination "actors-$count.err"
    $arguments = "--smoke-test --smoke-frames $Frames --strict-scripts --screenshot group$count.tga"
    $process = Start-Process -FilePath $executable -WorkingDirectory $destination -WindowStyle Hidden `
        -ArgumentList $arguments -RedirectStandardOutput $log -RedirectStandardError $errors -PassThru
    $process.WaitForExit()
    Get-Content -LiteralPath $log, $errors
    if ($process.ExitCode -ne 0) { throw "Player failed with $count actors" }
    if ($Frames -gt 20 -and -not (Select-String -LiteralPath $log -SimpleMatch "Poses=$count |" -Quiet)) {
        throw "Expected $count active poses"
    }
}
