#Requires -Version 7.4
param(
    [ValidateSet('all', 'quick', 'format', 'lint', 'build', 'test', 'package', 'vendor-lock')]
    [string] $Stage = 'all',
    [ValidateSet('Debug', 'Release')]
    [string] $Config = 'Debug',
    [ValidateSet('msvc', 'clang')]
    [string] $Compiler = 'msvc',
    # Parallel build jobs; 0 uses every processor (CI). One job keeps a laptop responsive.
    [ValidateRange(0, 256)]
    [int] $Jobs = 1,
    [switch] $Fix
)
. "$PSScriptRoot/common.ps1"

function Get-VendorHashes {
    $result = [ordered]@{}
    foreach ($directory in @('include', 'lib')) {
        $digest = [System.Security.Cryptography.IncrementalHash]::CreateHash('SHA256')
        try {
            [string[]] $paths = Get-ChildItem -LiteralPath "$ProjectRoot/$directory" -File -Recurse -Force |
                ForEach-Object { [IO.Path]::GetRelativePath($ProjectRoot, $_.FullName).Replace('\', '/') }
            [Array]::Sort($paths, [StringComparer]::Ordinal)
            foreach ($path in $paths) {
                $content = [IO.File]::ReadAllBytes((Join-Path $ProjectRoot $path))
                if ([IO.Path]::GetExtension($path) -ine '.lib') {
                    $text = [Text.Encoding]::Latin1.GetString($content).Replace("`r`n", "`n")
                    $content = [Text.Encoding]::Latin1.GetBytes($text)
                }
                $digest.AppendData([Text.Encoding]::UTF8.GetBytes($path + [char] 0))
                $digest.AppendData([Security.Cryptography.SHA256]::HashData($content))
            }
            $result[$directory] = [Convert]::ToHexString($digest.GetHashAndReset()).ToLowerInvariant()
        } finally { $digest.Dispose() }
    }
    return $result
}

function Test-Policy {
    $expected = Get-Content -LiteralPath vendor-lock.json -Raw | ConvertFrom-Json -AsHashtable
    $actual = Get-VendorHashes
    foreach ($directory in @('include', 'lib')) {
        if ($actual[$directory] -ne $expected[$directory]) {
            throw 'Vendored dependencies changed; review and regenerate vendor-lock.json.'
        }
    }
    $paths = (& git ls-files --cached --others --exclude-standard -z | Out-String).Split([char] 0)
    if ($LASTEXITCODE -ne 0) { throw 'git ls-files failed' }
    foreach ($path in $paths) {
        $path = $path.TrimEnd("`r", "`n")
        if (!$path -or $path -match '^(include|lib)/') { continue }
        if ($path -match '^(build[^/]*|out|data|backups|logs)/' -or
            $path -match '(^|/)\.env($|\.(?!example$))' -or
            $path -match '\.(exe|obj|pdb|key|pem|pfx)$') {
            throw "Generated or private repository file: $path"
        }
    }
    foreach ($script in Get-ChildItem -LiteralPath scripts -Filter *.ps1 -File) {
        $parseErrors = $null
        $null = [Management.Automation.Language.Parser]::ParseFile($script.FullName, [ref] $null, [ref] $parseErrors)
        if ($parseErrors.Count) { throw "Invalid PowerShell syntax in $($script.Name): $parseErrors" }
    }
    Test-Consistency
    Write-Host 'PASS: dependency fingerprints, repository policy and PowerShell syntax'
}

# Mistakes that once reached review or CI, kept out by a check instead of a rule
# in AGENTS.md: the Linux build globs src/, so only the Windows list can miss a file.
# Names are matched whole (a path in a target's list, a check() line, a
# backquoted name), so a comment or a longer name that contains one does not count.
function Test-Consistency {
    $problems = [Collections.Generic.List[string]]::new()
    $windowsList = Get-Content -LiteralPath CMakeLists.txt -Raw
    $checkList = Get-Content -LiteralPath tests/Checks.cmake -Raw
    $testDocs = Get-Content -LiteralPath docs/development.md -Raw
    $featureMap = Get-Content -LiteralPath .agents/skills/verify-app/references/features/README.md -Raw

    # The source lists of the Windows targets, without their comments.
    $listed = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $targets = [regex]::Matches(($windowsList -replace '(?m)#.*$', ''),
        '(?s)\badd_(?:library|executable)\(\s*(?:Utilities|RollerCoastersCore|RollerCoasters)\s([^)]*)\)')
    foreach ($target in $targets) {
        foreach ($word in $target.Groups[1].Value -split '\s+') { $null = $listed.Add($word) }
    }
    $srcFiles = Get-ChildItem -Path src -Recurse -File | Where-Object { $_.Extension -in @('.cpp', '.h') }
    foreach ($file in $srcFiles | Where-Object { $_.Extension -ieq '.cpp' }) {
        $path = [IO.Path]::GetRelativePath($ProjectRoot, $file.FullName).Replace('\', '/')
        if (!$listed.Contains($path)) { $problems.Add("$path is not in a Windows target in CMakeLists.txt") }
    }
    foreach ($file in Get-ChildItem -Path tests/*.cpp -File) {
        $name = $file.BaseName
        if ($checkList -cnotmatch "(?m)^\s*check\(\s*$([regex]::Escape($name))(\s|\))") {
            $problems.Add("$name has no check($name) line in tests/Checks.cmake")
        }
        if (!$testDocs.Contains("``$name``")) { $problems.Add("$name is not described under 測試範圍 in docs/development.md") }
    }
    foreach ($match in [regex]::Matches($checkList, '(?m)^\s*check\(\s*([A-Za-z0-9_]+)')) {
        $name = $match.Groups[1].Value
        if (!(Test-Path -LiteralPath "tests/$name.cpp")) { $problems.Add("tests/Checks.cmake has check($name) but no tests/$name.cpp") }
    }
    # A row names a module in backquotes as `Name.*`, `Name.h`, `Dir/Name.cpp` or
    # the whole folder as `Dir/*`.
    $seenModules = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($file in $srcFiles) {
        $rel = [IO.Path]::GetRelativePath((Join-Path $ProjectRoot 'src'), $file.FullName).Replace('\', '/')
        $dir = (Split-Path -Parent $rel).Replace('\', '/')
        $module = $file.BaseName
        $key = if ($dir) { "$dir/$module" } else { $module }
        if (!$seenModules.Add($key)) { continue }
        $named = $featureMap -match "``(?:[A-Za-z0-9_]+/)*$([regex]::Escape($module))\.[^``\s]*``"
        $folder = $dir -and $featureMap.Contains("``$dir/*``")
        if (!$named -and !$folder) {
            $problems.Add("src/$key.* has no row in .agents/skills/verify-app/references/features/README.md")
        }
    }
    foreach ($file in $srcFiles) {
        $rel = [IO.Path]::GetRelativePath($ProjectRoot, $file.FullName).Replace('\', '/')
        $number = 0
        foreach ($line in Get-Content -LiteralPath $file.FullName) {
            $number++
            if ($line -cmatch '\bEXAMPLE_SOLUTION\b') {
                $problems.Add("${rel}:$number contains dead course-template macro EXAMPLE_SOLUTION; remove it")
            }
            if ($line -cmatch '//.*\bTODO\b') {
                $problems.Add("${rel}:$number contains leftover TODO comment; resolve it or track it in docs/p3-p4-checklist.md")
            }
        }
    }
    # One paragraph per line is fine; a whole changelog on one line is not.
    # Every Markdown file in the repository, vendored ones aside.
    # -z: names are not quoted (Chinese ones would be); a deleted file not yet
    # committed is still listed, so only files that exist are read.
    $docs = @((& git ls-files -z --cached --others --exclude-standard -- '*.md' | Out-String).Split([char] 0) |
            ForEach-Object { $_.TrimEnd("`r", "`n") } |
            Where-Object { $_ -and $_ -notmatch '^(include|lib)/' -and (Test-Path -LiteralPath $_ -PathType Leaf) })
    if ($LASTEXITCODE -ne 0) { throw 'git ls-files failed' }
    foreach ($doc in $docs) {
        $number = 0
        foreach ($line in Get-Content -LiteralPath $doc) {
            $number++
            if ($line.Length -gt 800) { $problems.Add("${doc}:$number is $($line.Length) characters; split it (limit 800)") }
        }
    }
    if ($problems.Count) { throw "Repository consistency:`n  " + ($problems -join "`n  ") }
}

function Invoke-Formatting {
    $formatter = Resolve-NativeTool 'clang-format'
    $sources = @(Get-ChildItem -Path src, tests -Recurse -File |
        Where-Object { $_.Extension -in @('.cpp', '.h') } |
        ForEach-Object { [IO.Path]::GetRelativePath($ProjectRoot, $_.FullName) } | Sort-Object)
    [string[]] $flags = if ($Fix) { @('-i') } else { @('--dry-run', '--Werror') }
    Invoke-Native $formatter ($flags + $sources)
}

function Invoke-Build {
    param([string] $Preset)
    Invoke-Native $CMake @('--preset', $Preset)
    $parallel = if ($Jobs -gt 0) { $Jobs } else { [Environment]::ProcessorCount }
    $buildArguments = @('--build', "out/build/$Preset", '--config', $Config, '--parallel', "$parallel")
    if ($Preset -ne 'clang') { $buildArguments += @('--', '/nodeReuse:false') }
    Invoke-Native $CMake $buildArguments
}

Push-Location $ProjectRoot
try {
    if ($Fix -and $Stage -ne 'format') { throw '-Fix requires -Stage format' }
    if ($Stage -eq 'vendor-lock') {
        Get-VendorHashes | ConvertTo-Json | Set-Content -LiteralPath vendor-lock.json -Encoding utf8NoBOM
        exit 0
    }
    if ($Stage -in @('all', 'quick', 'format')) { Invoke-Formatting }
    if ($Stage -in @('all', 'quick', 'lint')) { Test-Policy }
    if ($Stage -in @('all', 'lint', 'build', 'test', 'package')) { $CMake = Resolve-NativeTool 'cmake' }
    $buildPreset = if ($Compiler -eq 'clang') { 'clang' } else { 'windows' }
    $packageDirectory = if ($Compiler -eq 'clang') { "out/package/clang/$Config" } else { "out/package/$Config" }
    if ($Compiler -eq 'clang' -and $Stage -in @('all', 'build')) { Initialize-ClangEnvironment }
    # Static analysis remains a shared MSVC gate for both compiler builds.
    if ($Stage -in @('all', 'lint')) { Invoke-Build 'analyze' }
    if ($Stage -in @('all', 'build')) { Invoke-Build $buildPreset }
    if ($Stage -in @('all', 'test')) {
        $ctest = Join-Path (Split-Path -Parent $CMake) 'ctest.exe'
        Invoke-Native $ctest @('--test-dir', "out/build/$buildPreset", '-C', $Config,
            '--output-on-failure', '--no-tests=error', '--output-junit', "results-$Config.xml")
    }
    if ($Stage -in @('all', 'package')) {
        Invoke-Native $CMake @('--install', "out/build/$buildPreset", '--config', $Config,
            '--prefix', $packageDirectory)
        Invoke-Native "$ProjectRoot/$packageDirectory/RollerCoasters.exe" @('--version')
    }
} catch {
    Write-Error $_ -ErrorAction Continue
    exit 1
} finally { Pop-Location }
