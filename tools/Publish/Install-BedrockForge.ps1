<#
.SYNOPSIS
  One-step installer for Bedrock Forge (the client mod, Renderer Foundation and their packs).
.DESCRIPTION
  Run "Install Bedrock Forge.bat" from the unzipped release folder (it starts this script).
  What it does:
   - finds your LeviLauncher instance of the game version this build was made for (asks if there are several)
   - checks LeviLamina is installed there and that the game is closed
   - MOVES anything it replaces to <instance>\_BedrockForge_backups\<date-time>\ (nothing is deleted)
   - copies mods\BedrockForgeCore and mods\RendererFoundation (your settings and loadouts are kept)
   - copies the resource / behavior packs into the game's pack folders
  -Uninstall moves Bedrock Forge out again (into the same backup folder). Your worlds are never touched.
.EXAMPLE
  .\Install-BedrockForge.ps1
  .\Install-BedrockForge.ps1 -Instance "1.26.51.01"
  .\Install-BedrockForge.ps1 -Uninstall
#>
param(
  [string]$Source = $PSScriptRoot,                 # the unzipped release folder (holds mods\ and packs\)
  [string]$Instance = "",                          # LeviLauncher instance name; found (or asked) when omitted
  [string]$GameVersion = "1.26.51",                # the game version this build was made for
  [switch]$Uninstall,
  [switch]$NoPause
)
$ErrorActionPreference = "Stop"
function Done($code) { if (-not $NoPause) { Read-Host "`nPress Enter to close" | Out-Null }; exit $code }
function Fail($msg) { Write-Host "`nNOT INSTALLED: $msg" -ForegroundColor Red; Done 1 }
function Step($msg) { Write-Host "  $msg" }

Write-Host "Bedrock Forge installer" -ForegroundColor Cyan

# ---- the payload ----
$mods = @("BedrockForgeCore", "RendererFoundation")
if (-not $Uninstall) {
  foreach ($m in $mods) {
    if (-not (Test-Path (Join-Path $Source "mods\$m\$m.dll"))) { Fail "mods\$m\$m.dll is missing next to this script. Unzip the whole release folder first, then run the .bat inside it." }
  }
}

# ---- the LeviLauncher instance ----
$llRoot = Join-Path $env:APPDATA "levilauncher.exe"
$baseRoot = $llRoot
$cfg = Join-Path $llRoot "config.json"
if (Test-Path $cfg) { try { $c = Get-Content $cfg -Raw | ConvertFrom-Json; if ($c.base_root) { $baseRoot = $c.base_root } } catch {} }
$versionsDir = Join-Path $baseRoot "versions"
if (-not (Test-Path $versionsDir)) { Fail "LeviLauncher was not found ($versionsDir). Install LeviLauncher, add Minecraft $GameVersion in it, install LeviLamina from its Mods page, then run this again." }
$instances = @(Get-ChildItem $versionsDir -Directory | ForEach-Object {
  $meta = Join-Path $_.FullName "version.json"
  if (Test-Path $meta) {
    try {
      $m = Get-Content $meta -Raw | ConvertFrom-Json
      [pscustomobject]@{ Name = $_.Name; Dir = $_.FullName; Game = [string]$m.gameVersion; Isolated = [bool]$m.enableIsolation; Type = [string]$m.type; Pkg = [string]$m.packageType }
    } catch {}
  }
})
$fit = @($instances | Where-Object { $_.Game -like "$GameVersion*" -and $_.Pkg -ne "uwp" })
if ($Instance) { $inst = $instances | Where-Object { $_.Name -eq $Instance } | Select-Object -First 1; if (-not $inst) { Fail "There is no LeviLauncher instance called '$Instance'." } }
elseif ($fit.Count -eq 1) { $inst = $fit[0] }
elseif ($fit.Count -gt 1) {
  Write-Host "`nSeveral instances run Minecraft ${GameVersion}:"
  for ($i = 0; $i -lt $fit.Count; $i++) { Write-Host ("  [{0}] {1}" -f ($i + 1), $fit[$i].Name) }
  $n = 0
  while ($n -lt 1 -or $n -gt $fit.Count) { [void][int]::TryParse((Read-Host "Type the number of the one to install into"), [ref]$n) }
  $inst = $fit[$n - 1]
} else {
  $have = ($instances | ForEach-Object { "$($_.Name) ($($_.Game))" }) -join ", "
  Fail "This build is made for Minecraft $GameVersion and no LeviLauncher instance has that version. Found: $have. Add version $GameVersion in LeviLauncher (do not update it afterwards), then run this again."
}
if (-not ($inst.Game -like "$GameVersion*")) { Fail "'$($inst.Name)' is Minecraft $($inst.Game); this build only works on $GameVersion." }
if ($inst.Pkg -eq "uwp") { Fail "'$($inst.Name)' is a UWP install; Bedrock Forge needs a GDK instance (the normal kind in current LeviLauncher)." }
$modsDir = Join-Path $inst.Dir "mods"
if (-not (Test-Path (Join-Path $modsDir "LeviLamina"))) { Fail "LeviLamina is not installed in '$($inst.Name)'. Open LeviLauncher, pick this version, install LeviLamina from the Mods page, then run this again." }
$running = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($inst.Dir, [System.StringComparison]::OrdinalIgnoreCase) })
if ($running.Count) { Fail "Minecraft is running from this instance. Close the game, then run this again." }

$gameDir = if ($inst.Type -eq "preview") { "Minecraft Bedrock Preview" } else { "Minecraft Bedrock" }
$userRoot = if ($inst.Isolated) { Join-Path $inst.Dir $gameDir } else { Join-Path $env:APPDATA $gameDir }
$comMojang = Join-Path $userRoot "Users\Shared\games\com.mojang"
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$backup = Join-Path $inst.Dir "_BedrockForge_backups\$stamp"
Write-Host "`nInstance: $($inst.Name)  (Minecraft $($inst.Game))"
Write-Host "Backups:  $backup"

function Set-Aside($path) {   # move, never delete
  if (-not (Test-Path $path)) { return $null }
  $rel = $path.Substring($inst.Dir.Length).TrimStart('\') -replace '[\\:]', '_'
  if (-not $path.StartsWith($inst.Dir, [System.StringComparison]::OrdinalIgnoreCase)) { $rel = "packs_" + (Split-Path $path -Leaf) }
  New-Item -ItemType Directory -Force -Path $backup | Out-Null
  $to = Join-Path $backup $rel
  try { Move-Item -LiteralPath $path -Destination $to } catch { Copy-Item -LiteralPath $path -Destination $to -Recurse; Remove-Item -LiteralPath $path -Recurse -Force }
  return $to
}
function Install-Folder($src, $dst, [string[]]$keep = @()) {
  $old = Set-Aside $dst
  New-Item -ItemType Directory -Force -Path (Split-Path $dst -Parent) | Out-Null
  Copy-Item -LiteralPath $src -Destination $dst -Recurse
  if ($old) {
    foreach ($k in $keep) {   # the player's own files come back on top of the new ones
      $was = Join-Path $old $k
      if (Test-Path $was) { Copy-Item -Path (Join-Path $was '*') -Destination (New-Item -ItemType Directory -Force -Path (Join-Path $dst $k)).FullName -Recurse -Force; Step "kept your $(Split-Path $dst -Leaf)\$k" }
    }
  }
}
$packKinds = @(@{ From = "packs\resource"; To = "resource_packs" }, @{ From = "packs\behavior"; To = "behavior_packs" })

if ($Uninstall) {
  Write-Host "`nRemoving Bedrock Forge..." -ForegroundColor Cyan
  $listFile = Join-Path $modsDir "BedrockForgeCore\installed_packs.txt"
  $packs = if (Test-Path $listFile) { @(Get-Content $listFile | Where-Object { $_ }) } else { @() }   # read before the mod folder moves
  foreach ($m in $mods) { if (Set-Aside (Join-Path $modsDir $m)) { Step "moved out mods\$m" } }
  foreach ($line in $packs) { if (Set-Aside (Join-Path $comMojang $line)) { Step "moved out $line" } }
  Write-Host "`nBedrock Forge is out of '$($inst.Name)'. Everything is in $backup (delete it when you are sure)." -ForegroundColor Green
  Done 0
}

Write-Host "`nInstalling..." -ForegroundColor Cyan
Install-Folder (Join-Path $Source "mods\BedrockForgeCore") (Join-Path $modsDir "BedrockForgeCore") @("config", "loadouts")
Step "mods\BedrockForgeCore"
Install-Folder (Join-Path $Source "mods\RendererFoundation") (Join-Path $modsDir "RendererFoundation") @("config")
Step "mods\RendererFoundation"
$installed = @()
foreach ($k in $packKinds) {
  $from = Join-Path $Source $k.From
  if (-not (Test-Path $from)) { continue }
  foreach ($p in Get-ChildItem $from -Directory) {
    Install-Folder $p.FullName (Join-Path $comMojang "$($k.To)\$($p.Name)")
    $installed += "$($k.To)\$($p.Name)"
    Step "$($k.To)\$($p.Name)"
  }
}
$installed | Out-File (Join-Path $modsDir "BedrockForgeCore\installed_packs.txt") -Encoding utf8
$ver = try { (Get-Content (Join-Path $Source "mods\BedrockForgeCore\manifest.json") -Raw | ConvertFrom-Json).version } catch { "?" }

Write-Host "`nBedrock Forge $ver is installed." -ForegroundColor Green
Write-Host "Next:"
Write-Host "  1. Start '$($inst.Name)' from LeviLauncher."
Write-Host "  2. In the game press Right Shift to open the Bedrock Forge menu."
Write-Host "  3. Texture packs that came with it are under Settings > Global Resources > My Packs."
Write-Host "Do not let LeviLauncher update the game: a new game version needs a new Bedrock Forge build."
Done 0
