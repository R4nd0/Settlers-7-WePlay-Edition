unsigned char NeoMapBytes[3][5]{};
unsigned char NeoDistanceJump[5]{};
unsigned char NeoScarceJump[5]{};
const Patch NeoMapPatches[]={
    {0x782ee0,{0x55,0x8b,0xec,0x6a,0xff},NeoMapBytes[0],false,5},
    {0x78f380,{0xa1,0x20,0x52,0x3a,0x01},NeoMapBytes[1],false,5},
    {0x782280,{0x55,0x8b,0xec,0x6a,0xff},NeoMapBytes[2],false,5},
    {0x79ed92,{0xf3,0x0f,0x10,0x45,0xd4},NeoDistanceJump,false,5},
    {0x7e3fa8,{0xe8,0x33,0x97,0xfb,0xff},reinterpret_cast<const void*>(&SelectNeoWorkshopProduction)},
    {0x7a7d57,{0xe8,0xb4,0xf1,0xff,0xff},reinterpret_cast<const void*>(&NeoScarceOwnStockBridge)},
    {0x7a7dcd,{0x83,0x7f,0x08,0x00,0x0f},NeoScarceJump,false,5},
#ifndef S7_CASTLE_WIRE_PROTOTYPE
    {0x668365,{0xe8,0xc6,0xfa,0xff,0xff},reinterpret_cast<const void*>(&VisitNeoPlayerField)},
    {0x113f5fc,{0x60,0x80,0x66,0},reinterpret_cast<const void*>(&VisitNeoJoin),true},
    {0xed201f,{0xe8,0x9c,0x6a,0x79,0xff},reinterpret_cast<const void*>(&ConstructNeoJoin)}
#endif
};
const Patch NeoMapConsolePatch={0x137e6b0,{0x50,0x15,0x5d,0},reinterpret_cast<const void*>(&NeoLogisticsConsole),true};
const unsigned char NeoMapTaskUbiGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0x70,0x15,0xf9,0};
const unsigned char NeoMapTaskSteamGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0xe0,0x07,0xf9,0};
const unsigned char NeoMapGroupUbiGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0x56,0xe9,0xf7,0};
const unsigned char NeoMapGroupSteamGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0xc6,0xdb,0xf7,0};
const unsigned char NeoMapTailGuard[]={0x56,0x57,0x8b,0xfa,0x8b,0x80,0x4c,0x01,0x00,0x00};
const unsigned char NeoMapClockGuard[]={0x8b,0x40,0x2c,0x48,0x50,0xe8};
const unsigned char NeoDistanceTailGuard[]={0x0f,0x2f,0xc2,0x76,0x08,0xf3,0x0f,0x11,0x55,0xd4,0x89,0x7d,0xd0};
const unsigned char NeoRoadSectorEntryGuard[]={0x55,0x8b,0xec,0x83,0xec,0x0c,0x8b,0x55,0x10,0x53,0x56,0x8b,0xf1,0x8d,0x4d,0xf4};
const unsigned char NeoRoadSectorGridGuard[]={0x8b,0x8e,0x58,0x35,0x0c,0,0x0f,0xaf,0x4d,0xf8,0x8b,0x86,0x50,0x35,0x0c,0,0x03,0x88,0x58,0x0a,0,0};
const unsigned char NeoRoadSectorCallbackGuard[]={0x8b,0x45,0x08,0x8b,0x80,0x88,0,0,0,0xff,0xd0,0x83,0xc4,0x08,0x5e,0x5b,0x8b,0xe5,0x5d,0xc2,0x0c,0};
const unsigned char NeoRoadAccessUbiGuard[]={0x55,0x8b,0xec,0x51,0xa1,0x20,0x52,0x3a,0x01,0x53,0x8a,0xd9,0x0f,0xb6,0xca,0x56,0x8b,0x80,0x90,0x01,0,0,0x57};
const unsigned char NeoRoadAccessSteamGuard[]={0x55,0x8b,0xec,0x51,0xa1,0x14,0x23,0x3a,0x01,0x53,0x8a,0xd9,0x0f,0xb6,0xca,0x56,0x8b,0x80,0x90,0x01,0,0,0x57};
const unsigned char NeoDistanceProfileUbiGuard[]={0xa1,0x14,0x52,0x3a,0x01,0x8b,0x49,0x04,0x8b,0x80,0x60,0x01,0,0,0x8b,0,0x8b,0x0c,0x88,0x8b,0x01,0xff,0x50,0x34,0x83,0xc0,0x54,0xc3};
const unsigned char NeoDistanceProfileSteamGuard[]={0xa1,0x04,0x23,0x3a,0x01,0x8b,0x49,0x04,0x8b,0x80,0x60,0x01,0,0,0x8b,0,0x8b,0x0c,0x88,0x8b,0x01,0xff,0x50,0x34,0x83,0xc0,0x54,0xc3};
const unsigned char NeoWorkshopAdmissionGuard[]={0x8b,0x10,0x8a,0x92,0x85,0,0,0,0x84,0xd2,0x0f,0x84,0x7a,0x04,0,0,0x83,0xc0,0x04,0x3b,0xc1,0x75,0xe9};
const unsigned char NeoWorkshopSelectorUbiGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0x4f,0x0f,0xf9,0};
const unsigned char NeoWorkshopSelectorSteamGuard[]={0x55,0x8b,0xec,0x6a,0xff,0x68,0xbf,0x01,0xf9,0};
const unsigned char NeoWorkshopPickupGuard[]={0x39,0x75,0xf8,0x75,0x12,0x39,0x75,0xf4,0x74,0x0d,0x8d,0x45,0xf4,0x8b,0xcb,0x50};
const unsigned char NeoScarceBeforeGuard[]={0x57,0x8b,0xce};
const unsigned char NeoScarceAfterGuard[]={0x83,0x7f,0x08,0x00};
const unsigned char NeoScarceBranchGuard[]={0x85,0xf3,0x01,0x00,0x00,0x57};
const unsigned char NeoScarceStockGuard[]={0x55,0x8b,0xec,0x51,0xa1};
bool InitializeNeoMapPatches() {
    if(memcmp(reinterpret_cast<const void*>(NativeVA(0x7a7d57)-3),NeoScarceBeforeGuard,sizeof(NeoScarceBeforeGuard))
        || memcmp(reinterpret_cast<const void*>(NativeVA(0x7a7d57)+5),NeoScarceAfterGuard,sizeof(NeoScarceAfterGuard))
        || memcmp(reinterpret_cast<const void*>(NativeVA(0x7a7dcd)+5),NeoScarceBranchGuard,sizeof(NeoScarceBranchGuard))
        || memcmp(Native<const void*>(0x7a6f10),NeoScarceStockGuard,sizeof(NeoScarceStockGuard)))return false;
    if(memcmp(Native<const void*>(0x79dd10),NeoWorkshopAdmissionGuard,sizeof(NeoWorkshopAdmissionGuard))
        || memcmp(Native<const void*>(0x79d6e0),steam_history?NeoWorkshopSelectorSteamGuard:NeoWorkshopSelectorUbiGuard,sizeof(NeoWorkshopSelectorUbiGuard))
        || memcmp(reinterpret_cast<const void*>(NativeVA(0x7e3fa8)+5),NeoWorkshopPickupGuard,sizeof(NeoWorkshopPickupGuard))
        || memcmp(Native<const void*>(0x53f160),NeoMapClockGuard,sizeof(NeoMapClockGuard))
        || memcmp(Native<const void*>(0x782ee0),steam_history?NeoMapTaskSteamGuard:NeoMapTaskUbiGuard,sizeof(NeoMapTaskUbiGuard))
        || memcmp(Native<const void*>(0x782280),steam_history?NeoMapGroupSteamGuard:NeoMapGroupUbiGuard,sizeof(NeoMapGroupUbiGuard))
        || memcmp(reinterpret_cast<const unsigned char*>(NativeVA(0x78f380))+5,NeoMapTailGuard,sizeof(NeoMapTailGuard))
        || memcmp(reinterpret_cast<const unsigned char*>(NativeVA(0x79ed92))+5,NeoDistanceTailGuard,sizeof(NeoDistanceTailGuard))
        || memcmp(Native<const void*>(0x9a0cd0),NeoRoadSectorEntryGuard,sizeof(NeoRoadSectorEntryGuard))
        || memcmp(Native<const unsigned char*>(0x9a0cd0)+0x38,NeoRoadSectorGridGuard,sizeof(NeoRoadSectorGridGuard))
        || memcmp(Native<const unsigned char*>(0x9a0cd0)+0x68,NeoRoadSectorCallbackGuard,sizeof(NeoRoadSectorCallbackGuard))
        || memcmp(Native<const void*>(0x6ff010),steam_history?NeoRoadAccessSteamGuard:NeoRoadAccessUbiGuard,sizeof(NeoRoadAccessUbiGuard))
        || memcmp(Native<const void*>(0x6f6c20),steam_history?NeoDistanceProfileSteamGuard:NeoDistanceProfileUbiGuard,sizeof(NeoDistanceProfileUbiGuard)))return false;
    // The way past a workyard order is the native branch at 7A7DD1, 1F3h behind its end.
    neo_scarce_layout=steam_history?neo_scarce_goods::Steam(image_base):neo_scarce_goods::Ubisoft(image_base);
    if(neo_scarce_layout.logic!=NativeVA(0x13a5220) || neo_scarce_layout.replay!=NativeVA(0x13a5200) || neo_scarce_layout.request!=NativeVA(0x1148a68))return false;
    neo_scarce_own_stock=NativeVA(0x7a6f10);neo_scarce_order=NativeVA(0x7a7dcd)+10;neo_scarce_found=NativeVA(0x7a7fca);
    if(neo_scarce_found!=neo_scarce_order+0x1f3)return false;
    NeoScarceJump[0]=0xe9;
    const auto scarce_relative=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&NeoScarceFoundBridge)-(NativeVA(0x7a7dcd)+5));
    memcpy(NeoScarceJump+1,&scarce_relative,4);
    lab_priority_task_resume=NativeVA(0x782ee0)+5;
    neo_group_resume=NativeVA(0x782280)+5;
    neo_compare_resume=NativeVA(0x78f380)+5;neo_compare_global=NativeVA(0x13a5220);
    neo_distance_original=NativeVA(0x79ed92)+5;
    neo_distance_accept=NativeVA(0x79ed92)+10;
    neo_distance_reject=NativeVA(0x79ed92)+18;
#ifdef S7_LOCAL_PAIR_LAB
    char distance_control[2]{};
    neo_distance_control=GetEnvironmentVariableA("S7_NEO_DISTANCE_CONTROL",distance_control,2)==1 && distance_control[0]=='1';
#endif
    NeoDistanceJump[0]=0xe9;
    const auto distance_relative=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&NeoDistanceBridge)-(NativeVA(0x79ed92)+5));
    memcpy(NeoDistanceJump+1,&distance_relative,4);
    const uintptr_t targets[]={reinterpret_cast<uintptr_t>(&LabPriorityTaskBridge),reinterpret_cast<uintptr_t>(&CompareNeoFifoTransfersBridge),reinterpret_cast<uintptr_t>(&NeoGroupBridge)};
    for(unsigned i=0;i<3;++i) {
        const auto relative=static_cast<uint32_t>(targets[i]-(NativeVA(NeoMapPatches[i].va)+5));
        NeoMapBytes[i][0]=0xe9;memcpy(NeoMapBytes[i]+1,&relative,4);
    }
    return true;
}
