#pragma once

// Seed the exact guarded instructions in the tests' synthetic image.
inline void SetUpNeoRoadQueryGuards() {
    auto* sector=Native<unsigned char*>(0x9a0cd0);
    memcpy(sector,NeoRoadSectorEntryGuard,sizeof(NeoRoadSectorEntryGuard));
    memcpy(sector+0x38,NeoRoadSectorGridGuard,sizeof(NeoRoadSectorGridGuard));
    memcpy(sector+0x68,NeoRoadSectorCallbackGuard,sizeof(NeoRoadSectorCallbackGuard));
    memcpy(Native<void*>(0x6ff010),steam_history?NeoRoadAccessSteamGuard:NeoRoadAccessUbiGuard,
        sizeof(NeoRoadAccessUbiGuard));
    memcpy(reinterpret_cast<void*>(NativeVA(0x7a7d57)-3),NeoScarceBeforeGuard,sizeof(NeoScarceBeforeGuard));
    memcpy(reinterpret_cast<void*>(NativeVA(0x7a7d57)+5),NeoScarceAfterGuard,sizeof(NeoScarceAfterGuard));
    memcpy(reinterpret_cast<void*>(NativeVA(0x7a7dcd)+5),NeoScarceBranchGuard,sizeof(NeoScarceBranchGuard));
    memcpy(Native<void*>(0x7a6f10),NeoScarceStockGuard,sizeof(NeoScarceStockGuard));
}
