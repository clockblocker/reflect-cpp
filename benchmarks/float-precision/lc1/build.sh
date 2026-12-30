#!/usr/bin/env bash
# Build the original LC1 save path and the same path with its float shim removed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=${1:-"$here/../../../.work/lc1-float"}
mkdir -p "$root"
cd "$root"
jobs=${JOBS:-4}

checkout_revision() {
    local dir=$1 repo=$2 rev=$3
    if [[ ! -e "$dir" ]]; then
        git init -q "$dir"
        git -C "$dir" fetch --quiet --depth=1 "https://github.com/$repo.git" "$rev"
        git -C "$dir" checkout --quiet --detach FETCH_HEAD
    fi
    if [[ $(git -C "$dir" rev-parse HEAD) != "$rev" || -n $(git -C "$dir" status --porcelain) ]]; then
        echo "Expected a clean checkout of $repo at $rev in $dir" >&2
        exit 1
    fi
}

checkout_revision lc1 ShelpAm/lc1 a0c829bebd89242c9046f9a69d60550ab53abb85
checkout_revision glm g-truc/glm 8d1fd52e5ab5590e2c81768ace50c72bae28f2ed
checkout_revision spdlog gabime/spdlog 79524ddd08a4ec981b7fea76afd08ee05f83755d
checkout_revision vulkan KhronosGroup/Vulkan-Headers 8864cdc896bbc2a9b6eb36b3218fc9ef57908d77

# LC1's material validation depends on Vulkan headers and stb, even on CPU.
mkdir -p stb vma
if [[ ! -f stb/stb_image.h ]]; then
    curl -fsSL "https://raw.githubusercontent.com/nothings/stb/46fcb30365c5f35425751d275eecd8e5f8efc786/stb_image.h" -o stb/stb_image.h
fi
echo 'c54b15a689e6a1f32c75e2ec23afa442e3e0e37e894b73c1974d08679b20dd5c  stb/stb_image.h' | sha256sum -c -
if [[ ! -f vma.tar.gz ]]; then
    curl -fsSL "https://github.com/YaaZ/VulkanMemoryAllocator-Hpp/releases/download/v3.4.0%2B2/VulkanMemoryAllocator-Hpp-3.4.0.tar.gz" -o vma.tar.gz
fi
echo '588e4aa20898dedca99e72d1bfa428303d3076102108884b8b6a178195404bc9  vma.tar.gz' | sha256sum -c -
tar -xzf vma.tar.gz -C vma

rfl=munich-data-engineering/reflect-cpp
checkout_revision release "$rfl" 1327ef1d0b403f1424776da4c47bf0c7a6b0feaa
checkout_revision pr814 "$rfl" d88dc8c8255cbb739f38e51f4a2a6311c249b2e6
checkout_revision candidate clockblocker/reflect-cpp 1f05ef433bdbf7ede898d084dfbf3b8f1b4cd603
checkout_revision compact clockblocker/reflect-cpp 65aef84ca8ed1279e5176a720d451991a2380868

if [[ -z ${YAML_PREFIX:-} ]]; then
    checkout_revision yaml-cpp jbeder/yaml-cpp f7320141120f720aecc4c32be25586e7da9eb978
    YAML_PREFIX="$PWD/yaml-install"
    cmake -G Ninja -S yaml-cpp -B yaml-build -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$YAML_PREFIX" -DYAML_CPP_BUILD_TESTS=OFF -DYAML_CPP_BUILD_TOOLS=OFF
    cmake --build yaml-build -j "$jobs" --target install
fi

cmake -G Ninja -S "$here" -B build -DCMAKE_BUILD_TYPE=Release \
    -Ddeps="$PWD" -Dcandidate="$PWD/candidate" -Dpr814="$PWD/pr814" \
    -Drelease="$PWD/release" -Dcompact="$PWD/compact" -DCMAKE_PREFIX_PATH="$YAML_PREFIX"
cmake --build build -j "$jobs"
