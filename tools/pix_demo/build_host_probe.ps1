param(
    [string]$ZigPath = '.tmp/pix_cpp_tools/ziglang/zig.exe'
)
$ErrorActionPreference = 'Stop'
$pixRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $pixRoot
try {
    . ./tools/pix_demo/enter_build_env.ps1
    if (-not (Test-Path -LiteralPath $ZigPath)) {
        throw 'Provide an existing native Zig compiler with -ZigPath. The ESP cross compiler cannot execute Windows tests.'
    }
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $pixRoot '.tmp/zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $pixRoot '.tmp/zig-local'
    & $ZigPath cc -O1 -c managed_components/espressif__cjson/cJSON/cJSON.c -o .tmp/pix_cjson.obj
    if ($LASTEXITCODE -ne 0) { throw 'cJSON host compilation failed' }
    $pixArguments = @(
        'c++', '-std=c++23', '-O1', '-g', '-fno-exceptions', '-fno-rtti',
        '-Wall', '-Wextra', '-Werror',
        '-I', 'main', '-I', 'main/boards/alientek/atk-dnesp32s3',
        '-I', 'managed_components/espressif__cjson/cJSON',
        'tests/pix_demo/data_probe.cc',
        'main/boards/alientek/atk-dnesp32s3/pix_storage.cc',
        'main/boards/alientek/atk-dnesp32s3/pix_data.cc',
        'main/boards/alientek/atk-dnesp32s3/pix_language.cc',
        'main/boards/alientek/atk-dnesp32s3/pix_ui_model.cc',
        '.tmp/pix_cjson.obj', '-lbcrypt', '-o', '.tmp/pix_data_probe.exe'
    )
    & $ZigPath @pixArguments
    if ($LASTEXITCODE -ne 0) { throw 'PIX native host compilation failed' }
    Write-Output 'PASS: built native probe from firmware storage/data/language sources'
} finally {
    Pop-Location
}
