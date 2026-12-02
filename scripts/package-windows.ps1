$ErrorActionPreference = 'Stop'
$version = '0.1.0'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root
$stage = Join-Path $root 'build/package'
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item 'build/Release/VoxGieLauncher.exe' $stage
Copy-Item 'README.md' $stage
New-Item -ItemType Directory -Force "$stage/licenses" | Out-Null
Copy-Item 'licenses/miniz.txt' "$stage/licenses/miniz.txt"
& windeployqt --release --no-translations "$stage/VoxGieLauncher.exe"
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed' }

# License texts and third-party notices from the exact Qt 6.8.3 qtbase source.
$source = Join-Path $root 'build/qtbase-source.tar.gz'
Invoke-WebRequest -Uri 'https://codeload.github.com/qt/qtbase/tar.gz/c07c2d5a527a644d36e7853d55132ae38921682f' -OutFile $source
$sha = (Get-FileHash -Algorithm SHA256 $source).Hash.ToLowerInvariant()
if ($sha -ne '6460660324c1fbe608af6d1ab029321de4d713baf1eb143f2000ec41fb7e5483') { throw 'Qt source hash mismatch' }
& tar -xzf $source -C 'build'
if ($LASTEXITCODE -ne 0) { throw 'Qt source extraction failed' }
$qt = Join-Path $root 'build/qtbase-c07c2d5a527a644d36e7853d55132ae38921682f'
Copy-Item "$qt/LICENSES" "$stage/licenses/Qt-LICENSES" -Recurse
$thirdparty = Join-Path $qt 'src/3rdparty'
Get-ChildItem $thirdparty -File -Recurse | Where-Object {
    $_.Name -match '^(LICENSE|COPYING|NOTICE|README)(\.|$)' -or $_.Name -eq 'qt_attribution.json' -or $_.Name -like '*.license'
} | ForEach-Object {
    $relative = $_.FullName.Substring($thirdparty.Length).TrimStart([char[]]@([char]92, [char]47))
    $destination = Join-Path "$stage/licenses/Qt-third-party" $relative
    New-Item -ItemType Directory -Force (Split-Path -Parent $destination) | Out-Null
    Copy-Item $_.FullName $destination
}
foreach ($file in @('VoxGieLauncher.exe','Qt6Core.dll','Qt6Gui.dll','Qt6Network.dll','Qt6Widgets.dll','platforms/qwindows.dll','tls/qschannelbackend.dll','licenses/miniz.txt','licenses/Qt-LICENSES/LGPL-3.0-only.txt')) {
    if (!(Test-Path (Join-Path $stage $file) -PathType Leaf)) { throw "Package is missing $file" }
}
$zip = "VoxGie-Launcher-$version-windows-x64.zip"
if (Test-Path "build/$zip") { Remove-Item "build/$zip" }
Compress-Archive -Path "$stage/*" -DestinationPath "build/$zip" -CompressionLevel Optimal
$check = Join-Path $root 'build/package-check'
Expand-Archive -Path "build/$zip" -DestinationPath $check -Force
foreach ($file in @('VoxGieLauncher.exe','Qt6Core.dll','Qt6Gui.dll','Qt6Network.dll','Qt6Widgets.dll','platforms/qwindows.dll','tls/qschannelbackend.dll','licenses/miniz.txt','licenses/Qt-LICENSES/LGPL-3.0-only.txt')) {
    if (!(Test-Path (Join-Path $check $file) -PathType Leaf)) { throw "ZIP is missing $file" }
}
"$((Get-FileHash -Algorithm SHA256 "build/$zip").Hash.ToLowerInvariant())  $zip" | Set-Content -Encoding ascii "build/$zip.sha256"
