# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
param([string]$Listing, [string]$Manifest, [switch]$AllowSubset)
$ErrorActionPreference = 'Stop'
$allowed = @()
foreach ($path in @($Manifest)) {
    foreach ($line in Get-Content -LiteralPath $path) {
        if ($line -match '^[^;]+!') {
            $parts = $line.Trim().Split('!')
            $allowed += $parts[0].ToLowerInvariant() + '!' + $parts[1]
        }
    }
}
$module = ''
$count = 0
$actual = @()
foreach ($line in Get-Content -LiteralPath $Listing) {
    if ($line -match '^\s+([A-Za-z0-9_.-]+\.(dll|exe))\s*$') {
        $module = $matches[1]
    } elseif ($line -match '^\s+Summary\s*$') {
        $module = ''
    } elseif ($module -and $line -match '^\s+[0-9A-Fa-f]+\s+(\S+)\s*$') {
        $entry = $module.ToLowerInvariant() + '!' + $matches[1]
        if (-not ($allowed -ccontains $entry)) { throw "Unexpected import: $entry" }
        $actual += $entry
        $count++
    }
}
if ($count -eq 0) { throw 'No named imports found' }
if (-not $AllowSubset) {
    foreach ($entry in $allowed) {
        if (-not ($actual -ccontains $entry)) { throw "Missing import: $entry" }
    }
}
if ($AllowSubset) { Write-Output "check-imports: $count imports allowed" }
else { Write-Output "check-imports: $count imports match exactly" }
