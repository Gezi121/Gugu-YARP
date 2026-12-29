// SPDX-License-Identifier: Apache-2.0
// Gugu-YARP / V4.1 non-blocking AIDL Binder readiness checker for TB322FC SPU/TEE crypto stack.
// Verifies that all 7 mandatory decryption services are actually published in servicemanager
// (not merely forked) before DecryptData() attempts metadata/FBE unlock.

#include <android/binder_ibinder.h>
#include <android/binder_manager.h>

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    // --hals: verify the 6 hardware/SPU HAL binders BEFORE starting keystore2 so
    // keystore2 never races servicemanager on cold/warm boot.
    // Default (no args): verify all 7 mandatory decryption services including keystore2.
    const bool hals_only = (argc >= 2 && std::strcmp(argv[1], "--hals") == 0);
    static constexpr const char* kRequiredServices[] = {
        "android.hardware.security.keymint.IKeyMintDevice/default",
        "android.hardware.security.keymint.IKeyMintDevice/strongbox",
        "android.hardware.security.secureclock.ISecureClock/default",
        "android.hardware.security.sharedsecret.ISharedSecret/default",
        "android.hardware.gatekeeper.IGatekeeper/default",
        "android.hardware.weaver.IWeaver/default",
        "android.system.keystore2.IKeystoreService/default",
    };

    const int count = hals_only ? 6 : 7;
    int missing = 0;
    for (int i = 0; i < count; ++i) {
        const char* service = kRequiredServices[i];
        AIBinder* binder = AServiceManager_checkService(service);
        if (binder != nullptr) {
            AIBinder_decStrong(binder);
        } else {
            std::printf("missing: %s\n", service);
            missing = 1;
        }
    }
    return missing;
}
