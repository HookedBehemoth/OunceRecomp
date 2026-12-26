#!/usr/bin/env bash
# Builds the shader tools into work/shaders/: spvlate (the back end's register-pressure pass as a command:
# libs/src/vk/vk_spv_late.cpp) and, from the renderer build's translator libraries (work/renderer: libdx_eden.a, libdx_sirit.a),
# meshtool (one stage through the translator fork, offline), cbufreads (the constant-buffer words a stage reads) and
# meshobjects (a seed's mesh stages as shader objects, for late_gate.py).
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${SHADERS_OUT:-$root/work/shaders}
mkdir -p "$out"
src=$root/tools/shaders
clang++ -std=c++20 -O2 -Wall -o "$out/spvlate" "$src/spvlate.cpp"
echo "built $out/spvlate"
libs=("$root"/work/renderer/third_party/eden/libdx_eden.a "$root"/work/renderer/third_party/sirit/libdx_sirit.a)
if [[ ! -e ${libs[0]} ]]; then
    echo "no translator objects (work/renderer: libdx_eden.a, libdx_sirit.a): build the renderer first (ounce build <game>; the libraries are built on demand: ninja -C work/renderer third_party/eden/libdx_eden.a third_party/sirit/libdx_sirit.a)"
    exit
fi
# (the libc++ the libraries were built with: the headers' folder as the build's own commands name it)
libcxx=$(grep -om1 -- '-isystem [^ ]*/libcxx/[^ ]*/include/c++/v1' "$root/work/renderer/compile_commands.json" | sed 's|^-isystem ||; s|/include/c++/v1$||')
libs+=("$libcxx/lib/libc++.a" "$libcxx/lib/libc++abi.a")
flags=(-nostdinc++ -isystem "$libcxx/include/c++/v1" -std=c++20 -O1 -g0 -fPIC -D_GNU_SOURCE -include algorithm -include cstdio -include cstdlib -include cstring
       -include functional -include string -include vector -Wno-everything
       -I"$root/third_party/eden/compat" -I"$root/third_party/eden" -I"$root/third_party/sirit/include" -I"$root/third_party/sirit/src"
       -I"$root/libs/include/host" -I"$root/third_party/SPIRV-Headers/include" -I"$root/third_party/SPIRV-Headers/include/spirv/unified1")
for t in meshtool cbufreads; do
    clang++ "${flags[@]}" -DVK_NO_PROTOTYPES -o "$out/$t" "$src/$t.cpp" -nostdlib++ "${libs[@]}" -lpthread
    echo "built $out/$t"
done
clang++ "${flags[@]}" -o "$out/meshobjects" "$src/meshobjects.cpp" -nostdlib++ "${libs[@]}" -lpthread -lvulkan
echo "built $out/meshobjects"
