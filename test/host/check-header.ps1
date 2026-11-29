# SPDX-License-Identifier: MPL-2.0
# check-header.ps1 - holds msi4nt.h's version and date lines true: the two
# comment lines ("Version x.y.z", "Last edited yyyy-mm-dd") equal the macros
# (MSI4NT_VERSION_MAJOR/MINOR/PATCH, MSI4NT_DATE), MSI4NT_VERSION is the
# major number, and, inside git, MSI4NT_DATE is not older than the committer
# date of the last commit that touched the header (skipped outside git).
#   check-header.ps1 [path to msi4nt.h]
param([string]$Header = (Join-Path $PSScriptRoot '..\..\src\include\msi4nt.h'))
$ErrorActionPreference = 'Stop'
$bad = 0
function Fail($m) { Write-Host "check-header: $m"; $script:bad = 1 }
$text = [IO.File]::ReadAllText($Header)
function Macro($n) {
    $m = [regex]::Match($text, "(?m)^#define $n[ \t]+(.+?)\s*$")
    if (-not $m.Success) { Fail "$n is not defined"; return '' }
    $m.Groups[1].Value
}
$maj = Macro 'MSI4NT_VERSION_MAJOR'; $min = Macro 'MSI4NT_VERSION_MINOR'
$pat = Macro 'MSI4NT_VERSION_PATCH'; $ver = Macro 'MSI4NT_VERSION'
$date = (Macro 'MSI4NT_DATE').Trim('"')
if ($ver -ne 'MSI4NT_VERSION_MAJOR') { Fail "MSI4NT_VERSION is '$ver', not MSI4NT_VERSION_MAJOR" }
foreach ($v in $maj, $min, $pat) { if ($v -notmatch '^\d+$') { Fail "version part '$v' is not a number" } }
if ($date -notmatch '^\d{4}-\d{2}-\d{2}$') { Fail "MSI4NT_DATE '$date' is not yyyy-mm-dd" }
$cv = [regex]::Match($text, '(?m)^ \* Version (\S+)\s*$')
$cd = [regex]::Match($text, '(?m)^ \* Last edited (\S+)\s*$')
if (-not $cv.Success) { Fail 'the comment line "Version x.y.z" is missing' }
elseif ($cv.Groups[1].Value -ne "$maj.$min.$pat") { Fail "comment says Version $($cv.Groups[1].Value), macros say $maj.$min.$pat" }
if (-not $cd.Success) { Fail 'the comment line "Last edited yyyy-mm-dd" is missing' }
elseif ($cd.Groups[1].Value -ne $date) { Fail "comment says Last edited $($cd.Groups[1].Value), MSI4NT_DATE is $date" }
$git = Get-Command git -ErrorAction SilentlyContinue
$dir = Split-Path -Parent (Resolve-Path $Header)
$last = $null
if ($git) {
    $ErrorActionPreference = 'Continue'
    $last = & git -C $dir log -1 --format=%cs -- (Split-Path -Leaf $Header) 2>$null
    if ($LASTEXITCODE -ne 0) { $last = $null }
    $ErrorActionPreference = 'Stop'
}
if ($last) {
    if ($date -lt $last) { Fail "MSI4NT_DATE $date is older than the last commit that touched the header ($last)" }
} else {
    Write-Host 'check-header: no git history for the header: date-against-commit check skipped'
}
if ($bad) { exit 1 }
Write-Host "check-header: ok (version $maj.$min.$pat, date $date)"
