param(
    [Parameter(Position = 0)]
    [ValidateSet('configure', 'build', 'test', 'validate', 'all')]
    [string]$Command = 'all',
    [ValidateSet('Debug', 'Release')]
    [string]$Config = 'Release'
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$buildDir = Join-Path $root 'build'

function Find-CMake {
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        $c = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
        if (Test-Path $c) { return $c }
    }
    throw 'cmake not found (neither on PATH nor in Visual Studio).'
}

$cmake = Find-CMake
$ctest = Join-Path (Split-Path $cmake) 'ctest.exe'

function Invoke-Checked([string]$what, [scriptblock]$block) {
    & $block
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)" }
}

$preset = "windows-$($Config.ToLower())"

function Do-Configure { Invoke-Checked 'configure' { & $cmake -S $root --preset windows-x64 } }
function Do-Build {
    if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) { Do-Configure }
    Invoke-Checked 'build' { & $cmake --build --preset $preset --parallel }
}
function Do-Test {
    # Lokal wird das CPU-Budget (1 s fuer 10 s Audio, nur Release) erzwungen. Auf geteilten CI-Runnern ist
    # die Wanduhr-Messung nicht verlaesslich: dort setzt build.ps1 die Variable nicht (die CI misst das
    # Budget in einem eigenen, nicht blockierenden Schritt).
    $previous = $env:DD_CPU_BUDGET
    if ($env:GITHUB_ACTIONS -ne 'true') { $env:DD_CPU_BUDGET = '1' }
    try { Invoke-Checked 'test' { & $ctest --preset $preset } }
    finally { $env:DD_CPU_BUDGET = $previous }
}

function Do-Validate {
    $pluginval = Join-Path $root 'tools\bin\pluginval.exe'
    if (-not (Test-Path $pluginval)) {
        throw "validate needs pluginval at '$pluginval' (git-ignored). Download pluginval.exe from https://github.com/Tracktion/pluginval/releases and place it there."
    }
    $bundle = Join-Path $buildDir "plugin\Dubgedrifted_artefacts\$Config\VST3\Dubgedrifted.vst3"
    Do-Build  # incremental; keeps the validated bundle current
    if (-not (Test-Path $bundle)) { throw "Plugin bundle not found after build: $bundle" }
    $vDir = Join-Path $buildDir 'vst3validator'
    Push-Location (Join-Path $root 'tools\vst3validator')
    try {
        Invoke-Checked 'validator configure' { & $cmake --preset validator-windows }
        Invoke-Checked 'validator build' { & $cmake --build --preset validator-windows --parallel }
    } finally { Pop-Location }
    $validator = Get-ChildItem -Path $vDir -Recurse -Filter 'validator.exe' | Select-Object -First 1
    if (-not $validator) { throw "validator.exe not found under $vDir after building tools/vst3validator." }
    Invoke-Checked 'VST3 validator' { & $validator.FullName $bundle }
    Invoke-Checked 'pluginval' { & $pluginval --strictness-level 5 --validate-in-process --validate $bundle }
}

switch ($Command) {
    'configure' { Do-Configure }
    'build'     { Do-Build }
    'test'      { Do-Build; Do-Test }
    'validate'  { Do-Validate }
    'all'       { Do-Configure; Do-Build; Do-Test }
}
