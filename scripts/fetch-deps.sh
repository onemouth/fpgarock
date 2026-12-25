#!/usr/bin/env bash
set -euo pipefail

ROCKBOX_REV="d8e1a69afd53d4b2c2d851c8b072c07ab38f81dc"
SDK_REV="792677f75d6bdf9cdc7f35967c3912399f9cb80f"

mkdir -p deps

if [ ! -d deps/rockbox/.git ]; then
    echo "Fetching Rockbox @ ${ROCKBOX_REV}..."
    git init deps/rockbox
    git -C deps/rockbox remote add origin https://github.com/Rockbox/rockbox.git
    git -C deps/rockbox fetch --depth 1 origin "${ROCKBOX_REV}"
    git -C deps/rockbox checkout --detach FETCH_HEAD
fi

if [ ! -d deps/openfpgaSDK/.git ]; then
    echo "Fetching openfpgaSDK @ ${SDK_REV}..."
    git init deps/openfpgaSDK
    git -C deps/openfpgaSDK remote add origin https://github.com/openfpgaOS/openfpgaSDK.git
    git -C deps/openfpgaSDK fetch --depth 1 origin "${SDK_REV}"
    git -C deps/openfpgaSDK checkout --detach FETCH_HEAD
fi

echo "Dependencies ready under deps/."
