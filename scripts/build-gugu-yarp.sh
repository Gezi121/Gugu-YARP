#!/usr/bin/env bash
set -euo pipefail

builder_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
source_root="${YARP_SOURCE_DIR:-/build/yarp}"
dist_root="${YARP_DIST_DIR:-${builder_root}/dist}"
lock_file="${builder_root}/sources.json"
mkdir -p "${source_root}" "${dist_root}"

case "${1:-}" in
  sync)
    cd "${source_root}"
    manifest_revision="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["manifest"]["revision"])' "${lock_file}")"
    repo init -u https://github.com/TWRP-Test/platform_manifest_twrp_aosp.git \
      -b "${manifest_revision}" --depth=1 --no-clone-bundle --no-tags
    python3 "${builder_root}/scripts/source-lock.py" overlay "${lock_file}" "${source_root}"
    repo sync -c -j "${SYNC_JOBS:-8}" --fail-fast --no-tags --no-clone-bundle \
      --optimized-fetch --retry-fetches=3
    python3 "${builder_root}/scripts/source-lock.py" verify "${lock_file}" "${source_root}"
    repo manifest -r -o "${dist_root}/source-manifest.xml"
    cp "${lock_file}" "${dist_root}/sources.json"

    # Install open-source TB322FC device tree directly from this repository
    rm -rf "${source_root}/device/lenovo/TB322FC"
    mkdir -p "${source_root}/device/lenovo"
    cp -a "${builder_root}/device/lenovo/TB322FC" "${source_root}/device/lenovo/TB322FC"
    echo "Installed device/lenovo/TB322FC from Gugu-YARP repository."

    df -h "${source_root}"
    available_kib="$(df -Pk "${source_root}" | awk 'NR == 2 {print $4}')"
    if (( available_kib < 15 * 1024 * 1024 )); then
      echo '::error::Less than 15 GiB remains after source sync.'
      exit 1
    fi
    ;;

  patch)
    cd "${source_root}"
    python3 "${builder_root}/recovery/apply_gugu_yarp_patches.py" \
      --repo-root "${builder_root}" \
      --aosp-root "${source_root}"
    python3 bootable/recovery/gui2/console/tests/validate_catalogues.py
    git -C bootable/recovery diff --check
    echo '--- Gugu-YARP v2.0.2 patches & i18n catalogues verified ---'
    ;;

  build)
    cd "${source_root}"
    # Verify all critical A16/A17 decryption & Gugu-YARP patches are present
    grep -q 'panel0-backlight/brightness' bootable/recovery/twrp.cpp
    grep -q 'attempt < 80' system/vold/Weaver1.cpp
    ! grep -q 'servicemanager.recovery' build/make/target/product/base_vendor.mk
    grep -q 'Gugu-YARP' bootable/recovery/gui2/shell/page_scaffold.cpp
    grep -q 'libgugu_avb' bootable/recovery/gui2/Android.bp

    export ALLOW_MISSING_DEPENDENCIES=true
    if [ -n "${CCACHE_DIR:-}" ]; then
      export USE_CCACHE=1
      ccache -M 8G
    else
      export USE_CCACHE=0
    fi
    export MALLOC_ARENA_MAX=2
    export SOONG_GOMEMLIMIT=8GiB
    export GOMEMLIMIT=8GiB
    export GOGC=50
    export GOMAXPROCS=2
    export SOONG_UI_NINJA_ARGS=-j1
    export NINJA_HIGHMEM_NUM_JOBS=1
    set +u
    source build/envsetup.sh
    lunch twrp_TB322FC-bp2a-eng
    mka -j"${BUILD_JOBS:-2}" installclean
    mka -j"${BUILD_JOBS:-2}" recoveryimage
    ;;

  package)
    product_root="${source_root}/out/target/product/TB322FC"
    python3 "${builder_root}/scripts/verify-gugu-image.py" "${product_root}" > "${dist_root}/verification.json"
    cp "${product_root}/recovery.img" "${dist_root}/Gugu-YARP-TB322FC-recovery.img"
    cd "${dist_root}"
    sha256sum Gugu-YARP-TB322FC-recovery.img > SHA256SUMS.txt
    cat verification.json
    ;;

  *)
    printf 'Usage: %s {sync|patch|build|package}\n' "$0" >&2
    exit 2
    ;;
esac
