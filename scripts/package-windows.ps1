$ErrorActionPreference = 'Stop'
Write-Output '::notice::Packaging started'
$version = '0.1.12'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root
$stage = Join-Path $root 'build/package'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item 'build/Release/VoxGieLauncher.exe' $stage
# Explorer must be able to extract the embedded application icon.
Add-Type -AssemblyName System.Drawing
$icon = [System.Drawing.Icon]::ExtractAssociatedIcon((Join-Path $stage 'VoxGieLauncher.exe'))
if (!$icon) { throw 'Launcher executable is missing its application icon' }
$icon.Dispose()
Copy-Item 'README.md' $stage
New-Item -ItemType Directory -Force "$stage/licenses" | Out-Null
Copy-Item 'licenses/miniz.txt' "$stage/licenses/miniz.txt"
& windeployqt --release --no-translations "$stage/VoxGieLauncher.exe"
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed' }
Write-Output '::notice::Qt deployment completed'
# Copy the supported MSVC redistributable DLLs explicitly. windeployqt can
# silently skip them when VCINSTALLDIR is not set in the runner environment.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or !$vs) { throw 'Visual Studio redistributables not found' }
$redistBase = Join-Path $vs 'VC/Redist/MSVC'
$redist = Get-ChildItem $redistBase -Directory | Where-Object { $_.Name -match '^\d+\.\d+\.\d+(\.\d+)?$' } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (!$redist) { throw 'MSVC redist directory missing' }
$crt = Join-Path $redist.FullName 'x64/Microsoft.VC143.CRT'
if (!(Test-Path $crt -PathType Container)) { throw 'MSVC x64 CRT directory missing' }
Copy-Item "$crt/*.dll" $stage -Force
Write-Output '::notice::MSVC runtime copied'
Copy-Item 'licenses/MSVC-runtime.txt' "$stage/licenses/MSVC-runtime.txt"

Write-Output '::notice::Preparing Qt license files'
# License texts and third-party notices from the exact Qt 6.8.3 qtbase source.
$source = Join-Path $root 'build/qtbase-source.tar.gz'
Invoke-WebRequest -Uri 'https://codeload.github.com/qt/qtbase/tar.gz/c07c2d5a527a644d36e7853d55132ae38921682f' -OutFile $source
$sha = (Get-FileHash -Algorithm SHA256 $source).Hash.ToLowerInvariant()
if ($sha -ne '6460660324c1fbe608af6d1ab029321de4d713baf1eb143f2000ec41fb7e5483') { throw 'Qt source hash mismatch' }
& tar -xzf $source -C 'build'
if ($LASTEXITCODE -ne 0) { throw 'Qt source extraction failed' }
$qt = Join-Path $root 'build/qtbase-c07c2d5a527a644d36e7853d55132ae38921682f'
# Retain every license and attribution, but keep deployed names short: older
# launchers verify releases under a long hashed directory and Windows can reject
# a path exceeding MAX_PATH even though extraction into staging succeeded.
$qtLicenses = Join-Path $stage 'licenses/Qt-LICENSES'
New-Item -ItemType Directory -Force $qtLicenses | Out-Null
$licenseIndex = @(); $licenseNumber = 0
Get-ChildItem "$qt/LICENSES" -File | Sort-Object Name | ForEach-Object {
    $original = $_.Name
    $destinationName = $original
    if ($destinationName.Length -gt 40) { $licenseNumber++; $destinationName = 'long-license-' + $licenseNumber.ToString('D4') + '.txt' }
    Copy-Item $_.FullName (Join-Path $qtLicenses $destinationName)
    $licenseIndex += "$destinationName`t$original"
}
$licenseIndex | Set-Content -Encoding utf8 (Join-Path $qtLicenses 'INDEX.txt')
$thirdparty = Join-Path $qt 'src/3rdparty'
$noticesDir = Join-Path $stage 'licenses/Qt-notices'
New-Item -ItemType Directory -Force $noticesDir | Out-Null
$noticeIndex = @(); $noticeNumber = 0
Get-ChildItem $thirdparty -File -Recurse | Where-Object {
    $_.Name -match '^(LICENSE|COPYING|NOTICE|README)(\.|$)' -or $_.Name -eq 'qt_attribution.json' -or $_.Name -like '*.license'
} | Sort-Object FullName | ForEach-Object {
    $relative = $_.FullName.Substring($thirdparty.Length).TrimStart([char[]]@([char]92, [char]47))
    $noticeNumber++; $destinationName = $noticeNumber.ToString('D5') + '.txt'
    Copy-Item $_.FullName (Join-Path $noticesDir $destinationName)
    $noticeIndex += "$destinationName`t$relative"
}
$noticeIndex | Set-Content -Encoding utf8 (Join-Path $noticesDir 'INDEX.txt')
foreach ($file in @('VoxGieLauncher.exe','Qt6Core.dll','Qt6Gui.dll','Qt6Network.dll','Qt6Widgets.dll','vcruntime140.dll','vcruntime140_1.dll','msvcp140.dll','platforms/qwindows.dll','imageformats/qjpeg.dll','tls/qschannelbackend.dll','licenses/miniz.txt','licenses/Qt-LICENSES/LGPL-3.0-only.txt')) {
    if (!(Test-Path (Join-Path $stage $file) -PathType Leaf)) { throw "Package is missing $file" }
}
Write-Output '::notice::Package contents validated'
$zip = "VoxGie-Launcher-$version-windows-x64.zip"
if (Test-Path "build/$zip") { Remove-Item "build/$zip" }
Compress-Archive -Path "$stage/*" -DestinationPath "build/$zip" -CompressionLevel Optimal
$check = Join-Path $root 'build/package-check'
Expand-Archive -Path "build/$zip" -DestinationPath $check -Force
foreach ($file in @('VoxGieLauncher.exe','Qt6Core.dll','Qt6Gui.dll','Qt6Network.dll','Qt6Widgets.dll','vcruntime140.dll','vcruntime140_1.dll','msvcp140.dll','platforms/qwindows.dll','imageformats/qjpeg.dll','tls/qschannelbackend.dll','licenses/miniz.txt','licenses/Qt-LICENSES/LGPL-3.0-only.txt')) {
    if (!(Test-Path (Join-Path $check $file) -PathType Leaf)) { throw "ZIP is missing $file" }
}
"$((Get-FileHash -Algorithm SHA256 "build/$zip").Hash.ToLowerInvariant())  $zip" | Set-Content -Encoding ascii "build/$zip.sha256"

Write-Output '::notice::ZIP created and checked'
# Start the extracted package with the Qt SDK removed from PATH, so missing
# bundled DLLs/plugins fail here rather than being masked by the SDK. This is
# only a headless startup check, not a visual or gameplay test.
$oldPath = $env:PATH
$oldLocal = $env:LOCALAPPDATA
try {
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    $env:LOCALAPPDATA = Join-Path $root 'build/package-smoke-data'
    New-Item -ItemType Directory -Force $env:LOCALAPPDATA | Out-Null
    $proc = Start-Process -FilePath (Join-Path $check 'VoxGieLauncher.exe') -WorkingDirectory $check -PassThru
    Start-Sleep -Seconds 5
    $proc.Refresh()
    if ($proc.HasExited) { throw "Packaged launcher exited during startup: $($proc.ExitCode)" }
} finally {
    if ($proc -and !$proc.HasExited) { Stop-Process -Id $proc.Id -Force }
    $env:PATH = $oldPath
    $env:LOCALAPPDATA = $oldLocal
}
