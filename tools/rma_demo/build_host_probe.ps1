param(
    [string]$ZigPath = '.tmp/rma_cpp_tools/ziglang/zig.exe'
)
$ErrorActionPreference = 'Stop'
$rmaRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $rmaRoot
try {
    . ./tools/rma_demo/enter_build_env.ps1
    if (-not (Test-Path -LiteralPath $ZigPath)) {
        throw 'Provide an existing native Zig compiler with -ZigPath. The ESP cross compiler cannot execute Windows tests.'
    }
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $rmaRoot '.tmp/zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $rmaRoot '.tmp/zig-local'
    & $ZigPath cc -O1 -c managed_components/espressif__cjson/cJSON/cJSON.c -o .tmp/rma_cjson.obj
    if ($LASTEXITCODE -ne 0) { throw 'cJSON host compilation failed' }
    $rmaArguments = @(
        'c++', '-std=c++23', '-O1', '-g', '-fno-exceptions', '-fno-rtti',
        '-Wall', '-Wextra', '-Werror',
        '-I', 'main', '-I', 'main/boards/alientek/atk-dnesp32s3',
        '-I', 'managed_components/espressif__cjson/cJSON',
        'tests/rma_demo/data_probe.cc',
        'main/boards/alientek/atk-dnesp32s3/rma_storage.cc',
        'main/boards/alientek/atk-dnesp32s3/rma_data.cc',
        'main/boards/alientek/atk-dnesp32s3/rma_language.cc',
        'main/boards/alientek/atk-dnesp32s3/rma_ui_model.cc',
        '.tmp/rma_cjson.obj', '-lbcrypt', '-o', '.tmp/rma_data_probe.exe'
    )
    & $ZigPath @rmaArguments
    if ($LASTEXITCODE -ne 0) { throw 'RMA native host compilation failed' }
    Write-Output 'PASS: built native probe from firmware storage/data/language sources'
} finally {
    Pop-Location
}
