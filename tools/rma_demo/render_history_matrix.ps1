$ErrorActionPreference = 'Stop'
$rmaRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $rmaRoot
try {
    Add-Type -AssemblyName System.Drawing
    $rmaOutput = Join-Path $rmaRoot '.tmp/rma_ui_history_matrix'
    New-Item -ItemType Directory -Path $rmaOutput -Force | Out-Null
    $rmaCases = @(
        @('environment', 'ambient_c', ''),
        @('breaker_state', 'opening_count', ''),
        @('pd', 'amplitude_pc', 'B')
    )
    $rmaPeriods = @('24h', '7d', '30d', '3m', '6m')
    $rmaRequests = @()
    foreach ($rmaCase in $rmaCases) {
        foreach ($rmaPeriod in $rmaPeriods) {
            $rmaRequest = @{tool='get_history'; scene='combined'; tick=0;
                            module=$rmaCase[0]; metric=$rmaCase[1];
                            period=$rmaPeriod; max_points=32}
            if ($rmaCase[2]) { $rmaRequest.point = $rmaCase[2] }
            $rmaRequests += ($rmaRequest | ConvertTo-Json -Compress)
        }
    }
    $rmaRaw = @($rmaRequests | & ./.tmp/rma_data_probe.exe dist/rma_demo_tf/rma_demo)
    if ($LASTEXITCODE -ne 0 -or $rmaRaw.Count -ne $rmaRequests.Count) {
        throw 'History matrix query count failed'
    }
    $rmaFont = 'managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin'
    $rmaUtf8 = [System.Text.UTF8Encoding]::new($false)
    for ($rmaIndex = 0; $rmaIndex -lt $rmaRaw.Count; $rmaIndex++) {
        $rmaCase = $rmaCases[[int][math]::Floor($rmaIndex / $rmaPeriods.Count)]
        $rmaPeriod = $rmaPeriods[$rmaIndex % $rmaPeriods.Count]
        $rmaPayload = $rmaRaw[$rmaIndex] | ConvertFrom-Json
        if ($rmaPayload.status -ne 'ok') { throw "History query failed: $($rmaCase[0]) $rmaPeriod" }
        $rmaPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue history
        $rmaPayload | Add-Member -NotePropertyName ui_module -NotePropertyValue $rmaCase[0]
        $rmaPayload | Add-Member -NotePropertyName ui_period -NotePropertyValue $rmaPeriod
        $rmaStem = Join-Path $rmaOutput "$($rmaCase[0])-$rmaPeriod"
        [System.IO.File]::WriteAllText($rmaStem + '.json',
            ($rmaPayload | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
        foreach ($rmaLanguage in @('zh-CN', 'en')) {
            $rmaImageStem = "$rmaStem-$rmaLanguage"
            & ./.tmp/rma_ui_render/build/rma_ui_render.exe ($rmaStem + '.json') `
                ($rmaImageStem + '.bmp') $rmaFont $rmaLanguage history
            if ($LASTEXITCODE -ne 0) { throw "History render failed: $rmaImageStem" }
            $rmaImage = [System.Drawing.Image]::FromFile($rmaImageStem + '.bmp')
            try { $rmaImage.Save($rmaImageStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $rmaImage.Dispose() }
        }
    }
    Write-Output "PASS: $($rmaRaw.Count * 2) bilingual history previews across three modules and five windows"
} finally {
    Pop-Location
}
