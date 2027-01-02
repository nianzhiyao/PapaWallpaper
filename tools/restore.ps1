[CmdletBinding()]
param([string]$Archives, [switch]$Offline, [ValidateSet('20261210','20261204')][string]$Player='20261210', [string]$PlayerSource)
$ErrorActionPreference='Stop'
$dest=Join-Path (Split-Path -Parent $PSScriptRoot) 'out/deps'
if (!$Archives) { $Archives=Join-Path (Split-Path -Parent $dest) 'downloads' }
function New-DependencyFolder([string]$Path) {
    [void][System.IO.Directory]::CreateDirectory($Path)
}
function Test-PinnedFile([string]$File,[string]$Sha) {
    if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Sha) {
        throw "Checksum mismatch: $File. Check the file and upstream release before retrying."
    }
}
function Get-PinnedArchive([string]$Url,[string]$Sha) {
    $name=([uri]$Url).Segments[-1]
    $file=Join-Path $Archives $name
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
        if ($Offline) { throw "Missing verified archive: $name" }
        New-DependencyFolder $Archives
        $temp="$file.$PID.partial"
        & curl.exe --fail --silent --show-error --location --proto '=https' --proto-redir '=https' --connect-timeout 25 --max-time 360 --retry 2 --output $temp $Url
        if ($LASTEXITCODE) {throw "Download failed: $name"}
        Test-PinnedFile $temp $Sha
        Move-Item -LiteralPath $temp -Destination $file
    }
    Test-PinnedFile $file $Sha
    Write-Host "Verified $name $Sha"
    return $file
}
function Expand-SelectedFiles([string]$Archive,[string]$Sub,[string[]]$Members,[int]$Strip=0) {
    $to=Join-Path $dest $Sub
    New-DependencyFolder $to
    & tar.exe -xf $Archive -C $to "--strip-components=$Strip" @Members
    if ($LASTEXITCODE) {throw "Cannot extract $Sub. Use the Windows bsdtar with 7z support."}
}
$pins=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'player-lock.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$pin=$pins.PSObject.Properties[$Player].Value
$arch=$env:VSCMD_ARG_TGT_ARCH
if ($arch -notin 'x86','x64') { throw 'Unsupported target architecture' }
$loaderHash='aab9cedc175f7c4173a864e4d8b5708ccde7a2bd5fd07ea7365e85944e6aaff3'
if ($arch -eq 'x86') {
    if (!$pin.x86) { throw "No verified 32-bit player for $Player." }
    if ($PlayerSource) { throw 'Do not associate an x64 player source archive with the x86 DLL.' }
    $pin.url=$pin.x86.url
    $pin.archive=$pin.x86.archive
    $pin.dll=$pin.x86.dll
    $loaderHash='7782c66ae298078f23ac495e3a764b893c2188ee2d228504d1162c46349a2516'
}
$sourceId='unconfirmed'
if ($pin.source) {
    if (!$PlayerSource) { $PlayerSource=Join-Path $Archives ([uri]$pin.sourceUrl).Segments[-1] }
    if (!(Test-Path -LiteralPath $PlayerSource -PathType Leaf)) {throw "Matching source required: $($pin.sourceUrl)"}
    Test-PinnedFile $PlayerSource $pin.source
    $sourceId=$pin.source
} elseif ($PlayerSource -and $pin.reconstruction) {
    Test-PinnedFile $PlayerSource $pin.reconstruction
    $sourceId=$pin.reconstruction
} elseif ($PlayerSource) {
    throw "Cannot associate this source archive with player $Player."
}
$wv=Get-PinnedArchive 'https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4402.50/microsoft.web.webview2.1.0.4402.50.nupkg' 'CE932A5FC2E49A050839434EEC3D31F8FF0B7CB8E2FFCC79CB541B256F4B1F2B'
$z=Get-PinnedArchive 'https://zlib.net/fossils/zlib-1.3.1.tar.gz' '9A93B2B7DFDAC77CEBA5A558A580E74667DD6FEDE4585B91EEFB60F03B72DF23'
$mpv=Get-PinnedArchive $pin.url $pin.archive
Expand-SelectedFiles $wv 'webview2' @('build/native/include/WebView2.h',"build/native/$arch/WebView2Loader.dll") 3
Expand-SelectedFiles $wv 'licenses/WebView2' @('LICENSE.txt','NOTICE.txt')
Expand-SelectedFiles $z 'zlib' @('zlib-1.3.1') 1
Expand-SelectedFiles $z 'licenses/zlib' @('zlib-1.3.1/LICENSE') 1
Expand-SelectedFiles $mpv 'mpv' @('include/mpv/client.h','libmpv-2.dll')
Test-PinnedFile (Join-Path $dest 'mpv/libmpv-2.dll') $pin.dll
Test-PinnedFile (Join-Path $dest 'mpv/include/mpv/client.h') $pin.clientHeader
@($Player, $pin.dll, $pin.notices, $sourceId) | Set-Content -LiteralPath (Join-Path $dest 'licenses/PLAYER.txt') -Encoding ASCII
Test-PinnedFile (Join-Path $dest 'webview2/WebView2Loader.dll') $loaderHash
