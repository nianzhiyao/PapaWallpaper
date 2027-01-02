#requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='Product')]
param(
  [Parameter(Mandatory)][string]$X64,
  [Parameter(Mandatory)][string]$X86,
  [Parameter(Mandatory)][string]$Output,
  [Parameter(Mandatory,ParameterSetName='Product')][ValidatePattern('^[a-zA-Z0-9.-]{3,50}$')][string]$IdentityName,
  [Parameter(Mandatory,ParameterSetName='Product')][ValidatePattern('^CN=.+')][string]$Publisher,
  [Parameter(Mandatory,ParameterSetName='Product')][ValidateNotNullOrEmpty()][string]$PublisherDisplayName,
  [Parameter(Mandatory,ParameterSetName='Preview')][switch]$Preview,
  [ValidateNotNullOrEmpty()][string]$Title='爬爬壁纸',
  [string]$MakeAppx,
  [version]$PackageVersion='1.0.40.0'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if (!$MakeAppx) {
    $sdk=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'
    $MakeAppx=(Get-ChildItem "$sdk\*\x64\makeappx.exe" -File | Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1).FullName
}
if ($PackageVersion.Major -lt 1 -or $PackageVersion.Revision -ne 0 -or $PackageVersion.Major -gt 65535 -or $PackageVersion.Minor -gt 65535 -or $PackageVersion.Build -gt 65535) { throw 'Invalid Store package version' }
if ($Preview) {
    $IdentityName='LocalValidation.PapaWallpaper'
    $Publisher='CN=LocalValidation'
    $PublisherDisplayName='Local validation only'
    $Title='爬爬壁纸 本地结构测试'
} elseif ($IdentityName -eq 'LocalValidation.PapaWallpaper' -or $Publisher -eq 'CN=LocalValidation') { throw 'Use the Partner Center identity' }
function Invoke-PackageTool {
    param([string[]]$Arguments)
    $report = & $MakeAppx @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) { throw (($report | Select-Object -Last 20) -join [Environment]::NewLine) }
}
function Write-Logos([string]$From,[string]$To) {
    Add-Type -AssemblyName System.Drawing
    $icon=[Drawing.Icon]::new($From,256,256)
    $bitmap=$icon.ToBitmap()
    try {
        foreach ($size in 44,50,150) {
            $name=if ($size -eq 50) {'StoreLogo'} else {"Square$($size)x$($size)Logo"}
            $asset=[Drawing.Bitmap]::new($size,$size,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
            $g=[Drawing.Graphics]::FromImage($asset)
            try {
                $g.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $g.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
                $g.DrawImage($bitmap,0,0,$size,$size)
                $asset.Save((Join-Path $To "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
            } finally { $g.Dispose(); $asset.Dispose() }
        }
    } finally { $bitmap.Dispose(); $icon.Dispose() }
}
$dest=[IO.Path]::GetFullPath($Output)
if (Test-Path -LiteralPath $dest) { throw 'Use a new output directory for each build' }
$parts=Join-Path $dest 'parts'
[void][IO.Directory]::CreateDirectory($parts)
$manifest=Get-Content -LiteralPath "$PSScriptRoot\AppxManifest.xml" -Encoding utf8 -Raw
$release=(Get-Content -LiteralPath "$PSScriptRoot\..\ccwall\VERSION" -Raw).Trim()
$label=if ($Preview) {'VALIDATION-ONLY'} else {'PapaWallpaper-Store'}
foreach ($arch in 'x64','x86') {
    $root=[IO.Path]::GetFullPath($(if ($arch -eq 'x86') {$X86} else {$X64}))
    if ((Get-Content -LiteralPath "$root\ccwall\VERSION" -Raw).Trim() -ne $release) { throw 'Mixed product versions' }
    $cache=Get-Content -LiteralPath "$root\out\build\CMakeCache.txt"
    foreach ($required in 'PAPA_STORE:BOOL=ON','PAPA_OFFICIAL_BUILD:BOOL=ON','PAPA_PORTABLE:BOOL=OFF','CMAKE_BUILD_TYPE:STRING=Release') {
        if ($cache -notcontains $required) { throw "Required $required" }
    }
    $stage=Join-Path $dest "stage-$arch"
    $app=Join-Path $stage 'App'
    $images=Join-Path $stage 'Assets'
    [void][IO.Directory]::CreateDirectory($images)
    [IO.Compression.ZipFile]::ExtractToDirectory("$root\out\payload.zip",$app,[Text.Encoding]::UTF8)
    foreach ($file in 'app.ico','web\index.html','licenses\READINGS.txt','licenses\GPL-3.0.txt','licenses\THIRD-PARTY.md') {
        if (!(Test-Path -LiteralPath "$app\$file" -PathType Leaf)) {throw "Missing $file"}
    }
    foreach ($file in '爬爬壁纸.exe','libmpv-2.dll','WebView2Loader.dll') {
        $path=Join-Path $app $file
        $inputFile=[IO.BinaryReader]::new([IO.File]::OpenRead($path))
        try {
            $inputFile.BaseStream.Position=60
            $inputFile.BaseStream.Position=$inputFile.ReadUInt32()
            if ($inputFile.ReadUInt32() -ne 0x4550 -or $inputFile.ReadUInt16() -ne $(if($arch -eq 'x64'){0x8664}else{0x14c})){throw "Wrong PE $file $arch"}
        } finally { $inputFile.Dispose() }
        $source=if ($file -eq '爬爬壁纸.exe') {'ccwall.exe'} else {$file}
        if ((Get-FileHash -LiteralPath $path).Hash -ne (Get-FileHash -LiteralPath "$root\out\build\$source").Hash) {throw "Stale $file"}
    }
    if (@(Get-ChildItem -LiteralPath $app -File -Recurse | Where-Object Extension -in '.exe','.dll').Count -ne 3) { throw 'Unexpected executable' }
    Write-Logos "$app\app.ico" $images
    $m=$manifest.Replace('__ARCH__',$arch).Replace('__VERSION__',$PackageVersion.ToString()).Replace('__NAME__',$IdentityName)
    $m=$m.Replace('__PUBLISHER__',[Security.SecurityElement]::Escape($Publisher)).Replace('__BY__',[Security.SecurityElement]::Escape($PublisherDisplayName)).Replace('__TITLE__',[Security.SecurityElement]::Escape($Title))
    Set-Content -LiteralPath "$stage\AppxManifest.xml" -Value $m -Encoding utf8NoBOM
    Invoke-PackageTool -Arguments @('pack','/d',$stage,'/p',"$parts\$label-$arch.msix",'/h','SHA256','/o')
    Write-Output "$arch MSIX OK"
}
$bundle=Join-Path $dest "$label-$release.msixbundle"
Invoke-PackageTool -Arguments @('bundle','/d',$parts,'/p',$bundle,'/bv',$PackageVersion.ToString(),'/o')
Get-FileHash -LiteralPath $bundle | Format-List Path,Hash

