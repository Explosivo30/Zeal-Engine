$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$docsRoot = Join-Path $repoRoot "docs"
$manifestPath = Join-Path $docsRoot "assets\manifest.json"
$outputPath = Join-Path $docsRoot "assets\search-index.json"

$manifest = Get-Content -Path $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
$entries = New-Object System.Collections.ArrayList

foreach ($lang in @("en", "es")) {
    foreach ($section in @("manual", "api")) {
        foreach ($group in $manifest.$section) {
            foreach ($item in $group.items) {
                $slug = $item.slug
                $mdPath = Join-Path $docsRoot "content\$lang\$section\$slug.md"
                if (-not (Test-Path $mdPath)) {
                    Write-Error "Missing Markdown file referenced by manifest: $mdPath"
                    exit 1
                }

                $raw = Get-Content -Path $mdPath -Raw -Encoding UTF8
                $headings = ([regex]::Matches($raw, '(?m)^#{1,3}\s+(.+)$') | ForEach-Object {
                    $_.Groups[1].Value.Trim() -replace '`', ''
                }) -join " | "

                $symbolSet = New-Object 'System.Collections.Generic.HashSet[string]'
                foreach ($m in [regex]::Matches($raw, '`([^`\r\n]{2,80})`')) {
                    [void]$symbolSet.Add($m.Groups[1].Value.Trim())
                }
                $symbols = ($symbolSet | Sort-Object) -join " "

                $plain = $raw `
                    -replace '!\[[^\]]*\]\([^)]+\)', ' ' `
                    -replace '\[([^\]]+)\]\([^)]+\)', '$1' `
                    -replace '(?m)^```[a-zA-Z0-9_+-]*\s*$', ' ' `
                    -replace '(?m)^>\s*\[!\w+\]\s*', '' `
                    -replace '[`*_#|>-]+', ' ' `
                    -replace '\s+', ' '
                $plain = $plain.Trim()

                $title = $item.title.$lang
                [void]$entries.Add([ordered]@{
                    lang     = $lang
                    section  = $section
                    slug     = $slug
                    title    = $title
                    headings = $headings
                    symbols  = $symbols
                    body     = $plain
                })
            }
        }
    }
}

$json = $entries | ConvertTo-Json -Depth 4
[System.IO.File]::WriteAllText($outputPath, $json, (New-Object System.Text.UTF8Encoding($false)))
Write-Host "Generated $outputPath with $($entries.Count) indexed pages." -ForegroundColor Green
