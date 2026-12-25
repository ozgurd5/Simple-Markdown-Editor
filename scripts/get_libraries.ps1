# Fetches the two libraries and the font the program is built from into third_party\, keeping only what the build needs:
#   Scintilla (the editor, about 2 MB) from scintilla.org, checked against the hash below
#   md4c (the Markdown parser) from its git repository, at the commit below
#   JetBrains Mono (about 1 MB, under the SIL Open Font License) from its repository, checked against the hashes below
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$root = Join-Path (Split-Path $PSScriptRoot) 'third_party'
New-Item -ItemType Directory -Force $root | Out-Null

$scintillaUrl = 'https://www.scintilla.org/scintilla570.zip'
$scintillaHash = '3c295e5d84694b35e5cb7094b78fad617fcc0287390935e381ec2b66d09bb32e'
$md4cTag = 'v0.6.0'
$md4cCommit = '7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4'

if (Test-Path "$root\scintilla\include\Scintilla.h") { Write-Host 'Scintilla is already there.' }
else {
    $zip = Join-Path $root 'scintilla.zip'
    Invoke-WebRequest $scintillaUrl -OutFile $zip -UseBasicParsing -TimeoutSec 60
    try {
        $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
        if ($hash -ne $scintillaHash) { throw "The Scintilla download is not the expected file: $hash" }
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead($zip)
        try {
            foreach ($entry in $archive.Entries) {
                if ($entry.FullName -notmatch '^scintilla/((include|src|win32)/[^/]+\.(h|cxx)|License\.txt|version\.txt)$') { continue }
                $file = Join-Path $root $entry.FullName
                New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $file, $true)
            }
        } finally { $archive.Dispose() }
    } finally { Remove-Item $zip }
    Write-Host 'Scintilla is ready.'
}

if (Test-Path "$root\md4c\entity.c") { Write-Host 'md4c is already there.' }
else {
    $clone = Join-Path $root 'md4c-clone'
    git -c advice.detachedHead=false clone --quiet --depth 1 --branch $md4cTag https://github.com/mity/md4c.git $clone
    if ($LASTEXITCODE) { throw 'md4c could not be fetched.' }
    try {
        $commit = git -C $clone rev-parse HEAD
        if ($commit -ne $md4cCommit) { throw "md4c $md4cTag is not the expected commit: $commit" }
        New-Item -ItemType Directory -Force "$root\md4c" | Out-Null
        Copy-Item "$clone\src\md4c.c", "$clone\src\md4c.h", "$clone\src\entity.c", "$clone\src\entity.h", "$clone\LICENSE.md" "$root\md4c"
    } finally { Remove-Item -Recurse -Force $clone }
    Write-Host 'md4c is ready.'
}

$fonts = @(
    @('JetBrainsMonoNL-Regular.ttf', 'fb3b2575d7b0657359707993288f12a7360344d39387bb26050e276d61f6bd2a', 'https://raw.githubusercontent.com/JetBrains/JetBrainsMono/v2.304/fonts/ttf/JetBrainsMonoNL-Regular.ttf'),
    @('JetBrainsMonoNL-Bold.ttf', '0198e841824025f8876e5c297f0b9b497ee8d6eb9969710a3328e1303f996ec3', 'https://raw.githubusercontent.com/JetBrains/JetBrainsMono/v2.304/fonts/ttf/JetBrainsMonoNL-Bold.ttf'),
    @('JetBrainsMonoNL-Italic.ttf', 'c7392a134293e1af1d36fbf04940dd844f632afbf97f8325d1591d3af5096cb8', 'https://raw.githubusercontent.com/JetBrains/JetBrainsMono/v2.304/fonts/ttf/JetBrainsMonoNL-Italic.ttf'),
    @('JetBrainsMonoNL-BoldItalic.ttf', '6c2716f2e85101f4109a8c16916061eb38176b3b10342834858d6221ec2fda1b', 'https://raw.githubusercontent.com/JetBrains/JetBrainsMono/v2.304/fonts/ttf/JetBrainsMonoNL-BoldItalic.ttf'),
    @('LICENSE-JetBrainsMono.txt', '30f0c136e3c88e422d0791acd97238870f9054a9729bc34cf2ff0d4ed8cac4ad', 'https://raw.githubusercontent.com/JetBrains/JetBrainsMono/v2.304/OFL.txt')
)
New-Item -ItemType Directory -Force "$root\fonts" | Out-Null
foreach ($font in $fonts) {
    $file = Join-Path "$root\fonts" $font[0]
    if (Test-Path $file) { continue }
    Invoke-WebRequest $font[2] -OutFile "$file.new" -UseBasicParsing -TimeoutSec 60
    $hash = (Get-FileHash "$file.new" -Algorithm SHA256).Hash.ToLower()
    if ($hash -ne $font[1]) { Remove-Item "$file.new"; throw "$($font[0]) is not the expected file: $hash" }
    Move-Item "$file.new" $file
}
Write-Host 'The font is ready.'
