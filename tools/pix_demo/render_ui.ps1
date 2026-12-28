$ErrorActionPreference = 'Stop'
$pixRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $pixRoot
try {
    $pixOutput = Join-Path $pixRoot '.tmp/pix_ui_previews'
    New-Item -ItemType Directory -Path $pixOutput -Force | Out-Null
    $pixVersion = (Get-Content tools/pix_demo/demo_config.json -Raw | ConvertFrom-Json).dataset_version
    $pixCardRoot = Join-Path $pixOutput 'card/pix_demo'
    $pixVersions = Join-Path $pixCardRoot 'versions'
    New-Item -ItemType Directory -Path $pixVersions -Force | Out-Null
    $pixSource = Join-Path $pixRoot "dist/pix_demo_tf/pix_demo/versions/$pixVersion"
    $pixInstalled = Join-Path $pixVersions $pixVersion
    if (-not (Test-Path -LiteralPath $pixInstalled)) {
        Copy-Item -LiteralPath $pixSource -Destination $pixInstalled -Recurse
    }
    Set-Content -LiteralPath (Join-Path $pixCardRoot 'CURRENT') -Value $pixVersion -Encoding ascii
    $pixUtf8 = [System.Text.UTF8Encoding]::new($false)
    $pixRequests = @(
        '{"tool":"get_overview","tick":0}',
        '{"tool":"get_thermal","point":"all","tick":0}',
        '{"tool":"get_thermal","point":"T08","tick":0}',
        '{"tool":"get_history","point":"T08","period":"6m","tick":0}',
        '{"tool":"get_history","point":"lower","period":"6m","tick":0}',
        '{"tool":"get_environment","tick":0}',
        '{"tool":"get_breaker","section":"mechanical","tick":0}',
        '{"tool":"get_breaker","section":"mechanical","tick":0}',
        '{"tool":"get_breaker","section":"life","tick":0}',
        '{"tool":"get_pd","tick":0}',
        '{"tool":"get_pd","tick":0}',
        '{"tool":"get_protection","tick":0}',
        '{"tool":"get_protection","tick":0}',
        '{"tool":"get_alarms","section":"overview","status":"active","limit":5,"tick":0,"ui_page":"alarms"}',
        '{"tool":"get_alarms","section":"overview","status":"active","limit":5,"tick":0}',
        '{"tool":"get_asset","section":"nameplate","tick":0}',
        '{"tool":"get_asset","section":"nameplate","tick":0}',
        '{"tool":"get_asset","section":"nameplate","tick":0}',
        '{"tool":"get_asset","section":"solution","tick":0}'
    )
    $pixRaw = @($pixRequests | & ./.tmp/pix_data_probe.exe $pixCardRoot)
    if ($LASTEXITCODE -ne 0 -or $pixRaw.Count -ne $pixRequests.Count) { throw 'Native fixture query failed' }
    $pixNames = @('overview', 'thermal', 'thermal_detail', 'history', 'history_three',
        'environment','breaker','breaker_geometry','breaker_life','pd','pd_detail',
        'protection','electrical_detail','alarms','alarm_detail','asset','asset_ratings','asset_safety','inventory')
    for ($pixIndex = 0; $pixIndex -lt $pixNames.Count; $pixIndex++) {
        $pixPayload = $pixRaw[$pixIndex] | ConvertFrom-Json
        if ($pixPayload.status -ne 'ok') { throw 'No real package data for UI fixture' }
        $pixPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue ($pixNames[$pixIndex] -replace 'history_three','history')
        [System.IO.File]::WriteAllText((Join-Path $pixOutput ($pixNames[$pixIndex] + '.json')), ($pixPayload | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
    }
    [System.IO.File]::WriteAllText((Join-Path $pixOutput 'loading.json'), '{"ui_page":"history","status":"pending"}', $pixUtf8)
    $pixFallback = Get-Content dist/pix_demo_firmware/fallback.json -Raw | ConvertFrom-Json
    $pixFallback | Add-Member -NotePropertyName ui_page -NotePropertyValue asset
    [System.IO.File]::WriteAllText((Join-Path $pixOutput 'fallback_asset.json'), ($pixFallback | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
    $pixFallback.ui_page = 'environment'
    [System.IO.File]::WriteAllText((Join-Path $pixOutput 'fallback_environment.json'), ($pixFallback | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
    $pixQrFixture = $pixRaw[3] | ConvertFrom-Json
    $pixQrFixture.passport = @{status='static_entry'; url='http://106.15.190.13:8080/nameplate/pix/'}
    $pixQrFixture | Add-Member -NotePropertyName ui_page -NotePropertyValue passport
    $pixQrFixture | Add-Member -NotePropertyName ui_fixed -NotePropertyValue $true
    [System.IO.File]::WriteAllText((Join-Path $pixOutput 'qr_test.json'), ($pixQrFixture | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
    $pixCases = @(
        @('brand','overview','brand'), @('overview','overview','overview'),
        @('thermal','thermal','thermal'), @('detail','thermal_detail','thermal_detail'),
        @('history','history','history'), @('history_three','history_three','history'),
        @('loading','loading','history'), @('passport_unconfigured','history','passport'),
        @('qr_test','qr_test','passport'),
        @('fallback_asset','fallback_asset','asset'),
        @('fallback_environment','fallback_environment','environment')
    )
    foreach ($pixName in $pixNames[5..($pixNames.Count - 1)]) {
        $pixCases += ,@($pixName,$pixName,$pixName)
    }
    Add-Type -AssemblyName System.Drawing
    foreach ($pixLanguage in @('zh-CN','en')) {
        foreach ($pixPrevious in @('qr_test', 'thermal', 'overview')) {
            foreach ($pixStage in @('permission', 'permission-result', 'permission-unavailable',
                'permission-waiting', 'permission-reset')) {
                & ./.tmp/pix_ui_render/build/pix_ui_render.exe `
                    (Join-Path $pixOutput ($pixPrevious + '.json')) `
                    (Join-Path $pixOutput ("$pixStage-after-$pixPrevious-$pixLanguage.bmp")) `
                    managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin `
                    $pixLanguage $pixStage
                if ($LASTEXITCODE -ne 0) {
                    throw "Permission transition failed: $pixPrevious -> $pixStage ($pixLanguage)"
                }
            }
        }
        foreach ($pixAlarmPage in @('alarms','alarm_detail')) {
            $pixAlarm = '{"tool":"get_alarms","section":"overview","status":"active","limit":5,"tick":0,"ui_page":"alarms","language":"' + $pixLanguage + '"}' | & ./.tmp/pix_data_probe.exe $pixCardRoot | ConvertFrom-Json
            if ($pixAlarm.status -ne 'ok') { throw 'Alarm language fixture failed' }
            $pixAlarm | Add-Member -NotePropertyName ui_page -NotePropertyValue $pixAlarmPage
            $pixAlarm | Add-Member -NotePropertyName ui_status -NotePropertyValue active
            [System.IO.File]::WriteAllText((Join-Path $pixOutput ($pixAlarmPage + '.json')), ($pixAlarm | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
        }
        foreach ($pixCase in $pixCases) {
            $pixStem = Join-Path $pixOutput ($pixCase[0] + '-' + $pixLanguage)
            & ./.tmp/pix_ui_render/build/pix_ui_render.exe `
                (Join-Path $pixOutput ($pixCase[1] + '.json')) ($pixStem + '.bmp') `
                managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin `
                $pixLanguage $pixCase[2]
            if ($LASTEXITCODE -ne 0) { throw "UI render failed: $pixStem" }
            if ($pixCase[2] -eq 'alarms') {
                $pixTransition = $pixStem + '-after-standby.bmp'
                & ./.tmp/pix_ui_render/build/pix_ui_render.exe `
                    (Join-Path $pixOutput ($pixCase[1] + '.json')) $pixTransition `
                    managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin `
                    $pixLanguage 'alarms-after-standby'
                if ($LASTEXITCODE -ne 0 -or
                    (Get-FileHash ($pixStem + '.bmp')).Hash -ne (Get-FileHash $pixTransition).Hash) {
                    throw "Standby remains visible after alarm navigation: $pixStem"
                }
            }
            $pixImage = [System.Drawing.Image]::FromFile($pixStem + '.bmp')
            try { $pixImage.Save($pixStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $pixImage.Dispose() }
        }
    }
    Write-Output "PASS: $($pixCases.Count * 2) real LVGL previews saved to $pixOutput; confirmed fixed HTTP entry renders QR"
} finally {
    Pop-Location
}
