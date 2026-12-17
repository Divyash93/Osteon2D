# Builds Osteon (Release), runs the tests, and produces:
#   dist\Osteon\                       portable folder (Osteon.exe + README)
#   dist\Osteon-<version>-win64.zip    portable zip
#   dist\OsteonSetup.exe               per-user setup wizard (installer\setup.cpp, branded)
#   dist\com.osteon2d.runtime-<v>.tgz, Osteon2D-Godot/Web/C-<v>.zip   the runtimes (tools\package_runtimes.ps1)
#   dist\SHA256SUMS.txt                checksums of every file above, published with each release
#
# The version comes from src\editor\app.rc (ProductVersion); src\editor\Update.h must say the same (a test checks it).
#
# Code signing (optional). Unsigned programs make Windows SmartScreen warn people who download them. To sign, set one of:
#   OSTEON_SIGN_PFX + OSTEON_SIGN_PASSWORD   a code-signing certificate file (.pfx) and its password, used with signtool
#   OSTEON_SIGN_COMMAND                      any signing command with {file} where the file goes, e.g. Azure Trusted
#                                            Signing: 'signtool sign /v /fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 /dlib <dll> /dmdf <json> {file}'
# Osteon.exe is signed before it is packed into the setup, then the setup itself is signed.
param([switch]$RequireSigning)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

$version = '0.2.1'
if ((Get-Content "$root\src\editor\app.rc" -Raw) -match 'VALUE "ProductVersion", "([^"]+)"') { $version = $Matches[1] }
Write-Host "Packaging Osteon $version"

& "$root\build.bat" test
if ($LASTEXITCODE -ne 0) { throw 'Build or tests failed' }

function Find-SignTool {
    $cmd = Get-Command signtool.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
    $found = Get-ChildItem $kits -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue | Where-Object { $_.FullName -match '\\x64\\' } |
        Sort-Object FullName -Descending | Select-Object -First 1
    if ($found) { return $found.FullName }
    return $null
}

$signing = $env:OSTEON_SIGN_COMMAND -or $env:OSTEON_SIGN_PFX
if ($RequireSigning -and -not $signing) { throw 'Signing was required (-RequireSigning) but no certificate is configured' }
function Sign-File([string]$file) {
    if ($env:OSTEON_SIGN_COMMAND) {
        $line = $env:OSTEON_SIGN_COMMAND.Replace('{file}', "`"$file`"")
        cmd /c $line
        if ($LASTEXITCODE -ne 0) { throw "Signing $file failed" }
    } elseif ($env:OSTEON_SIGN_PFX) {
        $tool = Find-SignTool
        if (-not $tool) { throw 'signtool.exe not found (install the Windows SDK)' }
        & $tool sign /fd SHA256 /f $env:OSTEON_SIGN_PFX /p $env:OSTEON_SIGN_PASSWORD /tr http://timestamp.digicert.com /td SHA256 /d Osteon $file
        if ($LASTEXITCODE -ne 0) { throw "Signing $file failed" }
    } else {
        return
    }
    Write-Host "Signed $file"
}

$dist = Join-Path $root 'dist'
$app = Join-Path $dist 'Osteon'
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $dist
New-Item -ItemType Directory -Force -Path $app | Out-Null
Sign-File "$root\build\Osteon.exe"   # before it is copied and packed into the setup
Copy-Item "$root\build\Osteon.exe" $app
Copy-Item "$root\README.md" $app
Copy-Item "$root\LICENSE" (Join-Path $app 'LICENSE.txt')   # the license must accompany every copy
Copy-Item "$root\installer\install.ps1", "$root\installer\uninstall.ps1" $app
$zip = Join-Path $dist "Osteon-$version-win64.zip"
Compress-Archive -Path "$app\*" -DestinationPath $zip -Force

# The branded setup wizard (installer\setup.cpp): the program, README and banner are embedded in it.
cmd /c "`"$root\installer\build_setup.bat`" $version `"$dist`""
if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$dist\OsteonSetup.exe")) { throw 'Building the setup program failed' }
Sign-File "$dist\OsteonSetup.exe"
if (-not $signing) { Write-Warning 'Not signed: Windows SmartScreen will warn people who download these files (see the top of package.ps1)' }

# The game-engine runtimes (Unity, Godot, web, C) as their own downloads.
& "$root\tools\package_runtimes.ps1" -OutDir $dist

# Checksums: people (and the release page) can check a download is the file that was built.
$runtimes = Get-ChildItem $dist -File | Where-Object { $_.Name -like 'com.osteon2d.runtime-*.tgz' -or $_.Name -like 'Osteon2D-*.zip' } | ForEach-Object { $_.FullName }
$sums = foreach ($f in @($zip, "$dist\OsteonSetup.exe") + $runtimes) {
    '{0}  {1}' -f (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(), (Split-Path $f -Leaf)
}
Set-Content -Path (Join-Path $dist 'SHA256SUMS.txt') -Value $sums -Encoding ascii
Get-ChildItem $dist
