#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
make mac-universal
case "$(uname -m)" in
    arm64) platform=ARM64 ;;
    x86_64) platform=x64 ;;
    *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;;
esac
dotnet build Photino.Test/Photino.Test.csproj -p:Platform="$platform"
