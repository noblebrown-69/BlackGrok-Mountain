# Adds a Startup-folder shortcut that launches the BlackGrok Mountain watcher
# hidden at login. The watcher waits for Wow.exe; Ctrl+Shift+G shows or hides
# the HUD.
#
# Usage (PowerShell):
#   .\install-autostart-windows.ps1 -ExePath "C:\Tools\blackgrok-mountain.exe"
# Remove it with:
#   .\install-autostart-windows.ps1 -Remove

param(
    [string]$ExePath = (Join-Path $PSScriptRoot "blackgrok-mountain.exe"),
    [switch]$Remove
)

$startup = [Environment]::GetFolderPath("Startup")
$link = Join-Path $startup "BlackGrok Mountain watcher.lnk"

if ($Remove) {
    if (Test-Path $link) { Remove-Item $link; Write-Host "Removed $link" }
    else { Write-Host "No autostart shortcut found." }
    exit 0
}

if (-not (Test-Path $ExePath)) {
    Write-Error "blackgrok-mountain.exe not found at $ExePath. Pass -ExePath."
    exit 1
}

$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($link)
$shortcut.TargetPath = (Resolve-Path $ExePath).Path
$shortcut.Arguments = "--watch-wow"
$shortcut.WorkingDirectory = Split-Path (Resolve-Path $ExePath).Path
$shortcut.WindowStyle = 7
$shortcut.Description = "BlackGrok Mountain HUD watcher"
$shortcut.Save()
Write-Host "Created $link"
