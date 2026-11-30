# Builds Eden Node Lab for Windows and puts an icon on the Desktop.
#
#   powershell -ExecutionPolicy Bypass -File app\build_windows.ps1
#
# Output: dist\EdenNodeLab\
#   EdenNode.exe    double-click desktop app (opens its own window, quits when you close it)
#   eden-node.exe   command line / server for scripts and AI agents (serve, race, batch, report)
#   gui\ data\ results\
# Needs g++ (MSYS2 UCRT64 works: C:\msys64\ucrt64\bin). No Python, no CMake.
param([switch]$NoShortcut, [switch]$SkipTests)
$ErrorActionPreference = "Stop"
$App = $PSScriptRoot
$Root = Split-Path $App -Parent
$Dist = Join-Path $Root "dist\EdenNodeLab"
$Obj = Join-Path $Root "build\app"

# find the compiler (and windres, which ships with it)
$gpp = (Get-Command g++ -ErrorAction SilentlyContinue).Source
if (-not $gpp) { foreach ($c in "C:\msys64\ucrt64\bin\g++.exe", "C:\msys64\mingw64\bin\g++.exe") { if (Test-Path $c) { $gpp = $c; break } } }
if (-not $gpp) { throw "g++ not found. Install MSYS2 (https://www.msys2.org) then: pacman -S mingw-w64-ucrt-x86_64-gcc" }
$bin = Split-Path $gpp -Parent
$env:PATH = "$bin;$env:PATH"
$windres = Join-Path $bin "windres.exe"
Write-Host "==> compiler: $gpp"

New-Item -ItemType Directory -Force $Obj, $Dist | Out-Null

Write-Host "==> [1/6] API data and icon"
if (-not (Test-Path (Join-Path $App "data\describe.json"))) { & (Join-Path $App "tools\extract_page_data.ps1") }
if (-not (Test-Path (Join-Path $App "assets\eden_node.ico"))) { & (Join-Path $App "tools\make_icon.ps1") }

Write-Host "==> [2/6] engine (compiled once per change)"
$sources = "json", "tasks", "standard", "eden_core", "eden_grow", "eden_memory", "eden_chem", "eden_dna", "eden_myelin", "race", "capi"
$objs = @()
$jobs = @()
foreach ($s in $sources) {
    $src = Join-Path $Root "core\$s.cpp"
    $o = Join-Path $Obj "$s.o"
    $objs += $o
    $stale = -not (Test-Path $o) -or (Get-Item $src).LastWriteTime -gt (Get-Item $o).LastWriteTime
    foreach ($h in Get-ChildItem (Join-Path $Root "core") -Filter *.h*) { if ((Test-Path $o) -and $h.LastWriteTime -gt (Get-Item $o).LastWriteTime) { $stale = $true } }
    if ($stale) {
        $jobs += Start-Process -FilePath $gpp -NoNewWindow -PassThru -RedirectStandardError "$o.err" -ArgumentList @(
            "-std=c++17", "-O2", "-DNB_BUILD", "-I`"$Root\core`"", "-c", "`"$src`"", "-o", "`"$o`"")
    }
}
foreach ($j in $jobs) { $j.WaitForExit() }
foreach ($o in $objs) {
    if (-not (Test-Path $o)) { Get-Content "$o.err" -ErrorAction SilentlyContinue; throw "engine compile failed: $o" }
}

Write-Host "==> [3/6] icon resource"
$res = Join-Path $Obj "app_res.o"
Push-Location (Join-Path $App "src")
& $windres -O coff -i app.rc -o $res
Pop-Location
if ($LASTEXITCODE -ne 0) { throw "windres failed" }

Write-Host "==> [4/6] EdenNode.exe (desktop app) and eden-node.exe (command line)"
$main = Join-Path $App "src\eden_node_app.cpp"
$common = @("-std=c++17", "-O2", "-DNB_BUILD", "-I$Root\core", $main) + $objs + @($res, "-static", "-static-libgcc", "-static-libstdc++",
           "-lws2_32", "-lshell32", "-luser32")
& $gpp @common "-DEDEN_GUI_APP" "-mwindows" "-municode" "-o" (Join-Path $Dist "EdenNode.exe")
if ($LASTEXITCODE -ne 0) { throw "EdenNode.exe build failed" }
& $gpp @common "-o" (Join-Path $Dist "eden-node.exe")
if ($LASTEXITCODE -ne 0) { throw "eden-node.exe build failed" }

Write-Host "==> [5/6] package GUI, data and results"
Copy-Item -Recurse -Force (Join-Path $Root "python\nodebud\gui") (Join-Path $Dist "gui")
New-Item -ItemType Directory -Force (Join-Path $Dist "data"), (Join-Path $Dist "results\live") | Out-Null
Copy-Item -Force (Join-Path $App "data\*") (Join-Path $Dist "data")
Copy-Item -Force (Join-Path $App "assets\eden_node.ico") (Join-Path $Dist "data\eden_node.ico")
foreach ($f in "validation.json", "REPORT.md") { $p = Join-Path $Root "results\$f"; if (Test-Path $p) { Copy-Item -Force $p (Join-Path $Dist "results\$f") } }
Copy-Item -Force (Join-Path $App "README.md") (Join-Path $Dist "README.md")
Copy-Item -Force (Join-Path $App "AGENTS.md") (Join-Path $Dist "AGENTS.md")

if (-not $SkipTests) {
    Write-Host "==> [6/6] smoke test (one quick race through the real engine)"
    $out = & (Join-Path $Dist "eden-node.exe") race --task recite --cap 50 --lessons 3000 2>&1
    if ($LASTEXITCODE -ne 0) { $out; throw "smoke test failed" }
    $json = $out | ConvertFrom-Json
    Write-Host "    verdict: $($json.verdict)"
} else { Write-Host "==> [6/6] tests skipped" }

if (-not $NoShortcut) {
    $desktop = [Environment]::GetFolderPath("Desktop")
    $lnk = Join-Path $desktop "Eden Node Lab.lnk"
    $sh = New-Object -ComObject WScript.Shell
    $sc = $sh.CreateShortcut($lnk)
    $sc.TargetPath = Join-Path $Dist "EdenNode.exe"
    $sc.WorkingDirectory = $Dist
    $sc.IconLocation = (Join-Path $Dist "EdenNode.exe") + ",0"
    $sc.Description = "Eden Node Lab - self-growing neural network lab"
    $sc.Save()
    Write-Host "==> Desktop icon: $lnk"
}
Write-Host "`nDone. Double-click 'Eden Node Lab' on your Desktop, or run: $Dist\EdenNode.exe"
