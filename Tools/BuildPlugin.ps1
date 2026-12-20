# Build into an isolated directory. Only copy to a project when explicitly requested.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Engine,
    [string]$Project
)
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '..\Plugins\PhysEditWorld'
$descriptor = (Resolve-Path -LiteralPath "$source\PhysEditWorld.uplugin").Path
$uat = (Resolve-Path -LiteralPath "$Engine\Engine\Build\BatchFiles\RunUAT.bat").Path
$version = Get-Content -LiteralPath "$Engine\Engine\Build\Build.version" -Raw | ConvertFrom-Json
if ($version.MajorVersion -ne 5 -or $version.MinorVersion -ne 7) { throw 'Select a UE 5.7 installation.' }
if ($Project) {
    $file = Get-Item -LiteralPath $Project
    if ($file.Extension -ne '.uproject') { throw 'Project must point to a .uproject file.' }
    $hostProject = Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json
    foreach ($module in $hostProject.Modules) {
        if ($module.Name -in @('sim','simEditor')) { throw "Duplicate project module $($module.Name)" }
    }
    $dest = Join-Path $file.DirectoryName 'Plugins\PhysEditWorld'
    if (Test-Path -LiteralPath $dest) { throw "Installation exists at $dest" }
}
# UAT empties the package path. Never point it at a project or source checkout.
$work = Join-Path ([IO.Path]::GetTempPath()) ("PEW-" + [guid]::NewGuid())
$package = Join-Path $work 'PhysEditWorld'
& $uat BuildPlugin "-Plugin=$descriptor" "-Package=$package" -HostPlatforms=Win64 -NoTargetPlatforms -Rocket
if ($LASTEXITCODE -ne 0) { throw "BuildPlugin failed ($LASTEXITCODE)" }
foreach ($name in 'UnrealEditor-sim.dll', 'UnrealEditor-simEditor.dll', 'UnrealEditor.modules') {
    if (!(Test-Path -LiteralPath "$package\Binaries\Win64\$name")) { throw "Missing $name" }
}
Copy-Item -LiteralPath "$source\LICENSE" -Destination $package -Force
if ($Project) {
    New-Item -ItemType Directory -Force -Path (Split-Path $dest) | Out-Null
    if (Test-Path -LiteralPath $dest) { throw "Installation exists at $dest" }
    Copy-Item -LiteralPath $package -Destination $dest -Recurse
    Write-Output "Installed at $dest. Enable PhysEditWorld in the project and restart the editor."
}
Write-Output "Built plugin at $package"
