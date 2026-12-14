#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "$(uname -m)" in
    x86_64) platform=x64 ;;
    aarch64|arm64) platform=ARM64 ;;
    *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;;
esac
make "linux-$(printf '%s' "$platform" | tr '[:upper:]' '[:lower:]')"
dotnet build Photino.Test/Photino.Test.csproj -p:Platform="$platform"
