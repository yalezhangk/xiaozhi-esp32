# Dot-source from the repository root. Uses only the existing local SDK and tools.
$pixRepo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$env:IDF_PATH = 'C:/esp/v6.1/esp-idf'
$env:IDF_TOOLS_PATH = 'C:/Espressif/tools'
$env:IDF_PYTHON_ENV_PATH = Join-Path $pixRepo '.venv'
$env:ESP_IDF_VERSION = '6.1'
$env:PYTHONUTF8 = '1'
$env:TEMP = Join-Path $pixRepo '.tmp'
$env:TMP = $env:TEMP
$env:TMPDIR = $env:TEMP
$env:PATH = (Join-Path $pixRepo '.venv/Scripts') + ';' +
    'C:/Espressif/tools/cmake/4.0.3/bin;' +
    'C:/Espressif/tools/ninja/1.12.1;' +
    'C:/Espressif/tools/xtensa-esp-elf/esp-15.2.0_20251204/xtensa-esp-elf/bin;' +
    'C:/Espressif/tools/esp-clang/esp-21.1.3_20260408/esp-clang/bin;' + $env:PATH
# Process-local SDK ownership exception; no global Git configuration changes.
$pixGitConfigIndex = if ($env:GIT_CONFIG_COUNT) { [int]$env:GIT_CONFIG_COUNT } else { 0 }
[Environment]::SetEnvironmentVariable("GIT_CONFIG_KEY_$pixGitConfigIndex", 'safe.directory', 'Process')
[Environment]::SetEnvironmentVariable("GIT_CONFIG_VALUE_$pixGitConfigIndex", $env:IDF_PATH, 'Process')
$env:GIT_CONFIG_COUNT = [string]($pixGitConfigIndex + 1)
New-Item -ItemType Directory -Force $env:TEMP | Out-Null
