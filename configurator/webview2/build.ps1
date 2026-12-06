$ErrorActionPreference = 'Stop'

$appRoot = Split-Path $PSScriptRoot
$output = New-Item -ItemType Directory -Force (Join-Path $appRoot 'build/webview2')
$stage = New-Item -ItemType Directory (Join-Path $output ('build-' + [guid]::NewGuid().ToString('N')))
$sdkVersion = '1.0.4370.26'
$sdkHash = '1C0DACAC84B70109B3FD42F90C53A0BA942ABC3A87590D7A4E0CCD86E4A06CF4'
$sdkFile = Join-Path $output "webview2-$sdkVersion.zip"
if (!(Test-Path -LiteralPath $sdkFile)) {
    $download = Join-Path $stage 'download.zip'
    Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$sdkVersion/microsoft.web.webview2.$sdkVersion.nupkg" -OutFile $download
    if ((Get-FileHash -LiteralPath $download).Hash -ne $sdkHash) { throw 'WebView2 SDK checksum mismatch.' }
    Move-Item -LiteralPath $download -Destination $sdkFile
}
if ((Get-FileHash -LiteralPath $sdkFile).Hash -ne $sdkHash) { throw 'WebView2 SDK checksum mismatch.' }

$desktop = Join-Path $appRoot 'desktop'
npm --prefix $desktop run version:check
if ($LASTEXITCODE -ne 0) { throw 'Version check failed.' }
npm --prefix $desktop run build:ui
if ($LASTEXITCODE -ne 0) { throw 'UI build failed.' }

$version = (Get-Content -LiteralPath (Join-Path $appRoot 'VERSION') -Raw).Trim()
$package = Get-Content -LiteralPath (Join-Path $desktop 'package.json') -Raw | ConvertFrom-Json
$payload = New-Item -ItemType Directory (Join-Path $stage 'payload')
Expand-Archive -LiteralPath $sdkFile -DestinationPath (Join-Path $stage 'sdk')
Copy-Item -LiteralPath (Join-Path $appRoot 'beef-config/build') -Destination (Join-Path $payload 'ui') -Recurse
Copy-Item (Join-Path $desktop 'usb-location.ps1') -Destination $stage
$tools = New-Item -ItemType Directory (Join-Path $payload 'avrdude')
Copy-Item -LiteralPath (Join-Path $appRoot 'beef-tool/avrdude/avrdude.exe'),(Join-Path $appRoot 'beef-tool/avrdude/avrdude.conf') -Destination $tools
Copy-Item -LiteralPath (Join-Path $appRoot 'LICENSE') -Destination (Join-Path $payload 'Beef-LICENSE.txt')
Copy-Item -LiteralPath "$stage/sdk/LICENSE.txt","$stage/sdk/NOTICE.txt" -Destination $payload
Copy-Item -LiteralPath "$stage/sdk/lib/net462/Microsoft.Web.WebView2.Core.dll","$stage/sdk/lib/net462/Microsoft.Web.WebView2.WinForms.dll","$stage/sdk/runtimes/win-x64/native/WebView2Loader.dll" -Destination $payload
$bridge = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'bridge.js') -Raw).Replace('__APP_VERSION__', $package.version)
$bridge = $bridge.Replace('/*__UPDATE_CHECK__*/', (Get-Content -LiteralPath (Join-Path $desktop 'update-check.cjs') -Raw))
Set-Content -LiteralPath (Join-Path $payload 'bridge.js') -Value $bridge -Encoding utf8NoBOM
Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.cs' | Copy-Item -Destination $stage
Compress-Archive -Path "$payload/*" -DestinationPath "$stage/payload.zip"

$artifact = "Beef-Board-Configurator-WebView2-$version.exe"
Push-Location $stage
try {
    $compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    $references = '/r:payload/Microsoft.Web.WebView2.Core.dll', '/r:payload/Microsoft.Web.WebView2.WinForms.dll',
        '/r:System.Web.Extensions.dll', '/r:System.IO.Compression.dll', '/r:System.IO.Compression.FileSystem.dll'
    & $compiler /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ "/out:$artifact" /resource:payload.zip,payload.zip /resource:usb-location.ps1,UsbLocation @references *.cs
    if ($LASTEXITCODE -ne 0) { throw 'WebView2 host build failed.' }
    Copy-Item -LiteralPath $artifact -Destination $output -Force
    Get-Item -LiteralPath (Join-Path $output $artifact) | Select-Object FullName, Length
} finally { Pop-Location }
