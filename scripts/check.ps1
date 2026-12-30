#Requires -Version 7.4
param(
    [ValidateSet('all', 'quick', 'format', 'lint', 'build', 'test', 'package', 'vendor-lock', 'shaders')]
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

# Vulkan reads shaders as SPIR-V. The GLSL in src/Render/shaders is compiled here, by
# hand, into src/Render/shaders/SpirV.h (declarations) and SpirV.cpp (words), which
# are committed: building needs no shader compiler (the Vulkan SDK), and callers do
# not re-parse 67K lines of SPIR-V arrays in every translation unit. Each source's
# SHA-256 is written next to its code in both files, and Test-Consistency fails when
# a source no longer matches either file.
$ShaderHeader = 'src/Render/shaders/SpirV.h'
$ShaderSource = 'src/Render/shaders/SpirV.cpp'
$FileSizeLimitsPath = 'scripts/file-size-limits.json'
# A source compiled once more with a macro defined, as its own array: sun.frag
# for the window, where its pipelines have no second picture (step 10d), so
# it declares no output for one (the validation layer warns of an output no
# picture takes).
$ShaderVariants = @{
    'sun.frag'        = @(@{ Name = 'sunWindowFrag'; Define = 'SUN_WINDOW' },
        @{ Name = 'sunOpaqueFrag'; Define = 'SUN_OPAQUE' },
        @{ Name = 'sunWindowOpaqueFrag'; Define = 'SUN_WINDOW_OPAQUE' },
        # (ADR 0037: each once more, with ray-traced shadows)
        @{ Name = 'sunRaysFrag'; Define = 'SUN_RAYS' },
        @{ Name = 'sunWindowRaysFrag'; Define = 'SUN_WINDOW_RAYS' },
        @{ Name = 'sunOpaqueRaysFrag'; Define = 'SUN_OPAQUE_RAYS' },
        @{ Name = 'sunWindowOpaqueRaysFrag'; Define = 'SUN_WINDOW_OPAQUE_RAYS' })
    'blocksSun.vert'  = @(@{ Name = 'blocksSunClipVert'; Define = 'CLIP_BELOW' })
    # (ADR 0037: with ray-traced reflections)
    'sea.frag'        = @(@{ Name = 'seaRaysFrag'; Define = 'REFLECT_RAYS' })
    'wet.frag'        = @(@{ Name = 'wetRaysFrag'; Define = 'REFLECT_RAYS' })
    'materials.frag'  = @(@{ Name = 'materialsRaysFrag'; Define = 'REFLECT_RAYS' })
}

function Get-ShaderSources {
    @(Get-ChildItem -Path src/Render/shaders -File | Where-Object { $_.Extension -in @('.vert', '.frag', '.comp') } |
        Sort-Object Name)
}

# (With the text of the .glsl files it includes after its own, and of those
# they include: a change there is a change of its code too.)
function Get-ShaderText {
    param([string] $Path)
    $text = (Get-Content -LiteralPath $Path -Raw).Replace("`r`n", "`n")
    foreach ($include in [regex]::Matches($text, '(?m)^#include "([^"]+)"')) {
        $text += Get-ShaderText (Join-Path (Split-Path -Parent $Path) $include.Groups[1].Value)
    }
    $text
}

function Get-ShaderHash {
    param([IO.FileInfo] $File)
    $text = Get-ShaderText $File.FullName
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($text))).ToLowerInvariant()
}

# gui.vert -> guiVert
function Get-ShaderName {
    param([IO.FileInfo] $File)
    $stage = $File.Extension.Substring(1)
    $File.BaseName + $stage.Substring(0, 1).ToUpperInvariant() + $stage.Substring(1)
}

function Update-Shaders {
    $compiler = @('glslc', 'glslangValidator') |
        ForEach-Object { Get-Command $_ -CommandType Application -ErrorAction SilentlyContinue } |
        Select-Object -First 1
    if (!$compiler) { throw 'No shader compiler: install glslc or glslangValidator (Vulkan SDK, or the glslang package).' }
    $temporary = Join-Path ([IO.Path]::GetTempPath()) "rollercoasters-shaders-$PID"
    $null = New-Item -ItemType Directory -Force -Path $temporary
    try {
        $headerLines = [Collections.Generic.List[string]]::new()
        $headerLines.Add('// Generated by `pwsh -File scripts/check.ps1 -Stage shaders` from the GLSL')
        $headerLines.Add('// beside this file: SPIR-V declarations. Do not edit; change the')
        $headerLines.Add('// .vert / .frag / .comp and run it again (it needs glslc or glslangValidator).')
        $headerLines.Add('#pragma once')
        $headerLines.Add('')
        $headerLines.Add('#include <cstdint>')
        $headerLines.Add('')
        $headerLines.Add('// clang-format off')
        $headerLines.Add('namespace SpirV')
        $headerLines.Add('{')

        $sourceLines = [Collections.Generic.List[string]]::new()
        $sourceLines.Add('// Generated by `pwsh -File scripts/check.ps1 -Stage shaders` from the GLSL')
        $sourceLines.Add('// beside this file: SPIR-V, the code Vulkan reads. Do not edit; change the')
        $sourceLines.Add('// .vert / .frag / .comp and run it again (it needs glslc or glslangValidator).')
        $sourceLines.Add('#include "SpirV.h"')
        $sourceLines.Add('')
        $sourceLines.Add('// clang-format off')
        $sourceLines.Add('namespace SpirV')
        $sourceLines.Add('{')

        foreach ($source in Get-ShaderSources) {
            $builds = @(@{ Name = Get-ShaderName $source; Define = $null; Note = '' })
            foreach ($variant in @($ShaderVariants[$source.Name])) {
                if ($variant) { $builds += @{ Name = $variant.Name; Define = $variant.Define; Note = " -D$($variant.Define)" } }
            }
            foreach ($build in $builds) {
                $output = Join-Path $temporary "$($build.Name).spv"
                $defines = if ($build.Define) { @("-D$($build.Define)") } else { @() }
                if ($compiler.Name -like 'glslc*') {
                    Invoke-Native $compiler.Source (@('--target-env=vulkan1.3') + $defines + @('-o', $output, $source.FullName))
                } else {
                    Invoke-Native $compiler.Source (@('-V', '--target-env', 'vulkan1.3') + $defines + @('-o', $output, $source.FullName))
                }
                $bytes = [IO.File]::ReadAllBytes($output)
                $words = for ($i = 0; $i -lt $bytes.Length; $i += 4) {
                    '0x{0:x8}u' -f [BitConverter]::ToUInt32($bytes, $i)
                }
                $stamp = "// $($source.Name)$($build.Note) sha256 $(Get-ShaderHash $source)"
                $headerLines.Add($stamp)
                $headerLines.Add("extern const uint32_t $($build.Name)[$($words.Count)];")
                $sourceLines.Add($stamp)
                $sourceLines.Add("const uint32_t $($build.Name)[$($words.Count)] = {")
                for ($i = 0; $i -lt $words.Count; $i += 8) {
                    $last = [Math]::Min($i + 7, $words.Count - 1)
                    $sourceLines.Add('    ' + ($words[$i..$last] -join ', ') + ',')
                }
                $sourceLines.Add('};')
            }
        }
        $headerLines.Add('} // namespace SpirV')
        $headerLines.Add('// clang-format on')
        $sourceLines.Add('} // namespace SpirV')
        $sourceLines.Add('// clang-format on')
        Set-Content -LiteralPath $ShaderHeader -Value $headerLines -Encoding utf8NoBOM
        Set-Content -LiteralPath $ShaderSource -Value $sourceLines -Encoding utf8NoBOM
        Write-Host "Wrote $ShaderHeader and $ShaderSource with $($compiler.Name)"
    } finally { Remove-Item -LiteralPath $temporary -Recurse -Force }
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
    # (Windows-only parts of the program are added with target_sources.)
    $targets = [regex]::Matches(($windowsList -replace '(?m)#.*$', ''),
        '(?s)\b(?:add_(?:library|executable)|target_sources)\(\s*(?:Utilities|RollerCoastersCore|RollerCoasters|RollerCoastersFgSync)\s([^)]*)\)')
    foreach ($target in $targets) {
        foreach ($word in $target.Groups[1].Value -split '\s+') { $null = $listed.Add($word) }
    }
    $srcFiles = Get-ChildItem -Path src -Recurse -File | Where-Object { $_.Extension -in @('.cpp', '.h') }
    foreach ($file in $srcFiles | Where-Object { $_.Extension -ieq '.cpp' }) {
        $path = [IO.Path]::GetRelativePath($ProjectRoot, $file.FullName).Replace('\', '/')
        if (!$listed.Contains($path)) { $problems.Add("$path is not in a Windows target in CMakeLists.txt") }
    }
    # Headers are included by name alone (src/IncludeFolders.cmake), so every
    # code file sits in a folder and no two share a name, whatever its case
    # (Windows does not tell Track.h from Track.H).
    $code = Get-ChildItem -Path src -Recurse -File |
        Where-Object { $_.Extension -in @('.cpp', '.c', '.h', '.hpp') } | Sort-Object FullName
    $sourceRoot = Join-Path $ProjectRoot 'src'
    foreach ($file in $code | Where-Object { $_.DirectoryName -eq $sourceRoot }) {
        $problems.Add("src/$($file.Name) is directly in src/; put it in the folder it belongs to")
    }
    foreach ($group in $code | Group-Object Name | Where-Object { $_.Count -gt 1 }) {
        $paths = $group.Group | ForEach-Object { [IO.Path]::GetRelativePath($ProjectRoot, $_.FullName).Replace('\', '/') }
        $problems.Add("two files under src/ have the same name: $($paths -join ', ')")
    }
    # A saved world (WorldSave.h) is kept until one of the files that build it
    # is compiled again: each has a stamp of when it was, and buildStamps()
    # names them all. Every Land*.cpp and Sea*.cpp counts as one of them but
    # those listed here, which only show what is built (LandWorld.cpp puts its
    # own time in the key), so a new file fails until it has a stamp or a
    # place in this list.
    $showOnly = @('LandWorld.cpp', 'LandMesh.cpp', 'LandFluidMesh.cpp', 'LandMoving.cpp', 'LandSupports.cpp',
        'LandTextures.cpp', 'SeaMesh.cpp', 'SeaTextures.cpp', 'SeaLife.cpp', 'SeaCreatures.cpp')
    $stampLists = @{ Land = 'src/World/LandScenery.cpp'; Sea = 'src/World/SeaBuild.cpp' }
    $stamped = @{}
    foreach ($world in $stampLists.Keys) {
        $text = Get-Content -LiteralPath $stampLists[$world] -Raw
        $stamped[$world] = [regex]::Match($text, '(?s)std::string buildStamps\(\)\s*\{.*?\n\}').Value
    }
    foreach ($file in Get-ChildItem -Path src/World/*.cpp -File) {
        if ($file.Name -cnotmatch '^(Land|Sea)' -or $file.Name -cin $showOnly) { continue }
        $world = $Matches[1]
        $path = [IO.Path]::GetRelativePath($ProjectRoot, $file.FullName).Replace('\', '/')
        $stamp = [regex]::Match((Get-Content -LiteralPath $file.FullName -Raw),
            '(?m)^const char \*(\w+Stamp)\(\)\s*\{\s*return __DATE__ " " __TIME__;')
        if (!$stamp.Success) {
            $problems.Add("$path has no stamp (const char *...Stamp()) for the saved world's key; if it does not shape the world, list it in `$showOnly in scripts/check.ps1")
        } elseif ($stamped[$world] -cnotmatch "(?<!:)\b$($stamp.Groups[1].Value)\(\)") {
            $problems.Add("$($stamp.Groups[1].Value)() of $path is not in buildStamps() ($($stampLists[$world]))")
        }
    }
    # (The ride both worlds are carved round.)
    if (!$stamped['Sea'].Contains('GrandTour::buildStamp()')) {
        $problems.Add("GrandTour::buildStamp() of src/Track/GrandTour.cpp is not in buildStamps() ($($stampLists['Sea']))")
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
    # Git on Linux and macOS skips a hook that is not executable (Windows does
    # not look), and the hooks and CI run the shell scripts directly, so git
    # must record them as 100755. A file added on Windows gets 100644. The
    # index is read, not the disk: it is what the commit will hold.
    $entries = (& git ls-files -s -z -- .githooks '*.sh' | Out-String).Split([char] 0)
    if ($LASTEXITCODE -ne 0) { throw 'git ls-files failed' }
    foreach ($entry in $entries) {
        if ($entry.TrimEnd("`r", "`n") -notmatch '^(\d{6}) \S+ \d\t(.+)$') { continue }
        $mode, $path = $Matches[1], $Matches[2]
        if ($path -match '^(include|lib)/' -or $mode -eq '100755') { continue }
        $problems.Add("$path is mode $mode in git, not executable; run git update-index --chmod=+x $path")
    }
    # Keep source and test files from growing into monoliths: new files stay
    # within defaultMaxLines; existing larger files are ratcheted in
    # scripts/file-size-limits.json so they may only shrink.
    if (!(Test-Path -LiteralPath $FileSizeLimitsPath -PathType Leaf)) {
        $problems.Add("missing $FileSizeLimitsPath")
    } else {
        $limits = Get-Content -LiteralPath $FileSizeLimitsPath -Raw | ConvertFrom-Json -AsHashtable
        $defaultMax = [int] $limits['defaultMaxLines']
        $shrinkMargin = [int] $limits['shrinkMargin']
        $overrides = if ($limits['overrides']) { $limits['overrides'] } else { @{} }
        $seenSized = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        $sizedFiles = Get-ChildItem -Path src, tests -Recurse -File |
            Where-Object { $_.Extension -in @('.cpp', '.h') } | Sort-Object FullName
        foreach ($file in $sizedFiles) {
            $rel = [IO.Path]::GetRelativePath($ProjectRoot, $file.FullName).Replace('\', '/')
            if ($rel -eq $ShaderSource) { continue } # generated SPIR-V bytecode
            $null = $seenSized.Add($rel)
            $lineCount = [IO.File]::ReadAllLines($file.FullName).Length
            if ($overrides.ContainsKey($rel)) {
                $cap = [int] $overrides[$rel]
                if ($lineCount -gt $cap) {
                    $problems.Add("$rel has $lineCount lines, exceeding its ratchet limit of $cap in $FileSizeLimitsPath; split it instead of growing it")
                } elseif ($lineCount -le $defaultMax) {
                    $problems.Add("$rel is down to $lineCount lines (<= $defaultMax); remove it from $FileSizeLimitsPath")
                } elseif ($lineCount -le ($cap - $shrinkMargin)) {
                    $problems.Add("$rel shrank to $lineCount lines (ratchet limit $cap); lower its limit in $FileSizeLimitsPath to $lineCount")
                }
            } elseif ($lineCount -gt $defaultMax) {
                $problems.Add("$rel has $lineCount lines (limit $defaultMax); split it into smaller modules")
            }
        }
        foreach ($key in ($overrides.Keys | Sort-Object)) {
            if (!$seenSized.Contains($key)) {
                $problems.Add("$FileSizeLimitsPath lists $key, which does not exist; remove it")
            } elseif ([int] $overrides[$key] -le $defaultMax) {
                $problems.Add("$FileSizeLimitsPath lists $key with limit $($overrides[$key]) <= $defaultMax; remove it")
            }
        }
    }
    $spirvHeader = if (Test-Path -LiteralPath $ShaderHeader) { Get-Content -LiteralPath $ShaderHeader -Raw } else { '' }
    $spirvSource = if (Test-Path -LiteralPath $ShaderSource) { Get-Content -LiteralPath $ShaderSource -Raw } else { '' }
    foreach ($source in Get-ShaderSources) {
        $hash = Get-ShaderHash $source
        $notes = @('') + @($ShaderVariants[$source.Name] | Where-Object { $_ } | ForEach-Object { " -D$($_.Define)" })
        foreach ($note in $notes) {
            $stamp = "// $($source.Name)$note sha256 $hash"
            if (!$spirvHeader.Contains($stamp) -or !$spirvSource.Contains($stamp)) {
                $problems.Add("src/Render/shaders/$($source.Name)$note changed since $ShaderHeader / $ShaderSource were made; run pwsh -File scripts/check.ps1 -Stage shaders")
            }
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
    if ($Stage -eq 'shaders') {
        Update-Shaders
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
