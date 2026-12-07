# Manual Windows CI integration check after publishing a new stable release.
# Downloads official 0.1.7 and 0.1.8, then lets the unmodified 0.1.7 GUI
# perform the actual GitHub update. Game data and packages use an isolated temp root; the CI-only profile is removed afterwards.
$ErrorActionPreference = 'Stop'
$repo = 'MRCheekeBreeke/VoxGie-Launcher'
$base = Join-Path $env:RUNNER_TEMP ("voxgie-live-update-" + [guid]::NewGuid().ToString('N'))
# Qt uses SHGetKnownFolderPath, not the LOCALAPPDATA environment variable.
# Run only on a disposable Actions runner, and refuse to touch an existing profile.
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Use only on an isolated GitHub Actions runner' }
$appConfigDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'VoxGie/VoxGieLauncher'
if (Test-Path $appConfigDir) { throw 'Refusing to alter an existing launcher profile' }
$createdProfile = $false
$oldToken = $env:GH_TOKEN
$oldPath = $env:PATH
New-Item -ItemType Directory -Path $base | Out-Null
try {
    $latest = gh api "repos/$repo/releases/latest" | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $latest.tag_name -ne '0.1.8' -or $latest.draft -or $latest.prerelease) { throw 'Expected public stable 0.1.8 at /latest' }
    foreach ($tag in @('0.1.7', '0.1.8')) {
        $info = gh api "repos/$repo/releases/tags/$tag" | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0) { throw "Cannot fetch $tag release" }
        $name = "VoxGie-Launcher-$tag-windows-x64.zip"
        $asset = @($info.assets | Where-Object { $_.name -eq $name })
        if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[0-9a-f]{64}$') { throw "Missing official ZIP or digest for $tag" }
        $dir = Join-Path $base $tag
        New-Item -ItemType Directory -Path $dir | Out-Null
        gh release download $tag -R $repo -p $name -D $dir
        if ($LASTEXITCODE -ne 0) { throw "Failed downloading $tag" }
        $zip = Join-Path $dir $name
        if ((Get-FileHash -Algorithm SHA256 $zip).Hash.ToLowerInvariant() -ne $asset[0].digest.Substring(7)) { throw "Wrong GitHub digest for $tag" }
        Expand-Archive -Path $zip -DestinationPath (Join-Path $dir 'package')
    }
    $root = Join-Path $base '0.1.7/package'
    $oldExe = Join-Path $root 'VoxGieLauncher.exe'
    $expectedExe = Join-Path $base '0.1.8/package/VoxGieLauncher.exe'
    $oldHash = (Get-FileHash -Algorithm SHA256 $oldExe).Hash
    $gameFile = Join-Path $root 'versions/sentinel/game.dat'
    $dataRoot = Join-Path $base 'selected-data-root'
    $worldFile = Join-Path $dataRoot 'worlds/sentinel/world.dat'
    foreach ($file in @($gameFile, $worldFile)) {
        New-Item -ItemType Directory -Path (Split-Path $file) -Force | Out-Null
        [IO.File]::WriteAllText($file, 'preserve-this-test-data')
    }
    New-Item -ItemType Directory -Path $appConfigDir -Force | Out-Null
    $createdProfile = $true
    $config = Join-Path $appConfigDir 'launcher.json'
    @{version=1; data_root=$dataRoot; theme='dusk'} | ConvertTo-Json -Compress | Set-Content -Encoding utf8 $config
    $configBefore = (Get-FileHash -Algorithm SHA256 $config).Hash
    # No CI token, Qt SDK or local checkout DLLs are available to the app.
    $env:GH_TOKEN = ''
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    $original = Start-Process -FilePath $oldExe -WorkingDirectory $root -PassThru
    $pointer = Join-Path $root '.launcher-updates/current.json'
    $deadline = [DateTime]::UtcNow.AddMinutes(4)
    $updated = $null
    while ([DateTime]::UtcNow -lt $deadline) {
        if (Test-Path $pointer) {
            $obj = Get-Content -Raw $pointer | ConvertFrom-Json
            if ($obj.tag -ne '0.1.8' -or $obj.id -notmatch '^[0-9a-f]{64}$') { throw 'Unexpected update pointer' }
            $target = Join-Path $root ".launcher-updates/releases/$($obj.id)/VoxGieLauncher.exe"
            $updated = Get-Process -Name VoxGieLauncher -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $target } | Select-Object -First 1
            if ($updated) {
                $original.Refresh()
                if ($original.HasExited) { break }
            }
        }
        Start-Sleep -Seconds 2
    }
    $original.Refresh()
    if (!$updated -or !$original.HasExited -or $original.ExitCode -ne 0) { throw '0.1.7 did not complete the GitHub update and handoff within four minutes' }
    if ((Get-FileHash -Algorithm SHA256 $target).Hash -ne (Get-FileHash -Algorithm SHA256 $expectedExe).Hash) { throw 'Running updated executable differs from the published ZIP' }
    if ((Get-FileHash -Algorithm SHA256 $oldExe).Hash -ne $oldHash) { throw 'Original executable was modified' }
    foreach ($file in @($gameFile, $worldFile)) {
        if ([IO.File]::ReadAllText($file) -ne 'preserve-this-test-data') { throw "Test data changed: $file" }
    }
    if ((Get-FileHash -Algorithm SHA256 $config).Hash -ne $configBefore) { throw 'Existing config changed during automatic update' }
    Write-Output 'PASS: official 0.1.7 fetched /latest and installed official 0.1.8; new process running; original and test game/world/config data unchanged.'
} finally {
    Get-Process -Name VoxGieLauncher -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($base, [StringComparison]::OrdinalIgnoreCase) } | Stop-Process -Force -ErrorAction SilentlyContinue
    if ($createdProfile) { Remove-Item -Path $appConfigDir -Recurse -Force -ErrorAction SilentlyContinue }
    $env:GH_TOKEN = $oldToken
    $env:PATH = $oldPath
}
