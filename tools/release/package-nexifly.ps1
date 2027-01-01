param(
  [string]$Out = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "bin\nexifly-release"),
  [string]$Plugin = ""
)
# Builds the two archives the Nexifly preview release ships, laid out like T6Iris 1.4.4:
#   T6Iris-<version>-Source.zip  native source, vendored libraries, licenses, BUILD-MANIFEST.json
#   T6Iris-<version>-Update.zip  Plugins\T6iris.Red32n plus the license and install files
# The update zip is written only when a Release|Win32 plugin exists (t6\bin\Win32\Release\T6iris.Red32n,
# or -Plugin). Nothing is uploaded, tagged, or published.
$ErrorActionPreference = "Stop"
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$version = (Select-String -Path "$root\core\src\Version.hpp" -Pattern 'IWXMVM_VERSION = "([^"]+)"').Matches[0].Groups[1].Value
if (-not $version) { throw "core\src\Version.hpp has no IWXMVM_VERSION" }

function Get-Sha256([string]$Path) {
  return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Copy-Tree([string]$From, [string]$To) {
  if (-not (Test-Path -LiteralPath $From)) { throw "missing $From" }
  New-Item -ItemType Directory -Force -Path $To | Out-Null
  Get-ChildItem -LiteralPath $From -Recurse -File -Force | Where-Object {
    $_.FullName -notmatch '[\\/]\.git([\\/]|$)'
  } | ForEach-Object {
    $rel = $_.FullName.Substring($From.Length).TrimStart('\', '/')
    $dest = Join-Path $To $rel
    New-Item -ItemType Directory -Force -Path (Split-Path $dest -Parent) | Out-Null
    Copy-Item -LiteralPath $_.FullName -Destination $dest -Force
  }
}

function Write-Utf8([string]$Path, [string]$Text) {
  $utf8 = New-Object System.Text.UTF8Encoding $false
  [IO.File]::WriteAllText($Path, $Text, $utf8)
}

if (-not (Test-Path "$root\core\third-party\imgui\imgui.h")) {
  throw "core\third-party is not checked out. Run git submodule update --init --recursive first."
}

$stage = Join-Path ([IO.Path]::GetTempPath()) "T6Iris-nexifly-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Force $stage, $Out | Out-Null
try {
  foreach ($name in @(".clang-format", ".gitmodules", "LICENSE", "build-native.cmd", "BUILD-NATIVE.txt", "THIRD-PARTY.txt")) {
    Copy-Item "$root\$name" (Join-Path $stage $name)
  }
  Copy-Tree "$root\core" "$stage\core"
  # The source zip is the native plugin build, not the whole repository: t6 holds the plugin sources only.
  New-Item -ItemType Directory -Force "$stage\t6\res", "$stage\t6\src" | Out-Null
  Copy-Item "$root\t6\t6.vcxproj" "$stage\t6\t6.vcxproj"
  Copy-Tree "$root\t6\res" "$stage\t6\res"
  Copy-Tree "$root\t6\src" "$stage\t6\src"
  Copy-Tree "$root\licenses" "$stage\licenses"
  New-Item -ItemType Directory -Force "$stage\tools\release" | Out-Null
  Copy-Item "$root\tools\release\OFL-1.1.txt" "$stage\tools\release\OFL-1.1.txt"
  Copy-Item "$root\tools\release\package-nexifly.ps1" "$stage\tools\release\package-nexifly.ps1"
  New-Item -ItemType Directory -Force "$stage\docs\releases" | Out-Null
  Copy-Item "$root\docs\NEXIFLY.md" "$stage\docs\NEXIFLY.md"
  Copy-Item "$root\docs\releases\$version.md" "$stage\docs\releases\$version.md"

  $pluginPath = $Plugin
  if (-not $pluginPath) { $pluginPath = "$root\t6\bin\Win32\Release\T6iris.Red32n" }
  $pluginHash = ""
  if (Test-Path -LiteralPath $pluginPath) { $pluginHash = Get-Sha256 $pluginPath }

  $files = [ordered]@{}
  Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
    $rel = $_.FullName.Substring($stage.Length + 1).Replace("\", "/")
    if ($rel -eq "BUILD-MANIFEST.json") { return }
    $files[$rel] = Get-Sha256 $_.FullName
  }
  $manifest = [ordered]@{
    version = $version
    plugin_sha256 = $pluginHash
    upstream = "https://github.com/Censoreeddd/T6Iris"
    upstream_baseline = "0acb1107b8dd096e387ef8c08830f8385790a9e5"
    source_files = $files
  }
  $manifestPath = Join-Path $stage "BUILD-MANIFEST.json"
  Write-Utf8 $manifestPath (($manifest | ConvertTo-Json -Depth 5) + "`n")

  $sourceZip = Join-Path $Out "T6Iris-$version-Source.zip"
  if (Test-Path -LiteralPath $sourceZip) { Remove-Item -LiteralPath $sourceZip -Force }
  Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $sourceZip -Force
  # Compress-Archive skips dotfiles. Add .clang-format and .gitmodules if they were left out.
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  $zip = [IO.Compression.ZipFile]::Open($sourceZip, "Update")
  try {
    foreach ($dot in @(".clang-format", ".gitmodules")) {
      if (-not $zip.GetEntry($dot)) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $stage $dot), $dot) | Out-Null
      }
    }
  } finally { $zip.Dispose() }
  $sourceHash = Get-Sha256 $sourceZip
  "wrote $sourceZip"
  "SHA-256 $sourceHash"

  if (-not (Test-Path -LiteralPath $pluginPath)) {
    "no Release|Win32 plugin at $pluginPath; skipped T6Iris-$version-Update.zip"
    return
  }

  $update = Join-Path ([IO.Path]::GetTempPath()) "T6Iris-nexifly-update-$([Guid]::NewGuid().ToString('N'))"
  New-Item -ItemType Directory -Force "$update\Plugins", "$update\licenses" | Out-Null
  try {
    Copy-Item -LiteralPath $pluginPath -Destination "$update\Plugins\T6iris.Red32n"
    Copy-Item "$root\LICENSE" "$update\LICENSE.txt"
    Copy-Item "$root\THIRD-PARTY.txt" "$update\THIRD-PARTY.txt"
    Copy-Tree "$root\licenses" "$update\licenses"
    $install = @"
T6Iris $version | Install

This ZIP updates an existing T6Iris installation for Black Ops II on Redacted. If you are installing T6Iris for the first time, start with https://github.com/Censoreeddd/T6Iris/releases.

1. Close the game.
2. Back up Plugins\T6iris.Red32n outside the Plugins folder.
3. Extract this ZIP. Copy its Plugins folder into your game folder and allow Windows to merge the folders and replace T6iris.Red32n. Leave the other files in place.
4. Start the game offline and press F1 to open T6Iris. Do not join online servers with the plugin loaded.

To roll back, close the game and put the backed-up plugin back into Plugins.

The Source ZIP is not needed to install the update.
"@
    Write-Utf8 "$update\INSTALL.txt" ($install + "`n")
    $updateManifest = [ordered]@{
      version = $version
      channel = "Nexifly"
      plugin_sha256 = $pluginHash
      source_zip = "T6Iris-$version-Source.zip"
      source_sha256 = $sourceHash
    }
    Write-Utf8 "$update\BUILD-MANIFEST.json" (($updateManifest | ConvertTo-Json -Depth 3) + "`n")
    $updateZip = Join-Path $Out "T6Iris-$version-Update.zip"
    if (Test-Path -LiteralPath $updateZip) { Remove-Item -LiteralPath $updateZip -Force }
    Compress-Archive -Path (Join-Path $update "*") -DestinationPath $updateZip -Force
    "wrote $updateZip"
    "SHA-256 $(Get-Sha256 $updateZip)"
  } finally {
    Remove-Item -Recurse -Force $update -ErrorAction SilentlyContinue
  }
}
finally {
  Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
}
