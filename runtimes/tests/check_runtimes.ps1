# Checks that the Unity (C#), Godot (GDScript), web (JavaScript) and C runtimes show what the Osteon editor shows.
#
#   powershell -ExecutionPolicy Bypass -File runtimes\tests\check_runtimes.ps1 [-Godot <Godot_console.exe>] [-Browser <msedge/chrome.exe>] [-NoPictures] [-WebEngines web,pixi,phaser]
#                                                                         [-SdlDir <SDL3-x.y.z>] [-RaylibDir <raylib-x.y_win64_msvc16>]
#
# 1. Pose check: the C++ engine (build\osteon_golden.exe) writes reference poses for several rigs and moments
#    (bone matrices, draw order, slot colours, every mesh/region vertex). The C#, GDScript and JavaScript cores must
#    reproduce them to within 0.002 units. The motion rig then plays 50 scripts over time (crossfades, layers, masks,
#    blends, state machines, physics) and compares every sampled pose, event and state. The showcase character then
#    falls, gets hit, is grabbed and gets up in 15 ragdoll scripts, compared the same way.
# 2. Picture check: the editor renders frames of the test character (Osteon.exe --render); Godot (needs a window,
#    picture_test.gd) and the web runtime in headless Edge/Chrome (web/tests/picture_test.html) draw the same frames,
#    and the pictures must match. -WebEngines picks what draws the web pictures: web (osteon-webgl.js), pixi (PixiJS 8)
#    and phaser (Phaser 3); the default is all three. pixi and phaser load the libraries from the jsDelivr CDN.
#    The C runtime's SDL3 and raylib renderers draw them too, when their Windows development packages (SDL3-devel-*-VC.zip,
#    raylib-*_win64_msvc16.zip) are unpacked: -SdlDir / -RaylibDir, the OSTEON_SDL / OSTEON_RAYLIB environment
#    variables, or build\deps\SDL3-* and build\deps\raylib-*. The C programs are compiled with Visual Studio's cl.
# Build first with "build.bat". Godot is found from -Godot, then the OSTEON_GODOT environment variable.
# Exit code 0 when everything matches.
param([string]$Godot = $env:OSTEON_GODOT, [string]$Browser = $env:OSTEON_BROWSER, [switch]$NoPictures, [string[]]$WebEngines = @('web', 'pixi', 'phaser'),
      [string]$SdlDir = $env:OSTEON_SDL, [string]$RaylibDir = $env:OSTEON_RAYLIB)
$ErrorActionPreference = 'Stop'
$WebEngines = @($WebEngines | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })  # -File passes "a,b" as one string
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$build = Join-Path $root 'build'
$out = Join-Path $build 'rt'
New-Item -ItemType Directory -Force $out | Out-Null
$golden = Join-Path $build 'osteon_golden.exe'
if (-not (Test-Path $golden)) { throw "build\osteon_golden.exe not found: run build.bat first" }

$rigs = @(
    @{ name = 'character_rig'; file = 'samples\character_rig.osteon'
       scenarios = 'apply:animation:0', 'apply:animation:0.25', 'apply:animation:0.4', 'apply:animation:0.9', 'apply:animation:1.7' },
    @{ name = 'rich'; file = 'samples\spine_check\rich.json'
       scenarios = 'apply:idle:0', 'apply:idle:0.3', 'apply:idle:0.75', 'apply:idle:1.2', 'state:idle:idle:0.4:0.6' },
    @{ name = 'picture_rig'; file = 'runtimes\tests\picture_rig\rig.json'
       scenarios = 'apply:test:0', 'apply:test:0.3', 'apply:test:0.55', 'apply:test:0.65', 'apply:test:0.9', 'apply:wave:0.2',
                   'state:test:wave:0.3:0.1', 'state:wave:test:0.5:0.25' }
)
# Frames of the test character for the picture check: animation, time.
$frames = @(@('-', '0'), @('test', '0.3'), @('test', '0.55'), @('test', '0.65'), @('test', '0.9'), @('wave', '0.4'))

$failed = @()
function Step([string]$what, [scriptblock]$run) {
    Write-Host "== $what"
    & $run
    if ($LASTEXITCODE -ne 0) { $script:failed += $what; Write-Host "   FAILED" -ForegroundColor Red }
}

# 1. Reference poses from the C++ engine.
foreach ($r in $rigs) {
    $dst = Join-Path $out "golden_$($r.name).json"
    & $golden (Join-Path $root $r.file) @($r.scenarios) | Set-Content -Encoding ascii $dst
    if ($LASTEXITCODE -ne 0) { throw "osteon_golden failed for $($r.file)" }
    $r.golden = $dst
}
# The motion rig: scripted play (crossfades, layers, masks, blends, state machines, physics), sampled over time.
$motionRig = Join-Path $root 'runtimes\tests\motion_rig\rig.json'
$motionGolden = Join-Path $out 'golden_motion.json'
& $golden $motionRig "script:$(Join-Path $root 'runtimes\tests\motion_rig\scripts.json')" | Set-Content -Encoding ascii $motionGolden
if ($LASTEXITCODE -ne 0) { throw "osteon_golden failed for the motion rig" }
# The ragdoll: the showcase character falls, is hit, grabbed and gets up.
$ragdollRig = Join-Path $root 'samples\showcase\showcase.json'
$ragdollGolden = Join-Path $out 'golden_ragdoll.json'
& $golden $ragdollRig "script:$(Join-Path $root 'runtimes\tests\motion_rig\ragdoll_scripts.json')" | Set-Content -Encoding ascii $ragdollGolden
if ($LASTEXITCODE -ne 0) { throw "osteon_golden failed for the ragdoll" }
$summary = { process { if ($_ -match 'checks,|MISMATCH|FAIL|warning|ERROR') { "   $_" } } }

# 2. C# core (the Unity runtime without Unity), compiled with the Roslyn compiler that ships with Visual Studio.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$csc = $null
if (Test-Path $vswhere) { $csc = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\Roslyn\csc.exe' | Select-Object -First 1 }
if (-not $csc) { Write-Host "== C# runtime: csc.exe not found (Visual Studio), skipped" -ForegroundColor Yellow; $failed += 'C# compiler missing' }
else {
    $exe = Join-Path $out 'CoreTest.exe'
    $src = @((Join-Path $PSScriptRoot 'CoreTest.cs')) + (Get-ChildItem (Join-Path $root 'runtimes\unity\com.osteon2d.runtime\Runtime\Core') -Filter *.cs).FullName
    & $csc -nologo "-out:$exe" @src
    if ($LASTEXITCODE -ne 0) { throw "C# runtime does not compile" }
    foreach ($r in $rigs) { Step "C# runtime: $($r.name)" { & $exe (Join-Path $root $r.file) $r.golden | Select-Object -Last 1 } }
    $exe = Join-Path $out 'MotionTest.exe'
    $src[0] = Join-Path $PSScriptRoot 'MotionTest.cs'
    & $csc -nologo "-out:$exe" @src
    if ($LASTEXITCODE -ne 0) { throw "MotionTest.cs does not compile" }
    Step "C# runtime: motion" { & $exe $motionRig $motionGolden | & $summary }
    Step "C# runtime: ragdoll" { & $exe $ragdollRig $ragdollGolden | & $summary }
}

# 3. JavaScript core (the web runtime), run with Node.
$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) { Write-Host "== Web runtime: node not found, skipped" -ForegroundColor Yellow }
else {
    $test = Join-Path $root 'runtimes\web\tests\test_core.mjs'
    foreach ($r in $rigs) { Step "Web runtime: $($r.name)" { & $node.Source $test (Join-Path $root $r.file) $r.golden | Select-String 'checks,|MISMATCH|warning' | Select-Object -Last 6 | ForEach-Object { "   $_" } } }
    Step "Web runtime: motion" { & $node.Source (Join-Path $root 'runtimes\web\tests\test_motion.mjs') $motionRig $motionGolden | & $summary }
    Step "Web runtime: ragdoll" { & $node.Source (Join-Path $root 'runtimes\web\tests\test_motion.mjs') $ragdollRig $ragdollGolden | & $summary }
}

# 3b. C core (runtimes/c/osteon.h), compiled as C with Visual Studio's cl.
$vcvars = $null
if (Test-Path $vswhere) { $vsdir = & $vswhere -latest -property installationPath; if ($vsdir) { $vcvars = Join-Path $vsdir 'VC\Auxiliary\Build\vcvars64.bat' } }
if (-not $vcvars -or -not (Test-Path $vcvars)) {
    $vcvars = @('Community', 'Professional', 'Enterprise', 'BuildTools') | ForEach-Object { "$env:ProgramFiles\Microsoft Visual Studio\2022\$_\VC\Auxiliary\Build\vcvars64.bat" } |
              Where-Object { Test-Path $_ } | Select-Object -First 1
}
# Runs cl in $out with the Visual Studio environment; returns $true when it compiled.
function Invoke-Cl([string]$arguments) {
    $ErrorActionPreference = 'Continue'  # vcvars may print to stderr
    $bat = Join-Path $out 'cl_build.bat'
    Set-Content -Encoding ascii $bat "@call `"$vcvars`" >nul`r`ncd /d `"$out`"`r`ncl /nologo /W4 /O2 /TC $arguments"
    $log = & cmd /c "`"$bat`"" 2>&1
    if ($LASTEXITCODE -ne 0) { $log | Select-Object -Last 15 | ForEach-Object { "   $_" } | Write-Host; return $false }
    return $true
}
$cdir = Join-Path $root 'runtimes\c'
if (-not $vcvars) { Write-Host "== C runtime: Visual Studio C++ tools not found, skipped" -ForegroundColor Yellow; $failed += 'C compiler missing' }
elseif (-not (Invoke-Cl "/Fe:c_test_core.exe `"$cdir\tests\test_core.c`"")) { $failed += 'C runtime does not compile' }
elseif (-not (Invoke-Cl "/D_CRT_SECURE_NO_WARNINGS /Fe:c_test_motion.exe `"$cdir\tests\test_motion.c`"")) { $failed += 'C motion test does not compile' }
else {
    Step "C runtime: motion" { & (Join-Path $out 'c_test_motion.exe') $motionRig $motionGolden | & $summary }
    Step "C runtime: ragdoll" { & (Join-Path $out 'c_test_motion.exe') $ragdollRig $ragdollGolden | & $summary }
    foreach ($r in $rigs) { Step "C runtime: $($r.name)" { & (Join-Path $out 'c_test_core.exe') (Join-Path $root $r.file) $r.golden | Select-String 'checks,|MISMATCH|warning|ERROR' | Select-Object -Last 6 | ForEach-Object { "   $_" } } }
}

# 4. GDScript core.
$proj = Join-Path $root 'runtimes\godot'
$haveGodot = $Godot -and (Test-Path $Godot)
if (-not $haveGodot) {
    Write-Host "== Godot runtime: no Godot given (-Godot or OSTEON_GODOT), skipped" -ForegroundColor Yellow
} else {
    & $Godot --headless --path $proj --import 2>&1 | Out-Null
    foreach ($r in $rigs) {
        Step "Godot runtime: $($r.name)" { & $Godot --headless --path $proj --script res://tests/test_core.gd -- (Join-Path $root $r.file) $r.golden 2>&1 | Select-String 'checks,|MISMATCH|ERROR' | Select-Object -Last 6 | ForEach-Object { "   $_" } }
    }
    Step "Godot runtime: motion" { & $Godot --headless --path $proj --script res://tests/test_motion.gd -- $motionRig $motionGolden 2>&1 | & $summary }
    Step "Godot runtime: ragdoll" { & $Godot --headless --path $proj --script res://tests/test_motion.gd -- $ragdollRig $ragdollGolden 2>&1 | & $summary }
}

# 5. Pictures: the editor renders frames of the test character (Osteon.exe --render); Godot (needs a window) and the
#    web runtime in headless Edge or Chrome draw the same frames, and the pictures must match.
if (-not $Browser) {
    $Browser = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe", "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
                 "$env:ProgramFiles\Google\Chrome\Application\chrome.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $NoPictures) {
    $editor = Join-Path $build 'Osteon.exe'
    $rig = Join-Path $root 'runtimes\tests\picture_rig\rig.json'
    $atlas = Join-Path $root 'runtimes\tests\picture_rig\rig.atlas'
    $pics = Join-Path $out 'pictures'
    New-Item -ItemType Directory -Force $pics | Out-Null
    if (-not $Browser) { Write-Host "== Web pictures: no Edge or Chrome found (-Browser), skipped" -ForegroundColor Yellow }
    $fileUrl = { param($path) [Uri]::EscapeDataString(([Uri]$path).AbsoluteUri) }
    $page = ([Uri](Join-Path $root 'runtimes\web\tests\picture_test.html')).AbsoluteUri
    foreach ($f in $frames) {
        $tag = "$($f[0])_$($f[1])" -replace '[^A-Za-z0-9_]', '_'
        $png = Join-Path $pics "editor_$tag.png"
        $p = Start-Process $editor -ArgumentList '--render', "`"$rig`"", $f[0], $f[1], "`"$png`"", '400', '400' -Wait -PassThru
        if ($p.ExitCode -ne 0) { Write-Host "== Editor render $tag FAILED: $(Get-Content "$png.log" -ErrorAction SilentlyContinue)" -ForegroundColor Red; $failed += "editor render $tag"; continue }
        if ($haveGodot) {
            Step "Godot picture $($f[0]) at $($f[1])s" { & $Godot --path $proj --script res://tests/picture_test.gd -- $rig $atlas $f[0] $f[1] $png (Join-Path $pics $tag) 400 400 2>&1 | Select-String 'PICTURE|ERROR' | ForEach-Object { "   $_" } }
        }
        if ($Browser) { foreach ($engine in $WebEngines) {
            Step "Web picture ($engine) $($f[0]) at $($f[1])s" {
                $url = "$page`?rig=$(& $fileUrl $rig)&atlas=$(& $fileUrl $atlas)&anim=$($f[0])&t=$($f[1])&editor=$(& $fileUrl $png)&engine=$engine"
                $dom = Join-Path $pics "$($engine)_$tag.html"
                $bp = Start-Process $Browser -ArgumentList '--headless=new', "--user-data-dir=`"$(Join-Path $out 'browser_profile')`"", '--allow-file-access-from-files',
                      '--virtual-time-budget=20000', '--dump-dom', "`"$url`"" -Wait -PassThru -NoNewWindow -RedirectStandardOutput $dom -RedirectStandardError "$dom.log"
                $title = Select-String -Path $dom -Pattern '<title>([^<]*)' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Select-Object -First 1
                if (-not $title) { $title = "PICTURE FAIL no result (browser exit $($bp.ExitCode))" }
                Write-Host "   $title"
                $global:LASTEXITCODE = if ($title.StartsWith('PICTURE ok')) { 0 } else { 1 }
            }
        } }
    }
    # The C runtime's renderers (SDL3 through SDL_RenderGeometry, raylib through rlgl), when their packages are there.
    $deps = Join-Path $build 'deps'
    if (-not $SdlDir) { $SdlDir = Get-ChildItem $deps -Directory -Filter 'SDL3-*' -ErrorAction SilentlyContinue | Select-Object -Last 1 -ExpandProperty FullName }
    if (-not $RaylibDir) { $RaylibDir = Get-ChildItem $deps -Directory -Filter 'raylib-*' -ErrorAction SilentlyContinue | Select-Object -Last 1 -ExpandProperty FullName }
    $cRenderers = @()
    if (-not $vcvars) { }
    elseif (-not $SdlDir -or -not (Test-Path $SdlDir)) { Write-Host "== SDL pictures: no SDL3 package (-SdlDir, OSTEON_SDL or build\deps\SDL3-*), skipped" -ForegroundColor Yellow }
    elseif (Invoke-Cl "/I`"$SdlDir\include`" /Fe:picture_sdl.exe `"$cdir\tests\picture_sdl.c`" /link /LIBPATH:`"$SdlDir\lib\x64`" SDL3.lib") {
        Copy-Item (Join-Path $SdlDir 'lib\x64\SDL3.dll') $out -Force
        $cRenderers += , @('sdl', 'SDL', (Join-Path $out 'picture_sdl.exe'))
    } else { $failed += 'SDL renderer does not compile' }
    if (-not $vcvars) { }
    elseif (-not $RaylibDir -or -not (Test-Path $RaylibDir)) { Write-Host "== raylib pictures: no raylib package (-RaylibDir, OSTEON_RAYLIB or build\deps\raylib-*), skipped" -ForegroundColor Yellow }
    elseif (Invoke-Cl "/I`"$RaylibDir\include`" /Fe:picture_raylib.exe `"$cdir\tests\picture_raylib.c`" /link /LIBPATH:`"$RaylibDir\lib`" raylibdll.lib") {
        Copy-Item (Join-Path $RaylibDir 'lib\raylib.dll') $out -Force
        $cRenderers += , @('raylib', 'raylib', (Join-Path $out 'picture_raylib.exe'))
    } else { $failed += 'raylib renderer does not compile' }
    foreach ($c in $cRenderers) {
        foreach ($f in $frames) {
            $tag = "$($f[0])_$($f[1])" -replace '[^A-Za-z0-9_]', '_'
            $png = Join-Path $pics "editor_$tag.png"
            if (-not (Test-Path $png)) { continue }
            Step "C picture ($($c[1])) $($f[0]) at $($f[1])s" { & $c[2] $rig $atlas $f[0] $f[1] $png (Join-Path $pics "$($c[0])_$tag.png") 400 400 | ForEach-Object { "   $_" } }
        }
    }
    Write-Host "   pictures and difference images: $pics"
}

Write-Host ''
if ($failed.Count) { Write-Host "FAILED: $($failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host 'All runtime checks passed.' -ForegroundColor Green
exit 0
