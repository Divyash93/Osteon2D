# Packs the game-engine runtimes for a release, into the given folder:
#   com.osteon2d.runtime-<version>.tgz   Unity: Package Manager > + > Add package from tarball
#   Osteon2D-Godot-<version>.zip         Godot: unzip into the project (holds addons/osteon2d); also for the AssetLib
#   Osteon2D-Web-<version>.zip           JavaScript runtime, WebGL renderer, PixiJS and Phaser plugins, player page
#   Osteon2D-C-<version>.zip             single-header C/C++ runtime with SDL and raylib renderers
# Fails if a runtime's own version does not match the editor's (src\editor\app.rc), or if a Unity file has no .meta
# file (Unity ignores such files in packages installed from git or a tarball).
param([Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if ((Get-Content "$root\src\editor\app.rc" -Raw) -notmatch 'VALUE "ProductVersion", "([^"]+)"') { throw 'No ProductVersion in app.rc' }
$version = $Matches[1]

$unity = "$root\runtimes\unity\com.osteon2d.runtime"
$godot = "$root\runtimes\godot\addons\osteon2d"
$checks = @(
    @{ File = "$unity\package.json"; Pattern = '"version":\s*"([^"]+)"' },
    @{ File = "$godot\plugin.cfg"; Pattern = 'version="([^"]+)"' },
    @{ File = "$root\runtimes\web\osteon.js"; Pattern = 'VERSION = "([^"]+)"' },
    @{ File = "$root\runtimes\c\osteon.h"; Pattern = 'OSTEON_VERSION "([^"]+)"' }
)
foreach ($c in $checks) {
    if ((Get-Content $c.File -Raw) -notmatch $c.Pattern) { throw "No version found in $($c.File)" }
    if ($Matches[1] -ne $version) { throw "$($c.File) says $($Matches[1]) but the editor is ${version}: update it" }
}

# Unity: every file and folder outside Samples~ needs its .meta.
$missing = Get-ChildItem $unity -Recurse -Force | Where-Object {
    $_.Name -notlike '*.meta' -and $_.FullName -notmatch '\\Samples~(\\|$)' -and $_.Name -notlike '.*' -and -not (Test-Path ($_.FullName + '.meta'))
}
if ($missing) { throw "Unity files without .meta: $($missing.FullName -join ', ')" }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$stage = Join-Path ([IO.Path]::GetTempPath()) ("osteon_rt_" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    # Unity tarball: the files sit under "package/", as Package Manager expects.
    Copy-Item $unity "$stage\unity\package" -Recurse
    $tgz = Join-Path $OutDir "com.osteon2d.runtime-$version.tgz"
    & "$env:SystemRoot\System32\tar.exe" -czf $tgz -C "$stage\unity" package   # Windows' own tar (another tar on PATH may not take C:\ paths)
    if ($LASTEXITCODE -ne 0) { throw 'tar failed' }

    # Godot: addons/osteon2d without the files Godot makes itself.
    New-Item -ItemType Directory -Force -Path "$stage\godot\addons" | Out-Null
    Copy-Item $godot "$stage\godot\addons\osteon2d" -Recurse
    Get-ChildItem "$stage\godot" -Recurse -Include '*.uid', '*.import' | Remove-Item -Force
    Compress-Archive -Path "$stage\godot\addons" -DestinationPath (Join-Path $OutDir "Osteon2D-Godot-$version.zip") -Force

    # Web and C: the runtime files and examples, not the tests.
    foreach ($rt in @(@{ Name = 'Web'; Dir = 'web' }, @{ Name = 'C'; Dir = 'c' })) {
        $dst = "$stage\$($rt.Dir)\osteon2d-$($rt.Dir)"
        New-Item -ItemType Directory -Force -Path $dst | Out-Null
        Get-ChildItem "$root\runtimes\$($rt.Dir)" | Where-Object { $_.Name -ne 'tests' } | Copy-Item -Destination $dst -Recurse
        # The examples load the test character from runtimes/tests/picture_rig: ship it as sample/ and point them there.
        New-Item -ItemType Directory -Force -Path "$dst\sample" | Out-Null
        Copy-Item "$root\runtimes\tests\picture_rig\rig.*" "$dst\sample"
        Get-ChildItem $dst -Recurse -Include '*.html', '*.c', '*.md' | ForEach-Object {
            $text = [IO.File]::ReadAllText($_.FullName)
            $fixed = $text.Replace('../../tests/picture_rig/', '../sample/').Replace('../tests/picture_rig/', 'sample/').Replace('runtimes/tests/picture_rig', 'sample/')
            if ($fixed -ne $text) { [IO.File]::WriteAllText($_.FullName, $fixed) }
        }
        Compress-Archive -Path $dst -DestinationPath (Join-Path $OutDir "Osteon2D-$($rt.Name)-$version.zip") -Force
    }
} finally {
    Remove-Item -Recurse -Force $stage
}
Get-ChildItem $OutDir -Filter "*$version*" | Where-Object { $_.Name -match 'osteon2d|Osteon2D-' } | ForEach-Object { '{0,-40} {1,10:N0} bytes' -f $_.Name, $_.Length }
