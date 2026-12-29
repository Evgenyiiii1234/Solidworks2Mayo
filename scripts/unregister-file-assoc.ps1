#Requires -Version 7.0
<#
.SYNOPSIS
    Remove Windows Explorer context menu and file associations registered for
    Solidworks2Mayo under HKCU (no Administrator privileges required).

.DESCRIPTION
    Cleanly removes registry keys created by scripts\register-file-assoc.ps1.
    Only clears HKCU:\Software\Classes\<ext> default ProgID if it currently
    points to Solidworks2Mayo.CADFile.

.PARAMETER Extensions
    File extensions to unregister. Defaults to:
    .step, .stp, .iges, .igs, .brep, .stl

.EXAMPLE
    pwsh -NoProfile -File scripts\unregister-file-assoc.ps1
#>
[CmdletBinding()]
param(
    [string[]]$Extensions = @('.step', '.stp', '.iges', '.igs', '.brep', '.stl')
)

$ErrorActionPreference = 'Stop'

if (-not $IsWindows) {
    throw 'This script only supports Windows.'
}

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

function Remove-EmptyRegistryKey {
    param([Parameter(Mandatory)][string]$SubKeyPath)
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($SubKeyPath, $false)
    if ($null -eq $key) { return }
    try {
        $isEmpty = ($key.SubKeyCount -eq 0) -and ($key.ValueCount -eq 0)
    }
    finally {
        $key.Close()
    }
    if ($isEmpty) {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey($SubKeyPath, $false)
    }
}

$removedItems = [System.Collections.Generic.List[string]]::new()

# 1. Remove per-extension context menu, OpenWithProgids entry, and owned default ProgID
foreach ($ext in $normalizedExts) {
    $shellVerbKey = "HKCU:\Software\Classes\SystemFileAssociations\$ext\shell\Solidworks2Mayo"
    if (Test-Path -LiteralPath $shellVerbKey) {
        Remove-Item -LiteralPath $shellVerbKey -Recurse -Force
        $removedItems.Add("SystemFileAssociations\$ext\shell\Solidworks2Mayo")
        Remove-EmptyRegistryKey -SubKeyPath "Software\Classes\SystemFileAssociations\$ext\shell"
        Remove-EmptyRegistryKey -SubKeyPath "Software\Classes\SystemFileAssociations\$ext"
    }

    $openWithSubKey = "Software\Classes\$ext\OpenWithProgids"
    $openWithKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($openWithSubKey, $true)
    if ($null -ne $openWithKey) {
        try {
            if ($null -ne $openWithKey.GetValue($progId, $null)) {
                $openWithKey.DeleteValue($progId, $false)
                $removedItems.Add("$ext\OpenWithProgids\$progId")
            }
        }
        finally {
            $openWithKey.Close()
        }
        Remove-EmptyRegistryKey -SubKeyPath $openWithSubKey
    }

    $extSubKey = "Software\Classes\$ext"
    $extKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($extSubKey, $true)
    if ($null -ne $extKey) {
        try {
            $currentDefault = $extKey.GetValue('', $null)
            if ($currentDefault -eq $progId) {
                $extKey.DeleteValue('', $false)
                $removedItems.Add("$ext (Default -> $progId)")
            }
        }
        finally {
            $extKey.Close()
        }
        Remove-EmptyRegistryKey -SubKeyPath $extSubKey
    }
}

# 2. Remove Applications\Solidworks2Mayo.exe and Solidworks2Mayo.CADFile ProgID
$appBaseKey = "HKCU:\Software\Classes\Applications\$appRegName"
if (Test-Path -LiteralPath $appBaseKey) {
    Remove-Item -LiteralPath $appBaseKey -Recurse -Force
    $removedItems.Add("Applications\$appRegName")
}

$progIdKey = "HKCU:\Software\Classes\$progId"
if (Test-Path -LiteralPath $progIdKey) {
    Remove-Item -LiteralPath $progIdKey -Recurse -Force
    $removedItems.Add($progId)
}

# 3. Notify Windows Shell to refresh Explorer immediately
if (-not ('Solidworks2Mayo.ShellNotify' -as [type])) {
    Add-Type -Namespace 'Solidworks2Mayo' -Name 'ShellNotify' -MemberDefinition @'
        [System.Runtime.InteropServices.DllImport("shell32.dll", SetLastError = true)]
        public static extern void SHChangeNotify(uint wEventId, uint uFlags, System.IntPtr dwItem1, System.IntPtr dwItem2);
'@
}
[Solidworks2Mayo.ShellNotify]::SHChangeNotify(0x08000000, 0x0000, [System.IntPtr]::Zero, [System.IntPtr]::Zero)

if ($removedItems.Count -gt 0) {
    Write-Host "Removed Solidworks2Mayo HKCU file associations ($($removedItems.Count) entries)."
}
else {
    Write-Host 'No Solidworks2Mayo HKCU file associations were found.'
}
