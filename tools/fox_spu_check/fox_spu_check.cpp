// SPDX-License-Identifier: Apache-2.0
// Gugu-YARP 2.0.6 / V4.1 non-blocking AIDL Binder readiness & liveness checker for TB322FC.
// Verifies that every mandatory decryption service is BOTH published in servicemanager AND
// actively answering AIBinder_ping() == STATUS_OK before DecryptData() attempts metadata/FBE unlock.

#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_status.h>

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    // --hals: verify the 6 hardware/SPU HAL binders BEFORE starting keystore2 fresh so
    // keystore2's startup SharedSecret negotiation never races HAL registration.
    // Default (no args): verify all 9 mandatory services (6 HALs + keystore2 + authorization + maintenance).
    const bool hals_only = (argc >= 2 && std::strcmp(argv[1], "--hals") == 0);
    static constexpr const char* kRequiredServices[] = {
        "android.hardware.security.keymint.IKeyMintDevice/default",
        "android.hardware.security.keymint.IKeyMintDevice/strongbox",
        "android.hardware.security.secureclock.ISecureClock/default",
        "android.hardware.security.sharedsecret.ISharedSecret/default",
        "android.hardware.gatekeeper.IGatekeeper/default",
        "android.hardware.weaver.IWeaver/default",
        "android.system.keystore2.IKeystoreService/default",
        "android.security.authorization",
        "android.security.maintenance",
    };

    const int count = hals_only ? 6 : 9;
    int missing = 0;
    for (int i = 0; i < count; ++i) {
        const char* service = kRequiredServices[i];
        AIBinder* binder = AServiceManager_checkService(service);
        if (binder == nullptr) {
            std::printf("missing: %s\n", service);
            missing = 1;
            continue;
        }
        const binder_status_t ping_rc = AIBinder_ping(binder);
        AIBinder_decStrong(binder);
        if (ping_rc != STATUS_OK) {
            std::printf("unresponsive(%d): %s\n", static_cast<int>(ping_rc), service);
            missing = 1;
        }
    }
    return missing;
}
