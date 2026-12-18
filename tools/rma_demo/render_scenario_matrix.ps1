$ErrorActionPreference = 'Stop'
$rmaRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $rmaRoot
try {
    Add-Type -AssemblyName System.Drawing
    $rmaOutput = Join-Path $rmaRoot '.tmp/rma_ui_scenario_matrix'
    New-Item -ItemType Directory -Force -Path $rmaOutput | Out-Null
    $rmaScenes = @('normal', 'thermal', 'humid', 'breaker', 'pd', 'combined')
    $rmaPages = @(
        @('overview', 'get_overview', ''),
        @('thermal', 'get_thermal', ''),
        @('environment', 'get_environment', ''),
        @('breaker', 'get_breaker', 'mechanical'),
        @('breaker_coils', 'get_breaker', 'coils'),
        @('protection', 'get_protection', ''),
        @('pd', 'get_pd', ''),
        @('alarms', 'get_alarms', 'overview'),
        @('passport', 'get_overview', '')
    )
    $rmaRequests = @()
    foreach ($rmaScene in $rmaScenes) {
        foreach ($rmaPage in $rmaPages) {
            $rmaRequest = @{tool=$rmaPage[1]; scene=$rmaScene; tick=0}
            if ($rmaPage[0] -eq 'thermal') { $rmaRequest.point = 'all' }
            if ($rmaPage[0] -eq 'pd') { $rmaRequest.point = 'all' }
            if ($rmaPage[0] -eq 'alarms') {
                $rmaRequest.status = 'active'
                $rmaRequest.limit = 5
            }
            if ($rmaPage[2]) { $rmaRequest.section = $rmaPage[2] }
            $rmaRequests += ($rmaRequest | ConvertTo-Json -Compress)
        }
    }
    $rmaRaw = @($rmaRequests | & ./.tmp/rma_data_probe.exe dist/rma_demo_tf/rma_demo)
    if ($LASTEXITCODE -ne 0 -or $rmaRaw.Count -ne $rmaRequests.Count) {
        throw 'Scenario matrix query count failed'
    }
    $rmaFont = 'managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin'
    $rmaUtf8 = [System.Text.UTF8Encoding]::new($false)
    for ($rmaIndex = 0; $rmaIndex -lt $rmaRaw.Count; $rmaIndex++) {
        $rmaSceneIndex = [int][math]::Floor($rmaIndex / $rmaPages.Count)
        $rmaPageIndex = $rmaIndex % $rmaPages.Count
        $rmaScene = $rmaScenes[$rmaSceneIndex]
        $rmaPage = $rmaPages[$rmaPageIndex][0]
        $rmaPayload = $rmaRaw[$rmaIndex] | ConvertFrom-Json
        if ($rmaPayload.status -ne 'ok') { throw "Query failed: $rmaScene $rmaPage" }
        $rmaPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue $rmaPage
        if ($rmaPage -eq 'passport') {
            $rmaPayload | Add-Member -NotePropertyName ui_fixed -NotePropertyValue $true
        }
        if ($rmaPage -eq 'alarms') {
            $rmaPayload | Add-Member -NotePropertyName ui_status -NotePropertyValue active
        }
        $rmaJson = Join-Path $rmaOutput "$rmaScene-$rmaPage.json"
        [System.IO.File]::WriteAllText($rmaJson, ($rmaPayload | ConvertTo-Json -Depth 30 -Compress), $rmaUtf8)
        foreach ($rmaLanguage in @('zh-CN', 'en')) {
            $rmaStem = Join-Path $rmaOutput "$rmaScene-$rmaPage-$rmaLanguage"
            & ./.tmp/rma_ui_render/build/rma_ui_render.exe $rmaJson ($rmaStem + '.bmp') $rmaFont $rmaLanguage $rmaPage
            if ($LASTEXITCODE -ne 0) { throw "Render failed: $rmaStem" }
            $rmaImage = [System.Drawing.Image]::FromFile($rmaStem + '.bmp')
            try { $rmaImage.Save($rmaStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $rmaImage.Dispose() }
        }
    }
    foreach ($rmaScene in $rmaScenes) {
        foreach ($rmaLanguage in @('zh-CN', 'en')) {
            $rmaCanvas = [System.Drawing.Bitmap]::new(960, 720)
            $rmaGraphics = [System.Drawing.Graphics]::FromImage($rmaCanvas)
            try {
                for ($rmaPageIndex = 0; $rmaPageIndex -lt $rmaPages.Count; $rmaPageIndex++) {
                    $rmaPath = Join-Path $rmaOutput "$rmaScene-$($rmaPages[$rmaPageIndex][0])-$rmaLanguage.png"
                    $rmaImage = [System.Drawing.Image]::FromFile($rmaPath)
                    try {
                        $rmaGraphics.DrawImage($rmaImage, ($rmaPageIndex % 3) * 320,
                            [int][math]::Floor($rmaPageIndex / 3) * 240, 320, 240)
                    } finally { $rmaImage.Dispose() }
                }
                $rmaCanvas.Save((Join-Path $rmaOutput "$rmaScene-nine-pages-$rmaLanguage.png"),
                    [System.Drawing.Imaging.ImageFormat]::Png)
            } finally {
                $rmaGraphics.Dispose()
                $rmaCanvas.Dispose()
            }
        }
    }
    Write-Output "PASS: $($rmaRaw.Count * 2) bilingual scenario renders and 12 contact sheets saved to $rmaOutput"
} finally {
    Pop-Location
}
