$ErrorActionPreference = 'Stop'
$pixRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $pixRoot
try {
    . ./tools/pix_demo/enter_build_env.ps1
    $pixHost = Join-Path $pixRoot '.tmp/pix_ui_render'
    New-Item -ItemType Directory -Path $pixHost -Force | Out-Null
    $pixZig = (Resolve-Path '.tmp/pix_cpp_tools/ziglang/zig.exe').Path
    # 32-bit is required by the firmware CBin font data; no font substitution.
    Set-Content (Join-Path $pixHost 'cc.cmd') ('@"' + $pixZig + '" cc -target x86-windows-gnu %*') -Encoding ascii
    Set-Content (Join-Path $pixHost 'cxx.cmd') ('@"' + $pixZig + '" c++ -target x86-windows-gnu %*') -Encoding ascii
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $pixRoot '.tmp/zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $pixRoot '.tmp/zig-local'
    & cmake -S tests/pix_demo/ui_render -B "$pixHost/build" -G Ninja `
        "-DCMAKE_C_COMPILER=$pixHost/cc.cmd" "-DCMAKE_CXX_COMPILER=$pixHost/cxx.cmd" `
        -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'LVGL host configure failed' }
    & cmake --build "$pixHost/build" --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'LVGL host build failed' }
} finally {
    Pop-Location
}
