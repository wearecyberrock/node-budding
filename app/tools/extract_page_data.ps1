# Pulls the API description, OpenAPI spec, llms.txt and datasets out of the standalone lab page
# (node_budding_lab.html) into app/data/, so the C++ app can serve them without Python.
param(
    [string]$Page = (Join-Path $PSScriptRoot "..\..\..\node_budding_lab.html"),
    [string]$Out = (Join-Path $PSScriptRoot "..\data")
)
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force $Out | Out-Null
$text = [IO.File]::ReadAllText((Resolve-Path $Page))
$map = @{ "NB_DESCRIBE" = "describe.json"; "NB_OPENAPI" = "openapi.json"; "NB_LLMS" = "llms.json"; "NB_DATASETS" = "datasets.json" }
foreach ($name in $map.Keys) {
    $m = [regex]::Match($text, "(?m)^window\.$name=(.*);\r?$")
    if (-not $m.Success) { throw "window.$name not found in $Page" }
    $value = $m.Groups[1].Value -replace '<\\/', '</'
    [IO.File]::WriteAllText((Join-Path $Out $map[$name]), $value, (New-Object Text.UTF8Encoding $false))
    Write-Host ("  {0,-12} -> {1} ({2:N0} bytes)" -f $name, $map[$name], $value.Length)
}
# llms.txt is stored as a JSON string; unescape it to plain text
$llms = ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $Out "llms.json")))
[IO.File]::WriteAllText((Join-Path $Out "llms.txt"), $llms, (New-Object Text.UTF8Encoding $false))
Remove-Item (Join-Path $Out "llms.json")
Write-Host "  llms.txt written"
