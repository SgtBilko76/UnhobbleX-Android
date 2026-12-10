param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$SourceRoot,
    [Parameter(Mandatory=$true)][string]$Manifest,
    [Parameter(Mandatory=$true)][string]$Destination,
    [Parameter(Mandatory=$true)][string]$ExpectedVersion,
    [Parameter(Mandatory=$true)][string]$ExpectedInfoVersion,
    [string]$Loader,
    [string]$LoaderVersion
)
$ErrorActionPreference='Stop'
# Reflection-only inspection does not run the panel or its initializers.
$assembly=[Reflection.Assembly]::ReflectionOnlyLoadFrom([IO.Path]::GetFullPath($Executable))
$expected=Get-Content -LiteralPath $Manifest -Raw | ConvertFrom-Json
$names=@($assembly.GetManifestResourceNames())
$wanted=@($expected.PSObject.Properties.Name)
if(@(Compare-Object $names $wanted).Count -ne 0){throw 'Embedded resource names differ from build inputs.'}
if(Test-Path -LiteralPath $Destination){throw 'Resource extraction requires a new directory.'}
[void](New-Item -ItemType Directory -Path $Destination)
$sha=[Security.Cryptography.SHA256]::Create()
try {
    foreach($name in $names){
        if($name -notmatch '^[A-Za-z0-9_.-]+$'){throw 'Invalid resource name.'}
        $resourceStream=$assembly.GetManifestResourceStream($name)
        $memory=New-Object IO.MemoryStream
        try{$resourceStream.CopyTo($memory);$bytes=$memory.ToArray()}finally{$resourceStream.Dispose();$memory.Dispose()}
        $source=Join-Path $SourceRoot $expected.$name
        $sourceHash=[BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($source)))
        $embeddedHash=[BitConverter]::ToString($sha.ComputeHash($bytes))
        if($sourceHash -ne $embeddedHash){throw ('Stale embedded resource: '+$name)}
        [IO.File]::WriteAllBytes((Join-Path $Destination $name),$bytes)
    }
}finally{$sha.Dispose()}
$version=[Diagnostics.FileVersionInfo]::GetVersionInfo([IO.Path]::GetFullPath($Executable))
if($version.FileVersion -ne $ExpectedVersion -or $version.ProductVersion -ne $ExpectedInfoVersion -or $version.ProductName -ne 'UnhobbleX' -or $version.OriginalFilename -ne 'UnhobbleX.exe'){throw 'Executable release metadata differs from the requested version.'}
if($Loader){
    $loaderInfo=[Diagnostics.FileVersionInfo]::GetVersionInfo([IO.Path]::GetFullPath($Loader))
    if($loaderInfo.ProductName -ne 'UnhobbleX' -or $loaderInfo.FileVersion -ne $LoaderVersion -or $loaderInfo.OriginalFilename -ne 'PhysXLoader.dll'){throw 'Loader version details differ from the requested release.'}
}
Write-Output ('Verified '+$names.Count+' embedded resources and executable release metadata.')
