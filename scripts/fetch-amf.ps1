. "$PSScriptRoot\env.ps1"
$dst = Join-Path $Root 'third_party\amf'
if (Test-Path (Join-Path $dst 'amf\public\include\components\FRC.h')) {
    Write-Host 'AMF headers already present.'
    return
}
New-Item -ItemType Directory -Force (Join-Path $Root 'third_party') | Out-Null
git clone --quiet --depth 1 --branch v1.5.3 --filter=blob:none --sparse https://github.com/GPUOpen-LibrariesAndSDKs/AMF.git $dst
if ($LASTEXITCODE) { throw 'Cloning AMF failed.' }
git -C $dst sparse-checkout set amf/public/include amf/public/common amf/public/samples/CPPSamples/SimpleFRC amf/doc
if ($LASTEXITCODE) { throw 'AMF sparse checkout failed.' }
Write-Host 'AMF headers fetched.'
