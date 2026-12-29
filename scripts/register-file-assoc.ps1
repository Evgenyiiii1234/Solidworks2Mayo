#Requires -Version 7.0
<#
.SYNOPSIS
    Register Windows Explorer context menu and optional default file associations
    for Solidworks2Mayo under HKCU (no Administrator privileges required).

.DESCRIPTION
    Writes per-user registry entries under HKCU:\Software\Classes so Windows
    Explorer displays "Open with Solidworks2Mayo" in the right-click menu and
    Open With dialog for CAD file extensions. Optionally assigns the
    Solidworks2Mayo.CADFile ProgID as the per-user default open handler.

.PARAMETER MayoExePath
    Path to mayo.exe. Defaults to ..\mayo.exe relative to this script, falling
    back to .\mayo.exe in the same directory.

.PARAMETER SetDefaultOpen
    Also bind HKCU:\Software\Classes\<ext> default value to
    Solidworks2Mayo.CADFile so double-clicking opens the file in Solidworks2Mayo.

.PARAMETER Extensions
    File extensions to register. Defaults to:
    .step, .stp, .iges, .igs, .brep, .stl

.EXAMPLE
    pwsh -NoProfile -File scripts\register-file-assoc.ps1

.EXAMPLE
    pwsh -NoProfile -File scripts\register-file-assoc.ps1 -SetDefaultOpen
#>
[CmdletBinding()]
param(
    [string]$MayoExePath = '',
    [switch]$SetDefaultOpen,
    [string[]]$Extensions = @('.step', '.stp', '.iges', '.igs', '.brep', '.stl')
)

$ErrorActionPreference = 'Stop'

if (-not $IsWindows) {
    throw 'This script only supports Windows.'
}

# Resolve mayo.exe path without any hardcoded user paths
if ([string]::IsNullOrWhiteSpace($MayoExePath)) {
    $parentCandidate = Join-Path (Split-Path $PSScriptRoot -Parent) 'mayo.exe'
    $localCandidate = Join-Path $PSScriptRoot 'mayo.exe'
    if (Test-Path -LiteralPath $parentCandidate -PathType Leaf) {
        $MayoExePath = $parentCandidate
    }
    elseif (Test-Path -LiteralPath $localCandidate -PathType Leaf) {
        $MayoExePath = $localCandidate
    }
    else {
        throw "Could not locate mayo.exe at '$parentCandidate' or '$localCandidate'. Pass -MayoExePath explicitly."
    }
}

if (-not (Test-Path -LiteralPath $MayoExePath -PathType Leaf)) {
    throw "mayo.exe not found: $MayoExePath"
}

$resolvedExe = (Resolve-Path -LiteralPath $MayoExePath).Path
$iconValue = "`"$resolvedExe`",0"
$commandValue = "`"$resolvedExe`" `"%1`""
$menuLabel = 'Open with Solidworks2Mayo'
$progId = 'Solidworks2Mayo.CADFile'
$appRegName = 'Solidworks2Mayo.exe'

# Normalize and validate extensions
$normalizedExts = [System.Collections.Generic.List[string]]::new()
$seen = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
foreach ($rawExt in $Extensions) {
    $ext = $rawExt.Trim().ToLowerInvariant()
    if ([string]::IsNullOrEmpty($ext)) { continue }
    if (-not $ext.StartsWith('.')) { $ext = ".$ext" }
    if ($ext -notmatch '^\.[a-z0-9]+$') {
        throw "Invalid file extension: '$rawExt'"
    }
    if ($seen.Add($ext)) {
        $normalizedExts.Add($ext)
    }
}

if ($normalizedExts.Count -eq 0) {
    throw 'No valid file extensions were specified.'
}

function Set-RegistryDefaultValue {
    param(
        [Parameter(Mandatory)][string]$KeyPath,
        [Parameter(Mandatory)][string]$Value
    )
    if (-not (Test-Path -LiteralPath $KeyPath)) {
        New-Item -Path $KeyPath -Force | Out-Null
    }
    Set-ItemProperty -LiteralPath $KeyPath -Name '(Default)' -Value $Value -Type String
}

# 1. Register application entry under HKCU:\Software\Classes\Applications\Solidworks2Mayo.exe
$appBaseKey = "HKCU:\Software\Classes\Applications\$appRegName"
if (-not (Test-Path -LiteralPath $appBaseKey)) {
    New-Item -Path $appBaseKey -Force | Out-Null
}
Set-ItemProperty -LiteralPath $appBaseKey -Name 'FriendlyAppName' -Value 'Solidworks2Mayo' -Type String
Set-RegistryDefaultValue -KeyPath "$appBaseKey\DefaultIcon" -Value $iconValue
Set-RegistryDefaultValue -KeyPath "$appBaseKey\shell\open" -Value $menuLabel
Set-ItemProperty -LiteralPath "$appBaseKey\shell\open" -Name 'Icon' -Value $iconValue -Type String
Set-RegistryDefaultValue -KeyPath "$appBaseKey\shell\open\command" -Value $commandValue

$supportedTypesKey = "$appBaseKey\SupportedTypes"
if (-not (Test-Path -LiteralPath $supportedTypesKey)) {
    New-Item -Path $supportedTypesKey -Force | Out-Null
}
foreach ($ext in $normalizedExts) {
    Set-ItemProperty -LiteralPath $supportedTypesKey -Name $ext -Value '' -Type String
}

# 2. Register shared ProgID under HKCU:\Software\Classes\Solidworks2Mayo.CADFile
$progIdKey = "HKCU:\Software\Classes\$progId"
Set-RegistryDefaultValue -KeyPath $progIdKey -Value 'Solidworks2Mayo CAD Document'
Set-ItemProperty -LiteralPath $progIdKey -Name 'FriendlyTypeName' -Value 'Solidworks2Mayo CAD Document' -Type String
Set-RegistryDefaultValue -KeyPath "$progIdKey\DefaultIcon" -Value $iconValue
Set-RegistryDefaultValue -KeyPath "$progIdKey\shell\open" -Value $menuLabel
Set-ItemProperty -LiteralPath "$progIdKey\shell\open" -Name 'Icon' -Value $iconValue -Type String
Set-RegistryDefaultValue -KeyPath "$progIdKey\shell\open\command" -Value $commandValue

# 3. Register per-extension right-click context menu, OpenWithProgids, and optional default ProgID
foreach ($ext in $normalizedExts) {
    $shellVerbKey = "HKCU:\Software\Classes\SystemFileAssociations\$ext\shell\Solidworks2Mayo"
    Set-RegistryDefaultValue -KeyPath $shellVerbKey -Value $menuLabel
    Set-ItemProperty -LiteralPath $shellVerbKey -Name 'Icon' -Value $iconValue -Type String
    Set-RegistryDefaultValue -KeyPath "$shellVerbKey\command" -Value $commandValue

    $openWithProgidsKey = "HKCU:\Software\Classes\$ext\OpenWithProgids"
    if (-not (Test-Path -LiteralPath $openWithProgidsKey)) {
        New-Item -Path $openWithProgidsKey -Force | Out-Null
    }
    Set-ItemProperty -LiteralPath $openWithProgidsKey -Name $progId -Value '' -Type String

    if ($SetDefaultOpen) {
        Set-RegistryDefaultValue -KeyPath "HKCU:\Software\Classes\$ext" -Value $progId
    }
}

# 4. Notify Windows Shell so Explorer refreshes context menus and icons immediately
if (-not ('Solidworks2Mayo.ShellNotify' -as [type])) {
    Add-Type -Namespace 'Solidworks2Mayo' -Name 'ShellNotify' -MemberDefinition @'
        [System.Runtime.InteropServices.DllImport("shell32.dll", SetLastError = true)]
        public static extern void SHChangeNotify(uint wEventId, uint uFlags, System.IntPtr dwItem1, System.IntPtr dwItem2);
'@
}
[Solidworks2Mayo.ShellNotify]::SHChangeNotify(0x08000000, 0x0000, [System.IntPtr]::Zero, [System.IntPtr]::Zero)

Write-Host "Registered Solidworks2Mayo Explorer context menu (HKCU) for: $($normalizedExts -join ', ')"
Write-Host "Executable: $resolvedExe"
if ($SetDefaultOpen) {
    Write-Host "Default open ProgID ($progId) bound under HKCU:\Software\Classes."
    Write-Host 'Note: On Windows 10/11, if another app was previously set via Settings/UserChoice, pick Solidworks2Mayo once in "Open with -> Always".'
}
