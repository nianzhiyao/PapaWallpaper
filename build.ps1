[CmdletBinding()]
param([string]$Archives,[switch]$Offline,[switch]$Official,[switch]$Portable,[switch]$Store,[ValidateSet('20261210','20261204')][string]$Player='20261210', [string]$PlayerSource, [ValidateSet('stable','beta','dev')][string]$UpdateChannel='stable')
$ErrorActionPreference='Stop'
function Invoke-BuildStep([string]$Program,[string[]]$Options) {
    & $Program @Options
    if ($LASTEXITCODE) {throw "$Program failed ($LASTEXITCODE)"}
}
Push-Location $PSScriptRoot
try {
    foreach ($name in 'node.exe','npm.cmd','cl.exe','rc.exe','ninja.exe','cmake.exe','tar.exe','curl.exe','python.exe'){
        [void](Get-Command $name -CommandType Application)
    }
    if ($env:VSCMD_ARG_TGT_ARCH -notin 'x64','x86') {throw 'Use the x64 or x86 VS Developer Command Prompt.'}
    if (Test-Path -LiteralPath out/build) {throw 'Use a clean source copy. out/build already exists.'}
    if ($Store -and (!$Official -or $Portable)) { throw 'Use -Store with -Official and without -Portable.' }
    $storeFlag=if ($Store) { 'ON' } else { 'OFF' }
    if ($Archives) { $Archives=[IO.Path]::GetFullPath($Archives) }
    if (!$Official -and $PSBoundParameters.ContainsKey('UpdateChannel')) { throw 'UpdateChannel requires Official.' }
    if ($Official) { $flag='ON'; $channel=$UpdateChannel.ToLowerInvariant(); $identity='official' }
    else { $flag='OFF'; $channel='off'; $identity='community' }
    & ./tools/restore.ps1 -Archives $Archives -Offline:$Offline -Player $Player -PlayerSource $PlayerSource
    Push-Location ui
    try {
        $ci=@('ci','--ignore-scripts','--no-audit','--no-fund','--registry=https://registry.npmjs.org/')
        if ($Offline) { $ci+='--offline' }
        Invoke-BuildStep 'npm.cmd' $ci
        Invoke-BuildStep 'npm.cmd' @('test')
        Invoke-BuildStep 'npm.cmd' @('run','build')
    } finally { Pop-Location }
    $portableFlag=if ($Portable) { 'ON' } else { 'OFF' }
    Invoke-BuildStep 'cmake.exe' @('-G','Ninja','-S','ccwall','-B','out/build','-DCMAKE_BUILD_TYPE=Release','-DCMAKE_TRY_COMPILE_CONFIGURATION=Release',"-DPAPA_OFFICIAL_BUILD=$flag","-DPAPA_PORTABLE=$portableFlag","-DPAPA_STORE=$storeFlag","-DPAPA_UPDATE_CHANNEL=$channel")
    Invoke-BuildStep 'cmake.exe' @('--build','out/build','--target','stage','--parallel','2')
    Invoke-BuildStep 'python.exe' @('-B','-X','utf8','tools/pack.py',$identity)
} finally { Pop-Location }
