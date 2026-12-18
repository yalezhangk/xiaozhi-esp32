$ErrorActionPreference = 'Stop'
$rmaRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $rmaRoot
try {
    . ./tools/rma_demo/enter_build_env.ps1
    $rmaHost = Join-Path $rmaRoot '.tmp/rma_ui_render'
    New-Item -ItemType Directory -Path $rmaHost -Force | Out-Null
    $rmaZig = (Resolve-Path '.tmp/pix_cpp_tools/ziglang/zig.exe').Path
    # 32-bit is required by the firmware CBin font data; no font substitution.
    Set-Content (Join-Path $rmaHost 'cc.cmd') ('@"' + $rmaZig + '" cc -target x86-windows-gnu %*') -Encoding ascii
    Set-Content (Join-Path $rmaHost 'cxx.cmd') ('@"' + $rmaZig + '" c++ -target x86-windows-gnu %*') -Encoding ascii
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $rmaRoot '.tmp/zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $rmaRoot '.tmp/zig-local'
    & cmake -S tests/rma_demo/ui_render -B "$rmaHost/build" -G Ninja `
        "-DCMAKE_C_COMPILER=$rmaHost/cc.cmd" "-DCMAKE_CXX_COMPILER=$rmaHost/cxx.cmd" `
        -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'LVGL host configure failed' }
    & cmake --build "$rmaHost/build" --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'LVGL host build failed' }
} finally {
    Pop-Location
}
