#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$BuildDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'build'),
    [string]$RuntimeSourceDir = '',
    [string]$QtDir = '',
    [string]$OcctRoot = '',
    [string]$AssimpDir = '',
    [string]$OutputDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'dist'),
    [string]$VersionTag = 'v1.2.0'
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path $PSScriptRoot -Parent
$stageName = "Solidworks2Mayo-$VersionTag-win64-portable"
$stageDir = Join-Path $OutputDir $stageName
$zipPath = Join-Path $OutputDir "$stageName.zip"
$shaPath = "$zipPath.sha256"

if (Test-Path -LiteralPath $stageDir) { Remove-Item -LiteralPath $stageDir -Recurse -Force }
if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
if (Test-Path -LiteralPath $shaPath) { Remove-Item -LiteralPath $shaPath -Force }

New-Item -ItemType Directory -Path $stageDir -Force | Out-Null

# 1. Copy freshly built executables
foreach ($exe in @('mayo.exe', 'mayo-conv.exe')) {
    $src = Join-Path $BuildDir $exe
    if (-not (Test-Path -LiteralPath $src)) {
        throw "Built binary not found: $src"
    }
    Copy-Item -LiteralPath $src -Destination $stageDir -Force
}

# 2. Copy Release runtime DLLs, QtPlugins, OpenCascade resources, qt.conf & opencascade.conf
if ($RuntimeSourceDir -and (Test-Path -LiteralPath $RuntimeSourceDir)) {
    Write-Host "Copying verified Release runtime from: $RuntimeSourceDir"
    Get-ChildItem -LiteralPath $RuntimeSourceDir -File -Filter '*.dll' | Where-Object {
        $_.Name -notmatch '(?i)(^Qt5\w+d\.dll$|_debug\.dll$|^ucrtbased\.dll$|140(?:_\d+)?d\.dll$)'
    } | Copy-Item -Destination $stageDir -Force

    foreach ($cfg in @('qt.conf', 'opencascade.conf')) {
        $p = Join-Path $RuntimeSourceDir $cfg
        if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination $stageDir -Force }
    }
    foreach ($sub in @('QtPlugins', 'OpenCascade')) {
        $p = Join-Path $RuntimeSourceDir $sub
        if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination $stageDir -Recurse -Force }
    }
}
else {
    # Assemble from QtDir + OcctRoot + AssimpDir (CI / fresh build machine mode)
    if (-not $QtDir -or -not (Test-Path -LiteralPath $QtDir)) {
        throw "Provide either -RuntimeSourceDir or valid -QtDir, -OcctRoot, -AssimpDir."
    }

    # Qt5 Release DLLs & minimal plugins
    foreach ($dll in @('Qt5Core.dll', 'Qt5Gui.dll', 'Qt5Widgets.dll', 'Qt5Svg.dll', 'Qt5WinExtras.dll')) {
        $p = Join-Path $QtDir "bin\$dll"
        if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination $stageDir -Force }
    }

    $pluginSpecs = @(
        @{ Sub = 'platforms'; Files = @('qwindows.dll') },
        @{ Sub = 'iconengines'; Files = @('qsvgicon.dll') },
        @{ Sub = 'imageformats'; Files = @('qsvg.dll', 'qjpeg.dll', 'qico.dll', 'qgif.dll') }
    )
    foreach ($ps in $pluginSpecs) {
        $dstSub = Join-Path $stageDir "QtPlugins\$($ps.Sub)"
        New-Item -ItemType Directory -Path $dstSub -Force | Out-Null
        foreach ($f in $ps.Files) {
            $srcP = Join-Path $QtDir "plugins\$($ps.Sub)\$f"
            if (Test-Path -LiteralPath $srcP) { Copy-Item -LiteralPath $srcP -Destination $dstSub -Force }
        }
    }

    # qt.conf
    Set-Content -LiteralPath (Join-Path $stageDir 'qt.conf') -Value "[Paths]`r`nPrefix = .`r`nPlugins = QtPlugins`r`n" -Encoding Ascii -NoNewline

    # Copy MSVC C++ Release redistributable DLLs if available on CI/dev host
    if ($env:VCToolsRedistDir -and (Test-Path -LiteralPath $env:VCToolsRedistDir)) {
        $crtDir = Get-ChildItem -LiteralPath (Join-Path $env:VCToolsRedistDir 'x64') -Directory -Filter 'Microsoft.VC*.CRT' -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($crtDir) {
            Get-ChildItem -LiteralPath $crtDir.FullName -File -Filter '*.dll' | Copy-Item -Destination $stageDir -Force
        }
    }

    # OpenCASCADE DLLs & 3rdparty Release DLLs
    if ($OcctRoot -and (Test-Path -LiteralPath $OcctRoot)) {
        $occtSub = Get-ChildItem -LiteralPath $OcctRoot -Directory -Filter 'opencascade-*' | Select-Object -First 1
        if ($occtSub) {
            $occtBin = Join-Path $occtSub.FullName 'win64\vc14\bin'
            if (Test-Path -LiteralPath $occtBin) {
                Get-ChildItem -LiteralPath $occtBin -File -Filter '*.dll' | Copy-Item -Destination $stageDir -Force
            }
            $occtSrc = Join-Path $occtSub.FullName 'src'
            if (Test-Path -LiteralPath $occtSrc) {
                $dstOcct = Join-Path $stageDir 'OpenCascade'
                New-Item -ItemType Directory -Path $dstOcct -Force | Out-Null
                foreach ($resDir in @('Shaders', 'SHMessage', 'StdResource', 'Textures', 'TObj', 'UnitsAPI', 'XmlOcafResource', 'XRResources', 'XSMessage', 'XSTEPResource')) {
                    $rp = Join-Path $occtSrc $resDir
                    if (Test-Path -LiteralPath $rp) { Copy-Item -LiteralPath $rp -Destination $dstOcct -Recurse -Force }
                }
            }
        }
        $tpDir = Join-Path $OcctRoot '3rdparty-vc14-64'
        if (Test-Path -LiteralPath $tpDir) {
            Get-ChildItem -LiteralPath $tpDir -Recurse -File -Filter '*.dll' | Where-Object {
                $_.DirectoryName -match '(?i)\\bin($|\\win64)$' -and
                $_.DirectoryName -notmatch '(?i)\\debug\\' -and
                $_.Name -notmatch '(?i)(_debug\.dll$|140(?:_\d+)?d\.dll$)'
            } | Copy-Item -Destination $stageDir -Force
        }
    }

    # Assimp Release DLL
    if ($AssimpDir -and (Test-Path -LiteralPath $AssimpDir)) {
        Get-ChildItem -LiteralPath (Join-Path $AssimpDir 'bin') -File -Filter 'assimp*.dll' -ErrorAction SilentlyContinue |
            Copy-Item -Destination $stageDir -Force
    }

    # opencascade.conf
    $occConf = @"
[General]
CSF_ShadersDirectory=OpenCascade/Shaders
CSF_SHMessage=OpenCascade/SHMessage
CSF_XSMessage=OpenCascade/XSMessage
CSF_MDTVTexturesDirectory=OpenCascade/Textures
CSF_StdResource=OpenCascade/StdResource
CSF_StandardDefaults=OpenCascade/StdResource
CSF_StandardLiteDefaults=OpenCascade/StdResource
CSF_XCAFDefaults=OpenCascade/StdResource
CSF_PluginDefaults=OpenCascade/StdResource
CSF_TObjMessage=OpenCascade/TObj
CSF_UnitsLexicon=OpenCascade/UnitsAPI/Lexi_Expr.dat
CSF_UnitsDefinition=OpenCascade/UnitsAPI/Units.dat
CSF_XmlOcafResource=OpenCascade/XmlOcafResource
CSF_IGESDefaults=OpenCascade/XSTEPResource
CSF_STEPDefaults=OpenCascade/XSTEPResource
"@
    Set-Content -LiteralPath (Join-Path $stageDir 'opencascade.conf') -Value $occConf -Encoding Ascii
}

# 3. Include license, changelog, bilingual README docs & file association scripts
foreach ($doc in @('LICENSE.txt', 'CHANGELOG.md', 'README.md', 'README_en.md')) {
    $dp = Join-Path $repoRoot $doc
    if (Test-Path -LiteralPath $dp) { Copy-Item -LiteralPath $dp -Destination $stageDir -Force }
}

$stageScriptsDir = Join-Path $stageDir 'scripts'
New-Item -ItemType Directory -Path $stageScriptsDir -Force | Out-Null
foreach ($scriptName in @('register-file-assoc.ps1', 'unregister-file-assoc.ps1')) {
    $sp = Join-Path $PSScriptRoot $scriptName
    if (Test-Path -LiteralPath $sp) { Copy-Item -LiteralPath $sp -Destination $stageScriptsDir -Force }
}

# 4. Create ZIP archive & SHA256 checksum
Compress-Archive -Path $stageDir -DestinationPath $zipPath -CompressionLevel Optimal
$hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath $shaPath -Value "$hash  $(Split-Path $zipPath -Leaf)" -Encoding Ascii

# Clean staging folder
Remove-Item -LiteralPath $stageDir -Recurse -Force

$zipSizeMb = [Math]::Round((Get-Item -LiteralPath $zipPath).Length / 1MB, 2)
Write-Host "Packaged portable archive: $zipPath ($zipSizeMb MB)"
Write-Host "SHA256: $hash"
