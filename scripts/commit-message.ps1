#Requires -Version 7.4
# Conventional Commit subjects. The commit-msg hook passes the message file;
# CI passes -Range <base>..<head> to check every commit a pull request adds
# (cloud sessions do not install the hooks). Subjects git writes for merges
# and reverts ("Merge ...", "Revert ...") are allowed.
[CmdletBinding(DefaultParameterSetName = 'File')]
param(
    [Parameter(Mandatory, ParameterSetName = 'File')][string] $MessageFile,
    [Parameter(Mandatory, ParameterSetName = 'Range')][string] $Range
)
$ErrorActionPreference = 'Stop'
$pattern = '^(feat|fix|docs|style|refactor|perf|test|build|ci|chore)(\([\w./-]+\))?!?: .+$'
$example = 'e.g. ci: add Windows quality checks'

function Test-Subject([string] $Subject) {
    return $Subject -cmatch '^(Merge |Revert )' -or $Subject -cmatch $pattern
}

try {
    if ($PSCmdlet.ParameterSetName -eq 'File') {
        $lines = @(Get-Content -LiteralPath $MessageFile -Encoding utf8)
        $subject = if ($lines.Count) { $lines[0] } else { '' }
        if (!(Test-Subject $subject)) { throw "Use a Conventional Commit subject, $example" }
        exit 0
    }
    # Subjects may be Chinese: read git's output as UTF-8 on every system.
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $log = @(& git -c i18n.logOutputEncoding=UTF-8 log --format='%h %s' $Range)
    if ($LASTEXITCODE -ne 0) { throw "git log $Range failed (is the history fetched?)" }
    $bad = @($log | Where-Object { !(Test-Subject ($_ -replace '^\S+ ', '')) })
    if ($bad.Count) {
        throw "$($bad.Count) of $($log.Count) commits in $Range need a Conventional Commit subject ($example); reword them:`n  " +
            ($bad -join "`n  ")
    }
    Write-Host "PASS: $($log.Count) commit subjects in $Range"
} catch {
    Write-Error $_ -ErrorAction Continue
    exit 1
}
