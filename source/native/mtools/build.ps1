# Build MTools with the QNX SDP 6.5 toolchain. Run from anywhere: powershell -File C:\qnxbuild\MTools\build.ps1
# Output: out\MTools\ (the folder to copy to /var/opt/hmi/data/ID5/Plugins/MTools on the car).
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location $root
if ($root -match ' ') { throw "Build folder must have no spaces in its path: $root" }
$qcc = Join-Path $env:QNX_HOST 'usr\bin\qcc.exe'
if (-not (Test-Path $qcc)) { throw "qcc not found; QNX_HOST is '$env:QNX_HOST'" }
foreach ($lib in 'libAppFramework.A.so', 'libCoreFramework.A.so') {
    if (-not (Test-Path "frameworks\$lib")) { throw "Missing frameworks\$lib (copy it from the car)" }
}

$pkg = Join-Path $root 'out\MTools'
if (Test-Path $pkg) { Remove-Item $pkg -Recurse -Force }
New-Item -ItemType Directory $pkg | Out-Null

function Invoke-Qcc([string[]]$qccArgs) {
    for ($try = 1; $try -le 3; $try++) {
        & $qcc @qccArgs
        if ($LASTEXITCODE -eq 0) { return }
        Write-Host "qcc failed (attempt $try); retrying in case it was the licence check"
    }
    throw "qcc failed: $($qccArgs -join ' ')"
}

$c = @('-V4.4.2,gcc_ntoarmv7le', '-Wc,-std=gnu99', '-Wall', '-Wextra', '-Werror', '-O2', '-Iinclude')
Invoke-Qcc ($c + @('src/snow.c', '-lm', '-lsocket', '-o', 'out/MTools/mtools-snow-qnx'))
Invoke-Qcc ($c + @('src/picture_tool.c', '-o', 'out/MTools/mtools-picture-qnx'))
Invoke-Qcc @('-V4.4.2,gcc_ntoarmv7le_gpp', '-lang-c++', '-Wc,-std=gnu++98', '-Wall', '-Wextra', '-Werror', '-O2',
             '-fno-exceptions', '-fPIC', '-shared', '-Iinclude', 'src/mtools_plugin.cpp',
             'frameworks/libAppFramework.A.so', 'frameworks/libCoreFramework.A.so',
             '-Wl,--allow-shlib-undefined', '-Wl,-soname,libMTools.so', '-o', 'out/MTools/libMTools.so')

Copy-Item package\MTools.manifest, package\MTools.xml $pkg

# Text database: the same English texts for every language iDrive may ask for, Latin-1.
$langs = 'ar','cs','da','de','el','en-UK','en-US','es-ES','fi','fr-FR','hu','it','ja','ko','nl-NL','no','pl','pt',
         'pt-BR','ru','sk','sl','sv','tr','zh-CN','zh-TW'
$texts = [IO.File]::ReadAllText((Join-Path $root 'package\texts.txt')) -replace "`r`n", "`n"
$latin1 = [Text.Encoding]::GetEncoding(28591)
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zipPath = Join-Path $pkg 'MTools_ALL_Texts.zip'
$zip = [IO.Compression.ZipFile]::Open($zipPath, 'Create')
try {
    foreach ($l in $langs) {
        $entry = $zip.CreateEntry("$l.txt", 'Optimal')
        $s = $entry.Open(); $b = $latin1.GetBytes($texts); $s.Write($b, 0, $b.Length); $s.Close()
    }
} finally { $zip.Dispose() }

# Optional word check: one regular-expression pattern per line in ..\reference-check.txt (kept outside the
# project). Any match in a source or output file stops the build.
$checkFile = Join-Path (Split-Path $root -Parent) 'reference-check.txt'
$patterns = @()
if (Test-Path $checkFile) { $patterns = @(Get-Content $checkFile | Where-Object { $_.Trim() -and -not $_.StartsWith('#') }) }
$banned = if ($patterns.Count) { ($patterns -join '|') } else { '(?!)' }
$hits = Get-ChildItem $root -Recurse -File -Include *.c,*.h,*.cpp,*.xml,*.manifest,*.txt,*.md,*.ps1,*.cmd |
    Where-Object { $_.FullName -notmatch '\\frameworks\\' -and $_.Name -ne 'build.ps1' } |
    Select-String -Pattern $banned
$binHits = Get-ChildItem $pkg -File | Where-Object { [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($_.FullName)) -match $banned }
if ($hits -or $binHits) { $hits | ForEach-Object { Write-Host "BANNED: $_" }; $binHits | ForEach-Object { Write-Host "BANNED in binary: $_" }; throw 'Banned reference found' }

Get-ChildItem $pkg | ForEach-Object { '{0,-24} {1,8}  {2}' -f $_.Name, $_.Length, (Get-FileHash $_.FullName -Algorithm SHA256).Hash.Substring(0, 16).ToLower() }
'Build OK: ' + $pkg
