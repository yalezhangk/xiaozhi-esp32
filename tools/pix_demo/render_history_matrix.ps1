$ErrorActionPreference = 'Stop'
$pixRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $pixRoot
try {
    Add-Type -AssemblyName System.Drawing
    $pixOutput = Join-Path $pixRoot '.tmp/pix_ui_history_matrix'
    New-Item -ItemType Directory -Path $pixOutput -Force | Out-Null
    $pixCases = @(
        @('environment', 'ambient_c', ''),
        @('breaker_life', 'remaining_pct', ''),
        @('pd', 'amplitude_pc', 'B')
    )
    $pixPeriods = @('24h', '7d', '30d', '3m', '6m')
    $pixRequests = @()
    foreach ($pixCase in $pixCases) {
        foreach ($pixPeriod in $pixPeriods) {
            $pixRequest = @{tool='get_history'; scene='combined'; tick=0;
                            module=$pixCase[0]; metric=$pixCase[1];
                            period=$pixPeriod; max_points=32}
            if ($pixCase[2]) { $pixRequest.point = $pixCase[2] }
            $pixRequests += ($pixRequest | ConvertTo-Json -Compress)
        }
    }
    $pixRaw = @($pixRequests | & ./.tmp/pix_data_probe.exe dist/pix_demo_phase2_dev/pix_demo)
    if ($LASTEXITCODE -ne 0 -or $pixRaw.Count -ne $pixRequests.Count) {
        throw 'History matrix query count failed'
    }
    $pixFont = 'managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin'
    $pixUtf8 = [System.Text.UTF8Encoding]::new($false)
    for ($pixIndex = 0; $pixIndex -lt $pixRaw.Count; $pixIndex++) {
        $pixCase = $pixCases[[int][math]::Floor($pixIndex / $pixPeriods.Count)]
        $pixPeriod = $pixPeriods[$pixIndex % $pixPeriods.Count]
        $pixPayload = $pixRaw[$pixIndex] | ConvertFrom-Json
        if ($pixPayload.status -ne 'ok') { throw "History query failed: $($pixCase[0]) $pixPeriod" }
        $pixPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue history
        $pixPayload | Add-Member -NotePropertyName ui_module -NotePropertyValue $pixCase[0]
        $pixPayload | Add-Member -NotePropertyName ui_period -NotePropertyValue $pixPeriod
        $pixStem = Join-Path $pixOutput "$($pixCase[0])-$pixPeriod"
        [System.IO.File]::WriteAllText($pixStem + '.json',
            ($pixPayload | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
        foreach ($pixLanguage in @('zh-CN', 'en')) {
            $pixImageStem = "$pixStem-$pixLanguage"
            & ./.tmp/pix_ui_render/build/pix_ui_render.exe ($pixStem + '.json') `
                ($pixImageStem + '.bmp') $pixFont $pixLanguage history
            if ($LASTEXITCODE -ne 0) { throw "History render failed: $pixImageStem" }
            $pixImage = [System.Drawing.Image]::FromFile($pixImageStem + '.bmp')
            try { $pixImage.Save($pixImageStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $pixImage.Dispose() }
        }
    }
    Write-Output "PASS: $($pixRaw.Count * 2) bilingual history previews across three modules and five windows"
} finally {
    Pop-Location
}
