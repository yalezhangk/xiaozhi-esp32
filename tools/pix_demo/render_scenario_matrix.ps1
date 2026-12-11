$ErrorActionPreference = 'Stop'
$pixRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $pixRoot
try {
    Add-Type -AssemblyName System.Drawing
    $pixOutput = Join-Path $pixRoot '.tmp/pix_ui_scenario_matrix'
    New-Item -ItemType Directory -Force -Path $pixOutput | Out-Null
    $pixScenes = @('normal', 'thermal', 'humid', 'breaker', 'pd', 'combined')
    $pixPages = @(
        @('overview', 'get_overview', ''),
        @('thermal', 'get_thermal', ''),
        @('environment', 'get_environment', ''),
        @('breaker', 'get_breaker', 'mechanical'),
        @('breaker_life', 'get_breaker', 'life'),
        @('protection', 'get_protection', ''),
        @('pd', 'get_pd', ''),
        @('alarms', 'get_alarms', 'overview'),
        @('passport', 'get_overview', '')
    )
    $pixRequests = @()
    foreach ($pixScene in $pixScenes) {
        foreach ($pixPage in $pixPages) {
            $pixRequest = @{tool=$pixPage[1]; scene=$pixScene; tick=0}
            if ($pixPage[0] -eq 'thermal') { $pixRequest.point = 'all' }
            if ($pixPage[0] -eq 'pd') { $pixRequest.point = 'all' }
            if ($pixPage[0] -eq 'alarms') {
                $pixRequest.status = 'active'
                $pixRequest.limit = 5
            }
            if ($pixPage[2]) { $pixRequest.section = $pixPage[2] }
            $pixRequests += ($pixRequest | ConvertTo-Json -Compress)
        }
    }
    $pixRaw = @($pixRequests | & ./.tmp/pix_data_probe.exe dist/pix_demo_phase2_dev/pix_demo)
    if ($LASTEXITCODE -ne 0 -or $pixRaw.Count -ne $pixRequests.Count) {
        throw 'Scenario matrix query count failed'
    }
    $pixFont = 'managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin'
    $pixUtf8 = [System.Text.UTF8Encoding]::new($false)
    for ($pixIndex = 0; $pixIndex -lt $pixRaw.Count; $pixIndex++) {
        $pixSceneIndex = [int][math]::Floor($pixIndex / $pixPages.Count)
        $pixPageIndex = $pixIndex % $pixPages.Count
        $pixScene = $pixScenes[$pixSceneIndex]
        $pixPage = $pixPages[$pixPageIndex][0]
        $pixPayload = $pixRaw[$pixIndex] | ConvertFrom-Json
        if ($pixPayload.status -ne 'ok') { throw "Query failed: $pixScene $pixPage" }
        $pixPayload | Add-Member -NotePropertyName ui_page -NotePropertyValue $pixPage
        if ($pixPage -eq 'passport') {
            $pixPayload | Add-Member -NotePropertyName ui_fixed -NotePropertyValue $true
        }
        if ($pixPage -eq 'alarms') {
            $pixPayload | Add-Member -NotePropertyName ui_status -NotePropertyValue active
        }
        $pixJson = Join-Path $pixOutput "$pixScene-$pixPage.json"
        [System.IO.File]::WriteAllText($pixJson, ($pixPayload | ConvertTo-Json -Depth 30 -Compress), $pixUtf8)
        foreach ($pixLanguage in @('zh-CN', 'en')) {
            $pixStem = Join-Path $pixOutput "$pixScene-$pixPage-$pixLanguage"
            & ./.tmp/pix_ui_render/build/pix_ui_render.exe $pixJson ($pixStem + '.bmp') $pixFont $pixLanguage $pixPage
            if ($LASTEXITCODE -ne 0) { throw "Render failed: $pixStem" }
            $pixImage = [System.Drawing.Image]::FromFile($pixStem + '.bmp')
            try { $pixImage.Save($pixStem + '.png', [System.Drawing.Imaging.ImageFormat]::Png) }
            finally { $pixImage.Dispose() }
        }
    }
    foreach ($pixScene in $pixScenes) {
        foreach ($pixLanguage in @('zh-CN', 'en')) {
            $pixCanvas = [System.Drawing.Bitmap]::new(960, 720)
            $pixGraphics = [System.Drawing.Graphics]::FromImage($pixCanvas)
            try {
                for ($pixPageIndex = 0; $pixPageIndex -lt $pixPages.Count; $pixPageIndex++) {
                    $pixPath = Join-Path $pixOutput "$pixScene-$($pixPages[$pixPageIndex][0])-$pixLanguage.png"
                    $pixImage = [System.Drawing.Image]::FromFile($pixPath)
                    try {
                        $pixGraphics.DrawImage($pixImage, ($pixPageIndex % 3) * 320,
                            [int][math]::Floor($pixPageIndex / 3) * 240, 320, 240)
                    } finally { $pixImage.Dispose() }
                }
                $pixCanvas.Save((Join-Path $pixOutput "$pixScene-nine-pages-$pixLanguage.png"),
                    [System.Drawing.Imaging.ImageFormat]::Png)
            } finally {
                $pixGraphics.Dispose()
                $pixCanvas.Dispose()
            }
        }
    }
    Write-Output "PASS: $($pixRaw.Count * 2) bilingual scenario renders and 12 contact sheets saved to $pixOutput"
} finally {
    Pop-Location
}
