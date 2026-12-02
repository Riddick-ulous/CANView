param([ValidateSet("Release", "Debug")][string]$Configuration = "Release")
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
$savedPath = $env:Path
try {
    $locator = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $locator)) { throw 'MSVC C++ Build Tools and Windows SDK are required' }
    $installation = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$installation) { throw 'Install the Visual Studio Desktop development with C++ workload' }
    $setup = Join-Path $installation 'VC\Auxiliary\Build\vcvars64.bat'
    # Keep unrelated quoting and parentheses in inherited PATH away from vcvars64.bat.
    $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
    $vars = cmd.exe /d /c ('call "' + $setup + '" >nul && set')
    if ($LASTEXITCODE) { throw 'Could not load the MSVC x64 environment' }
    foreach ($line in $vars) {
        if ($line -match '^(INCLUDE|LIB|LIBPATH|VCToolsInstallDir)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    $bin = Join-Path $env:VCToolsInstallDir 'bin\Hostx64\x64'
    $env:Path = "$bin;$savedPath"
    New-Item -ItemType Directory -Force build | Out-Null
    $mode = if ($Configuration -eq 'Debug') { '/Od' } else { '/O2' }
    $compilerArgs = @(
        '/nologo', '/std:c++20', '/utf-8', '/EHsc', '/permissive-', '/W4', $mode, '/MT',
        '/DWIN32_LEAN_AND_MEAN', '/DNOMINMAX', '/Febuild\canview-core.exe', '/Fobuild\',
        'core\main.cpp', 'core\bridge.cpp', 'core\dbc.cpp', 'core\engine.cpp', 'core\panel.cpp',
        '/link', 'windowsapp.lib', 'advapi32.lib', 'bcrypt.lib'
    )
    & (Join-Path $bin cl.exe) @compilerArgs
    exit $LASTEXITCODE
} finally {
    $env:Path = $savedPath
    Pop-Location
}
