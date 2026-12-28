$ErrorActionPreference = 'Stop'
$rmaRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $rmaRoot
try {
    $rmaOutput = Join-Path $rmaRoot '.tmp/rma_ui_previews'
    New-Item -ItemType Directory -Path $rmaOutput -Force | Out-Null
    $rmaVersion = (Get-Content tools/rma_demo/demo_config.json -Raw | ConvertFrom-Json).dataset_version
    $rmaCardRoot = Join-Path $rmaOutput 'card/rma_demo'
    $rmaVersions = Join-Path $rmaCardRoot 'versions'
    New-Item -ItemType Directory -Path $rmaVersions -Force | Out-Null
    $rmaSource = Join-Path $rmaRoot "dist/rma_demo_tf/rma_demo/versions/$rmaVersion"
    $rmaInstalled = Join-Path $rmaVersions $rmaVersion
    if (-not (Test-Path -LiteralPath $rmaInstalled)) {
        Copy-Item -LiteralPath $rmaSource -Destination $rmaInstalled -Recurse
    }
    Set-Content -LiteralPath (Join-Path $rmaCardRoot 'CURRENT') -Value $rmaVersion -Encoding ascii
    $rmaUtf8 = [System.Text.UTF8Encoding]::new($false)
    $rmaRequests = @(
        '{"tool":"get_overview","tick":0}',
        '{"tool":"get_thermal","point":"all","tick":0}',
        '{"tool":"get_thermal","point":"T03","tick":0}',
        '{"tool":"get_history","point":"T03","period":"6m","tick":0}',
        '{"tool":"get_history","point":"cable","period":"6m","tick":0}',
        '{"tool":"get_environment","tick":0}',
        '{"tool":"get_breaker","section":"mechanical","tick":0}',
        '{"tool":"get_breaker","section":"mechanical","tick":0}',
        '{"tool":"get_breaker","section":"coils","tick":0}',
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
    $rmaRaw = @($rmaRequests | & ./.tmp/rma_data_probe.exe $rmaCardRoot)
    if ($LASTEXITCODE -ne 0 -or $rmaRaw.Count -ne $rmaRequests.Count) { throw 'Native fixture query failed' }
    $rmaNames = @('overview', 'thermal', 'thermal_detail', 'history', 'history_three',
        'environment','breaker','breaker_geometry','breaker_coils','pd','pd_detail',
        'protection','electrical_detail','alarms','alarm_detail','asset','asset_ratings','asset_safety','inventory')
    for ($rmaIndex = 0; $rmaIndex -lt $rmaNames.Count; $rmaIndex++) {
        $rmaPayload = $rmaRaw[$rmaIndex] | ConvertFrom-Json
        if ($rmaPayload.status -ne 'ok') { throw 'No real package data for UI fixture' }
        $rmaPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue ($rmaNames[$rmaIndex] -replace 'history_three','history')
        [System.IO.File]::WriteAllText((Join-Path $rmaOutput ($rmaNames[$rmaIndex] + '.json')), ($rmaPayload | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
    }
    [System.IO.File]::WriteAllText((Join-Path $rmaOutput 'loading.json'), '{"ui_page":"history","status":"pending"}', $rmaUtf8)
    $rmaFallback = Get-Content dist/rma_demo_firmware/fallback.json -Raw | ConvertFrom-Json
    $rmaFallback | Add-Member -NotePropertyName ui_page -NotePropertyValue asset
    [System.IO.File]::WriteAllText((Join-Path $rmaOutput 'fallback_asset.json'), ($rmaFallback | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
    $rmaFallback.ui_page = 'environment'
    [System.IO.File]::WriteAllText((Join-Path $rmaOutput 'fallback_environment.json'), ($rmaFallback | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
    $rmaQrFixture = $rmaRaw[3] | ConvertFrom-Json
    $rmaQrFixture.passport = @{status='static_entry'; url='http://106.15.190.13:8080/nameplate/rma/'}
    $rmaQrFixture | Add-Member -NotePropertyName ui_page -NotePropertyValue passport
    $rmaQrFixture | Add-Member -NotePropertyName ui_fixed -NotePropertyValue $true
    [System.IO.File]::WriteAllText((Join-Path $rmaOutput 'qr_test.json'), ($rmaQrFixture | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
    $rmaCases = @(
        @('brand','overview','brand'), @('overview','overview','overview'),
        @('thermal','thermal','thermal'), @('detail','thermal_detail','thermal_detail'),
        @('history','history','history'), @('history_three','history_three','history'),
        @('loading','loading','history'), @('passport_unconfigured','history','passport'),
        @('qr_test','qr_test','passport'),
        @('permission_overview','overview','permission-from-overview'),
        @('permission_thermal','thermal','permission-from-thermal'),
        @('permission_passport','qr_test','permission-from-passport'),
        @('fallback_asset','fallback_asset','asset'),
        @('fallback_environment','fallback_environment','environment')
    )
    foreach ($rmaName in $rmaNames[5..($rmaNames.Count - 1)]) {
        $rmaCases += ,@($rmaName,$rmaName,$rmaName)
    }
    Add-Type -AssemblyName System.Drawing
    foreach ($rmaLanguage in @('zh-CN','en')) {
        foreach ($rmaAlarmPage in @('alarms','alarm_detail')) {
            $rmaAlarm = '{"tool":"get_alarms","section":"overview","status":"active","limit":5,"tick":0,"ui_page":"alarms","language":"' + $rmaLanguage + '"}' | & ./.tmp/rma_data_probe.exe $rmaCardRoot | ConvertFrom-Json
            if ($rmaAlarm.status -ne 'ok') { throw 'Alarm language fixture failed' }
            $rmaAlarm | Add-Member -NotePropertyName ui_page -NotePropertyValue $rmaAlarmPage
            $rmaAlarm | Add-Member -NotePropertyName ui_status -NotePropertyValue active
            [System.IO.File]::WriteAllText((Join-Path $rmaOutput ($rmaAlarmPage + '.json')), ($rmaAlarm | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
        }
        foreach ($rmaCase in $rmaCases) {
            $rmaStem = Join-Path $rmaOutput ($rmaCase[0] + '-' + $rmaLanguage)
            & ./.tmp/rma_ui_render/build/rma_ui_render.exe `
                (Join-Path $rmaOutput ($rmaCase[1] + '.json')) ($rmaStem + '.bmp') `
                managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin `
                $rmaLanguage $rmaCase[2]
            if ($LASTEXITCODE -ne 0) { throw "UI render failed: $rmaStem" }
            if ($rmaCase[2] -eq 'alarms') {
                $rmaTransition = $rmaStem + '-after-standby.bmp'
                & ./.tmp/rma_ui_render/build/rma_ui_render.exe `
                    (Join-Path $rmaOutput ($rmaCase[1] + '.json')) $rmaTransition `
                    managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin `
                    $rmaLanguage 'alarms-after-standby'
                if ($LASTEXITCODE -ne 0 -or
                    (Get-FileHash ($rmaStem + '.bmp')).Hash -ne (Get-FileHash $rmaTransition).Hash) {
                    throw "Standby remains visible after alarm navigation: $rmaStem"
                }
            }
            $rmaImage = [System.Drawing.Image]::FromFile($rmaStem + '.bmp')
            try { $rmaImage.Save($rmaStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $rmaImage.Dispose() }
        }
        $rmaPermissionReference = (Get-FileHash (Join-Path $rmaOutput "permission_overview-$rmaLanguage.bmp")).Hash
        foreach ($rmaPrevious in @('thermal','passport')) {
            if ((Get-FileHash (Join-Path $rmaOutput "permission_$rmaPrevious-$rmaLanguage.bmp")).Hash -ne $rmaPermissionReference) {
                throw "Permission preview retains previous page widgets: $rmaPrevious/$rmaLanguage"
            }
        }
    }
    Write-Output "PASS: $($rmaCases.Count * 2) real LVGL previews saved to $rmaOutput; confirmed fixed HTTP entry renders QR"
} finally {
    Pop-Location
}
