# Manual Windows CI integration check after publishing a new stable release.
# Downloads official 0.1.10 and 0.1.12, then lets the unmodified 0.1.10 GUI
# ask for consent and perform the actual GitHub update. Game data and packages use an isolated temp root; the CI-only profile is removed afterwards.
$ErrorActionPreference = 'Stop'
$repo = 'MRCheekeBreeke/VoxGie-Launcher'
$base = Join-Path $env:RUNNER_TEMP ("voxgie-live-update-" + [guid]::NewGuid().ToString('N'))
# Qt uses SHGetKnownFolderPath, not the LOCALAPPDATA environment variable.
# Run only on a disposable Actions runner, and refuse to touch an existing profile.
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Use only on an isolated GitHub Actions runner' }
$appConfigDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'VoxGie/VoxGieLauncher'
if (Test-Path $appConfigDir) { throw 'Refusing to alter an existing launcher profile' }
# Send keys only to the update dialog owned by this isolated test process.
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class UpdatePromptWindow {
    private delegate bool EnumProc(IntPtr hwnd, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc cb, IntPtr data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetWindowTextW(IntPtr hwnd, StringBuilder text, int size);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] private static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr wp, IntPtr lp);
    public static IntPtr Find(uint process, string title) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, _) => {
            uint pid; GetWindowThreadProcessId(h, out pid);
            var text = new StringBuilder(512); GetWindowTextW(h, text, text.Capacity);
            if (pid == process && IsWindowVisible(h) && text.ToString() == title) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static void Key(IntPtr h, int key) {
        if (!PostMessageW(h, 0x100, (IntPtr)key, IntPtr.Zero) || !PostMessageW(h, 0x101, (IntPtr)key, IntPtr.Zero))
            throw new InvalidOperationException("Cannot send key to prompt");
    }
}
"@
function Wait-UpdatePrompt($process) {
    $deadline = [DateTime]::UtcNow.AddMinutes(2)
    while ([DateTime]::UtcNow -lt $deadline) {
        $process.Refresh(); if ($process.HasExited) { throw 'Launcher exited before update prompt' }
        $handle = [UpdatePromptWindow]::Find([uint32]$process.Id, 'Обновление лаунчера')
        if ($handle -ne [IntPtr]::Zero) { return $handle }
        Start-Sleep -Seconds 1
    }
    throw 'Update confirmation was not shown'
}
function Wait-PromptClosed($process) {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ([UpdatePromptWindow]::Find([uint32]$process.Id, 'Обновление лаунчера') -eq [IntPtr]::Zero) { return }
        Start-Sleep -Milliseconds 250
    }
    throw 'Update confirmation did not close'
}
$createdProfile = $false
$oldToken = $env:GH_TOKEN
$oldPath = $env:PATH
New-Item -ItemType Directory -Path $base | Out-Null
try {
    $latest = gh api "repos/$repo/releases/latest" | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $latest.tag_name -ne '0.1.12' -or $latest.draft -or $latest.prerelease) { throw 'Expected public stable 0.1.12 at /latest' }
    foreach ($tag in @('0.1.10', '0.1.12')) {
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
    $root = Join-Path $base '0.1.10/package'
    $oldExe = Join-Path $root 'VoxGieLauncher.exe'
    $expectedExe = Join-Path $base '0.1.12/package/VoxGieLauncher.exe'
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
    $prompt = Wait-UpdatePrompt $original
    if (Test-Path $pointer) { throw 'Update applied without confirmation' }
    [UpdatePromptWindow]::Key($prompt, 27) # Escape = decline
    Wait-PromptClosed $original
    Start-Sleep -Seconds 3
    if (Test-Path $pointer) { throw 'Update applied after declining' }
    $original.Refresh(); if ($original.HasExited) { throw 'Launcher exited after declining' }
    Stop-Process -Id $original.Id -Force; $original.WaitForExit()
    $original = Start-Process -FilePath $oldExe -WorkingDirectory $root -PassThru
    $prompt = Wait-UpdatePrompt $original
    if (Test-Path $pointer) { throw 'Update applied before confirmation on second run' }
    [UpdatePromptWindow]::Key($prompt, 13) # Enter = default Yes
    Wait-PromptClosed $original
    $deadline = [DateTime]::UtcNow.AddMinutes(4)
    $updated = $null
    while ([DateTime]::UtcNow -lt $deadline) {
        if (Test-Path $pointer) {
            $obj = Get-Content -Raw $pointer | ConvertFrom-Json
            if ($obj.tag -ne '0.1.12' -or $obj.id -notmatch '^[0-9a-f]{64}$') { throw 'Unexpected update pointer' }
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
    if (!$updated -or !$original.HasExited -or $original.ExitCode -ne 0) {
        $diagnostic = @()
        $diagnostic += "exited=$($original.HasExited), code=$($original.ExitCode), pointer=$(Test-Path $pointer)"
        $updatesDir = Join-Path $root '.launcher-updates'
        if (Test-Path $updatesDir) { $diagnostic += ((Get-ChildItem $updatesDir -Recurse -Force | Select-Object -First 30 | ForEach-Object { $_.FullName.Replace($root, '') }) -join ',') }
        try {
            Add-Type -AssemblyName UIAutomationClient
            $main = [System.Windows.Automation.AutomationElement]::FromHandle($original.MainWindowHandle)
            $children = $main.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
            foreach ($child in $children) { if ($child.Current.Name) { $diagnostic += $child.Current.Name } }
        } catch { $diagnostic += "UIA failed: $($_.Exception.Message)" }
        throw ('0.1.10 update did not finish: ' + ($diagnostic -join ' | '))
    }
    if ((Get-FileHash -Algorithm SHA256 $target).Hash -ne (Get-FileHash -Algorithm SHA256 $expectedExe).Hash) { throw 'Running updated executable differs from the published ZIP' }
    if ((Get-FileHash -Algorithm SHA256 $oldExe).Hash -ne $oldHash) { throw 'Original executable was modified' }
    foreach ($file in @($gameFile, $worldFile)) {
        if ([IO.File]::ReadAllText($file) -ne 'preserve-this-test-data') { throw "Test data changed: $file" }
    }
    if ((Get-FileHash -Algorithm SHA256 $config).Hash -ne $configBefore) { throw 'Existing config changed during automatic update' }
    Write-Output 'PASS: official 0.1.10 offered an update, respected decline, then installed official 0.1.12 after acceptance; new process running; original and test game/world/config data unchanged.'
} finally {
    Get-Process -Name VoxGieLauncher -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($base, [StringComparison]::OrdinalIgnoreCase) } | Stop-Process -Force -ErrorAction SilentlyContinue
    if ($createdProfile) { Remove-Item -Path $appConfigDir -Recurse -Force -ErrorAction SilentlyContinue }
    $env:GH_TOKEN = $oldToken
    $env:PATH = $oldPath
}
