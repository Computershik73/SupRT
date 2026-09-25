# Fetches the build-host tools into native\.tools (not in git):
#
#   protoc 21.12   generates WAProto.pb.cc; must match third_party\protobuf
#   ninja          the CMake generator build.cmd uses
#
#     powershell -ExecutionPolicy Bypass -File native\tools\fetch-tools.ps1

$ErrorActionPreference = "Stop"
$native = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$tools = Join-Path $native ".tools"
New-Item -ItemType Directory -Force $tools | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Fetch($url, $zip, $dest) {
    Write-Output "downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
    Expand-Archive -Path $zip -DestinationPath $dest -Force
    Remove-Item $zip
}

if (-not (Test-Path (Join-Path $tools "protoc\bin\protoc.exe"))) {
    Fetch "https://github.com/protocolbuffers/protobuf/releases/download/v21.12/protoc-21.12-win64.zip" `
          (Join-Path $tools "protoc.zip") (Join-Path $tools "protoc")
}

if (-not (Test-Path (Join-Path $tools "ninja.exe"))) {
    Fetch "https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip" `
          (Join-Path $tools "ninja.zip") $tools
}

& (Join-Path $tools "protoc\bin\protoc.exe") --version
& (Join-Path $tools "ninja.exe") --version
