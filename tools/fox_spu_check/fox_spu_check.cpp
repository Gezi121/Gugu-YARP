// SPDX-License-Identifier: Apache-2.0
// Gugu-YARP / V4.1 non-blocking AIDL Binder readiness checker for TB322FC SPU/TEE crypto stack.
// Verifies that all 7 mandatory decryption services are actually published in servicemanager
// (not merely forked) before DecryptData() attempts metadata/FBE unlock.

#include <android/binder_ibinder.h>
#include <android/binder_manager.h>

#include <cstdio>

int main() {
    static constexpr const char* kRequiredServices[] = {
        "android.hardware.security.keymint.IKeyMintDevice/default",
        "android.hardware.security.keymint.IKeyMintDevice/strongbox",
        "android.hardware.security.secureclock.ISecureClock/default",
        "android.hardware.security.sharedsecret.ISharedSecret/default",
        "android.hardware.gatekeeper.IGatekeeper/default",
        "android.hardware.weaver.IWeaver/default",
        "android.system.keystore2.IKeystoreService/default",
    };

    int missing = 0;
    for (const char* service : kRequiredServices) {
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
