#requires -Version 5.1

$ErrorActionPreference = 'Stop'

if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) {
    throw 'Build this source package on Windows 10 or Windows 11.'
}

$root = $PSScriptRoot
$extensionDir = Join-Path $root 'browser-extension'
$iconGenerator = Join-Path $root 'tools\generate_icon.ps1'
$manifestPath = Join-Path $extensionDir 'manifest.firefox.json'
$artworkPath = Join-Path $root 'packaging\assets\MediaFlyouts.png'

foreach ($requiredPath in @($iconGenerator, $manifestPath, $artworkPath)) {
    if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
        throw "Required source file is missing: $requiredPath"
    }
}

$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.version -ne '1.2.0') {
    throw "Expected Firefox extension version 1.2.0; found $($manifest.version)."
}

& $iconGenerator -Variant app
if (-not $?) {
    throw 'The extension icon generation step failed.'
}

$outputDir = Join-Path $root 'dist'
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
$archivePath = Join-Path $outputDir "MediaFlyouts-Firefox-$($manifest.version).zip"
if (Test-Path -LiteralPath $archivePath) {
    Remove-Item -LiteralPath $archivePath -Force
}

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$files = @(
    @{ Source = (Join-Path $extensionDir 'manifest.firefox.json'); Entry = 'manifest.json' },
    @{ Source = (Join-Path $extensionDir 'background.js'); Entry = 'background.js' },
    @{ Source = (Join-Path $extensionDir 'media-hooks.js'); Entry = 'media-hooks.js' },
    @{ Source = (Join-Path $extensionDir 'media-probe.js'); Entry = 'media-probe.js' },
    @{ Source = (Join-Path $extensionDir 'icons\icon-48.png'); Entry = 'icons/icon-48.png' },
    @{ Source = (Join-Path $extensionDir 'icons\icon-96.png'); Entry = 'icons/icon-96.png' }
)

foreach ($file in $files) {
    if (-not (Test-Path -LiteralPath $file.Source -PathType Leaf)) {
        throw "Required build input is missing: $($file.Source)"
    }
}

$fileStream = [System.IO.File]::Open(
    $archivePath,
    [System.IO.FileMode]::Create,
    [System.IO.FileAccess]::ReadWrite,
    [System.IO.FileShare]::None
)
$archive = $null
try {
    $archive = New-Object System.IO.Compression.ZipArchive(
        $fileStream,
        [System.IO.Compression.ZipArchiveMode]::Create
    )
    foreach ($file in $files) {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive,
            $file.Source,
            $file.Entry,
            [System.IO.Compression.CompressionLevel]::Optimal
        ) | Out-Null
    }
}
finally {
    if ($null -ne $archive) {
        $archive.Dispose()
    }
    else {
        $fileStream.Dispose()
    }
}

$archive = [System.IO.Compression.ZipFile]::OpenRead($archivePath)
try {
    $actualEntries = @($archive.Entries | ForEach-Object { $_.FullName } | Sort-Object)
    $expectedEntries = @(
        'background.js',
        'icons/icon-48.png',
        'icons/icon-96.png',
        'manifest.json',
        'media-hooks.js',
        'media-probe.js'
    ) | Sort-Object
    $entryDifferences = @(Compare-Object $expectedEntries $actualEntries)
    if ($entryDifferences.Count -gt 0) {
        throw "Unexpected archive entries: $($actualEntries -join ', ')"
    }

    $manifestEntry = $archive.GetEntry('manifest.json')
    $reader = New-Object System.IO.StreamReader($manifestEntry.Open())
    try {
        $builtManifest = $reader.ReadToEnd() | ConvertFrom-Json
    }
    finally {
        $reader.Dispose()
    }
    if ($builtManifest.version -ne $manifest.version) {
        throw 'The built manifest version does not match the source manifest.'
    }
}
finally {
    $archive.Dispose()
}

Write-Output "Built and verified $archivePath"
