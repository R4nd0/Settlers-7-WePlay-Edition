// Part of on12_spatial_hook.cpp: guards and installation of the hooks.
#pragma once

namespace {
bool Patch(const Slot& s, bool forward) {
    DWORD previous = 0, unused = 0;
    if (!VirtualProtect(s.address, sizeof(void*), PAGE_READWRITE, &previous)) return false;
    void* before = forward ? s.original : s.replacement; void* after = forward ? s.replacement : s.original;
    const bool changed = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(s.address), after, before) == before;
    const bool restored = VirtualProtect(s.address, sizeof(void*), previous, &unused) != FALSE;
    if (changed && !restored) { InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(s.address), before, after); VirtualProtect(s.address, sizeof(void*), previous, &unused); }
    return changed && restored;
}
HRESULT Attach(IDirect3DDevice9* device) {
    if (!device || admitted || failure || !Range(device, sizeof(void*))) return E_UNEXPECTED;
    auto** table = *reinterpret_cast<void***>(device);
    if (!Range(table, 119 * sizeof(void*)) || !Belongs(table, wrapper)) return E_NOINTERFACE;
    // The water snapshot must have detached first. No chaining an unknown
    // hook, foreign renderer, modified table, or unqualified apphelp shim.
    for (size_t i = 0; i < 119; ++i) {
        MEMORY_BASIC_INFORMATION memory{};
        if (!table[i] || VirtualQuery(table[i], &memory, sizeof(memory)) != sizeof(memory) || memory.Type != MEM_IMAGE || memory.State != MEM_COMMIT
            || (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !(memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))
            || (memory.AllocationBase != wrapper && !(apphelp && memory.AllocationBase == apphelp && (i == 0 || i == 2 || i == 13 || i == 16)))) return E_NOINTERFACE;
    }
    if (!Module(GetModuleHandleW(L"d3d9on12.dll"), "24aceac4aa280d09f1ec2c4c9a2b3d784bf158fe1f0f23292ab1072db9187364")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e314a71581177c648ce62fae8a199781ef36d9fe6644831f37b6a801e1174342")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "849a0a511392347a410be37af00868f65b41df42bf0d0c416a05bc0bb6a3a042")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d6466759495af6d2468783e266b5434c384d2deee06248f1d96034b0425ebf37")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "079dc9a9d0896713b61d62d460b50aa143c2ee717cbb32f454177ad16512879d")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "05f9a4983573df3e2007ebb0009e3326f26b1c1bc718c6b5e3c433cde3a42172")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "fe79ae1df33d3776031a866fe65b371e25476aeef2bb03a70be4a84a6247cdc5")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f813e8d9d1dcb9002b305bb491372c0d223c846d28de5d7ed68b49e4fcd2e797")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "7b6d79c57cf74c9efa2bd45af00b210c7c6bc7a669db865457dd93b0fa7f662f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "48eafb25697b29cc809eb62f93b43dd9c4f5131fc531cd851c798317d29d23bb")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "5d4aded05a3196629f2a89c4e90eede673fbfd4acadc0870cef04d5a3664fa59")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0f636db927e3ba40d09f5d72258245b8e170fd6f2adac58adbb0cc00000b3669")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "9ce32ac13b57a390c1010ab1ca922ecb17fdb6d21089e6d6962569356c9168a1")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d46a69c2a3849a932154209f7b052a1172e29c81716ad3702f0d0c87eabb7abc")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e1a7b49c3374f19413975d8cbe235b6b8a9587fc61519387df147e092c3eb506")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0a9c86933860618b8c0a9f349ff007b1dd47476148a5e1ec59b23f43917a16e0")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "812585ba584bde4bdb1b5a527e4bfd2f83852daac6ed52534e2f436a417a1cc8")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "ead5e7b1296061f27294db9a01ae752ea45baafc4e0b339c772a7706dfc71774")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8417ad5b57473e3510aebc3fe74e5381d8debbf9c2b4713a0080f0e4c69fe272")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "4eea29aafb14b173c9190565754264cf92f98943dada37a560bb45588e08f4c0")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "2b60bfad8ab70db15108859cd0f4e52efae234cb29273e1a977e93d29723d3c2")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "3554f58722ef9b77dcf93eca4c2c0b793aedd2f9435a157924bf1265f01d3bbb")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "4d705276c4a2395f76ac89087c36d1c9b7f39a7d7a65185cd52b80885912d8be")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "02cbf232bb4e063f9913df62258daeaa284ee3ea1d072fd1f852d5da1cf6c58d")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f13c43e3de444c68b094d8c6cf632d463a110e266b64f31ce15956d1bff40996")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "b10628513bc721aa300cc5e6d482c4bd5491ca164a959312ca2e36a0ef5810ce")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "12bfa205dd20c96e75708b0e2ac35ae33fd101609ec6e7f81d0c69ff72741d5f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d504b50a1e5d76225c6326af5fcdb1d8bd5ce2b840a8c605918e167797a405ce")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "5d690ac92a8719cf46c89ffd0ac4b581f4db2ce27e8e6dd864c319ce1951ed64")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8f710c4eb7e406c6ba58812860a59041f8ddc6d7d20975a9e7316a2bdf1a5562")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "68ac452ec02ff6df18a0e66ea5760652ed447c0b4a7847e910410a41532f67a3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "3f70bf4040040b2f5d23c8da1a22f3db06b0f2a7d85f462617a76c1d2bb1781e")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "bc698179d6fa76a9ee38bd419914d5610749dc908e0b11539dbb3b6b43e2ff35")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f6aa0b85884c64d51a9c85ba9a4c559876c52151942673aceb14e21d48d32ec5")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "736ffa354e2645a20866730a1fe4d3335324dde0b2425540eff05b8e6139ca01")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0ba3e2b414992084f3709f5ad5db766e479ed3e6699fb854d901611d23188469")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "612fb94f95ea4bb0c85b9bb03f1adb47bd7ed5101b6623c8e97f2f27b4e8695f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "1d5eca0ca723df1c6aa27771bc5ebcb84c282f1a9b21beaa518dadadd0ba9ece")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d97847dfa757485ee3f3d61da6b48cbf513152517a6683af82d8df6bb8ba2307")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "278bcdc39decc8a47cfbcc527acd334b616286bc87dce0ac7dc404cdc34a91e3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e2fdbc0bd82c2ee0e53ac58165937d942f98e0085040807e4d271a35b79c9c22")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "c30cc81b432c9ad5efa03147b8913ff7f88ceb7d77c9817f1c35dcaae70be1e3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "92e35a81c6328ce174f93bdbbb638d4fbdb72a598a3b064458a3658cf70f90c1")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d2e9c5e28d0ddd42dbdf650ec76b9935ddb69b756c4e6a301272169fac0d465e")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8d79e366f97ea0236e57b3d597626c7072b67adc182a9780548e9e3926aaff9a")
        // WePlay product runtime (on12_runtime_build --variant product).
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "82229291e02e1897738031d7dc07d65e6d26d0f78742436ea327d7334094da8e")
        // The same without the locks of draws that have no work (docs/ON12-HOOK-CPU.md).
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "9d26fadf96c1138399207077fc3a1bb193a236171cd51cec74117bb21820f6a4")
        // With ready memory and known pipelines for view changes (docs/ON12-LOADING.md).
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "01dad212e5ed4d47d7c9a63cf4ed6a724b7cef2ce1cc1b8f0edbd1f41b3f9344")
        // Cheaper draws (docs/ON12-DRAW-CPU.md).
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "7a44bfba0d1c2173736847acb6bb1e0d79cd25b2446a86c71ed07e612df45103")) return E_NOINTERFACE;
    wrapper_teardown = WrapperTeardown::Repair(wrapper); // A refusal only leaves the old behaviour; the report shows it.
    ComPtr<ID3DBlob> vs, ps, compiler_error;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_WARNINGS_ARE_ERRORS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hr = D3DCompile(On12SpatialShader, sizeof(On12SpatialShader) - 1, "on12_spatial_pass.hlsl", nullptr, nullptr, "VS", "vs_5_0", flags, 0, &vs, &compiler_error);
    if (FAILED(hr)) return hr;
    compiler_error.Reset(); hr = D3DCompile(On12SpatialShader, sizeof(On12SpatialShader) - 1, "on12_spatial_pass.hlsl", nullptr, nullptr, "PS", "ps_5_0", flags, 0, &ps, &compiler_error);
    if (FAILED(hr)) return hr;
    auto candidate = std::unique_ptr<On12Graphics::FrameContext>(new (std::nothrow) On12Graphics::FrameContext); if (!candidate) return E_OUTOFMEMORY;
    hr = candidate->Initialize(device, vs->GetBufferPointer(), vs->GetBufferSize(), ps->GetBufferPointer(), ps->GetBufferSize()); if (FAILED(hr)) return hr;
    device_slots.reserve(40);
    std::unique_ptr<On12Graphics::SceneTargets> next_scene;
    std::unique_ptr<On12Graphics::SceneBoundary> next_boundary;
    if(scene_mode){
        std::memcpy(scene_original.data(),table,sizeof(scene_original));
        next_scene=std::make_unique<On12Graphics::SceneTargets>();next_boundary=std::make_unique<On12Graphics::SceneBoundary>();
        hr=next_scene->Initialize(device,candidate.get(),scene_original,render_width,render_height,output_width,output_height);if(FAILED(hr))return hr;
        next_boundary->Refresh(device);
    }
    if (output_width&&!scene_mode) {
        ComPtr<IDirect3DSwapChain9> chain; D3DPRESENT_PARAMETERS pp{};
        hr = candidate->NativeDevice()->GetSwapChain(0, &chain); if (FAILED(hr)) return hr;
        hr = chain->GetPresentParameters(&pp); if (FAILED(hr)) return hr;
        if (!pp.Windowed || pp.BackBufferWidth != render_width || pp.BackBufferHeight != render_height) return On12Graphics::On12Invalid(901762);
        HMODULE modules[]{GetModuleHandleW(nullptr), GetModuleHandleW(L"vbase90.dll"), GetModuleHandleW(L"vision90.dll")};
        hr = output_window.Initialize(pp.hDeviceWindow, render_width, render_height, output_width, output_height, modules,
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
            1,
#else
            3,
#endif
            InsideRender);
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
        if (FAILED(hr)) std::fprintf(stderr, "output window initialize=%08lx\n", hr);
#endif
        if (FAILED(hr)) return hr;
    }
    device_slots = {{&table[17], table[17], reinterpret_cast<void*>(HookPresent)}, {&table[16], table[16], reinterpret_cast<void*>(HookReset)}};
    if(scene_mode){
        const std::pair<UINT,void*> hooks[]{
            {34,reinterpret_cast<void*>(SceneStretch)},{35,reinterpret_cast<void*>(SceneFill)},
            {37,reinterpret_cast<void*>(SceneSetTarget)},{38,reinterpret_cast<void*>(SceneGetTarget)},
            {39,reinterpret_cast<void*>(SceneSetDepth)},{40,reinterpret_cast<void*>(SceneGetDepth)},
            {43,reinterpret_cast<void*>(SceneClear)},{47,reinterpret_cast<void*>(SceneSetViewport)},{48,reinterpret_cast<void*>(SceneGetViewport)},
            {59,reinterpret_cast<void*>(SceneCreateBlock)},{108,reinterpret_cast<void*>(SceneGetPixel)},{60,reinterpret_cast<void*>(SceneBeginBlock)},{61,reinterpret_cast<void*>(SceneEndBlock)},
            {65,reinterpret_cast<void*>(SceneSetTexture)},{64,reinterpret_cast<void*>(SceneGetTexture)},
            {75,reinterpret_cast<void*>(SceneSetScissor)},{76,reinterpret_cast<void*>(SceneGetScissor)},
            {81,reinterpret_cast<void*>(SceneDraw)},{82,reinterpret_cast<void*>(SceneDrawIndexed)},
            {83,reinterpret_cast<void*>(SceneDrawUp)},{84,reinterpret_cast<void*>(SceneDrawIndexedUp)},
            {92,reinterpret_cast<void*>(SceneVertex)},{94,reinterpret_cast<void*>(SceneSetConstants)},
            {95,reinterpret_cast<void*>(SceneGetConstants)},{107,reinterpret_cast<void*>(ScenePixel)},
            {23,reinterpret_cast<void*>(&StartTimed<23,StartPart::Make,UINT,UINT,UINT,DWORD,D3DFORMAT,D3DPOOL,IDirect3DTexture9**,HANDLE*>)},
            {26,reinterpret_cast<void*>(&StartTimed<26,StartPart::Make,UINT,DWORD,DWORD,D3DPOOL,IDirect3DVertexBuffer9**,HANDLE*>)},
            {27,reinterpret_cast<void*>(&StartTimed<27,StartPart::Make,UINT,DWORD,D3DFORMAT,D3DPOOL,IDirect3DIndexBuffer9**,HANDLE*>)},
            {30,reinterpret_cast<void*>(&StartTimed<30,StartPart::Upload,IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const POINT*>)},
            {31,reinterpret_cast<void*>(&StartTimed<31,StartPart::Upload,IDirect3DBaseTexture9*,IDirect3DBaseTexture9*>)},
            {32,reinterpret_cast<void*>(&StartTimed<32,StartPart::Readback,IDirect3DSurface9*,IDirect3DSurface9*>)}};
        for(const auto& hook:hooks)device_slots.push_back({&table[hook.first],table[hook.first],hook.second});
        ComPtr<IDirect3DStateBlock9> block;hr=device->CreateStateBlock(D3DSBT_ALL,&block);if(FAILED(hr))return hr;
        auto** block_table=*reinterpret_cast<void***>(block.Get());
        if(!Range(block_table,6*sizeof(void*))||!Belongs(block_table,wrapper))return E_NOINTERFACE;
        for(UINT i=0;i<6;++i)if(!Belongs(block_table[i],wrapper))return E_NOINTERFACE;
        block_capture=reinterpret_cast<BlockCall>(block_table[4]);block_apply=reinterpret_cast<BlockCall>(block_table[5]);
        device_slots.push_back({&block_table[4],block_table[4],reinterpret_cast<void*>(SceneCapture)});
        device_slots.push_back({&block_table[5],block_table[5],reinterpret_cast<void*>(SceneApply)});
    }
    original_present = reinterpret_cast<Present>(table[17]); original_reset = reinterpret_cast<Reset>(table[16]);
    size_t patched = 0;
    for (const auto& slot : device_slots) { if (!Patch(slot, true)) { while (patched) Patch(device_slots[--patched], false); device_slots.clear(); if (output_width&&!scene_mode) output_window.Shutdown(); return E_FAIL; } ++patched; }
    admitted = device; owner = GetCurrentThreadId(); context = candidate.release(); settings.enabled = 1;reconstruction_device_ready=scene_extent_ready=true;
    scene=next_scene.release();boundary=next_boundary.release();
    if(scene_mode){native_temporal=new On12Graphics::NativeTemporalLink;native_jitter_hr=native_temporal->Initialize(context->NativeDevice(),GetModuleHandleW(L"d3d9on12.dll"));
        projection_jitter=new On12Graphics::ProjectionJitter;projection_jitter_hr=projection_jitter->Initialize(admitted,SceneOriginal<On12Graphics::ProjectionJitter::Set>(94),SceneOriginal<On12Graphics::ProjectionJitter::Get>(95));
        motion_pose=new On12Graphics::MotionPoseProbe;motion_pose->Initialize();}
    for (auto it = getter_slots.rbegin(); it != getter_slots.rend(); ++it) if (!Patch(*it, false)) { failure = 203; return E_FAIL; }
    Live(); return S_OK;
}
IDirect3DDevice9* __cdecl HookGetter() {
    IDirect3DDevice9* device = original_getter();
    if (!internal && !admitted && !failure) {
        Guard guard; Scope scope;
        try { last_result = Attach(device); if (FAILED(last_result)) failure = 201; Live(); }
        catch (...) { failure = 202; Live(); }
    }
    return device;
}
bool Import(HMODULE module, std::vector<Slot>& slots, const char* requested, void* original, void* replacement) {
    auto* image = reinterpret_cast<unsigned char*>(module); const auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    if (!Range(dos, sizeof(*dos)) || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 64 || dos->e_lfanew > 4096) return false;
    const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    if (!Range(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;
    const DWORD size = nt->OptionalHeader.SizeOfImage;
    auto valid = [&](DWORD rva, size_t bytes) { return rva < size && bytes <= size - rva && Range(image + rva, bytes); };
    const auto imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!valid(imports.VirtualAddress, imports.Size)) return false;
    auto* entries = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(image + imports.VirtualAddress);
    for (size_t n = 0; n < imports.Size / sizeof(*entries) && entries[n].Name; ++n) {
        const auto& e = entries[n]; if (!valid(e.Name, 12)) return false;
        if (_stricmp(reinterpret_cast<char*>(image + e.Name), "vbase90.dll")) continue;
        if (!e.OriginalFirstThunk) return false;
        for (DWORD i = 0; ; ++i) {
            const DWORD offset = i * sizeof(IMAGE_THUNK_DATA32);
            if (!valid(e.OriginalFirstThunk + offset, 4) || !valid(e.FirstThunk + offset, 4)) return false;
            const DWORD thunk = reinterpret_cast<IMAGE_THUNK_DATA32*>(image + e.OriginalFirstThunk + offset)->u1.AddressOfData;
            if (!thunk) break; if (IMAGE_SNAP_BY_ORDINAL32(thunk)) continue;
            if (!valid(thunk, sizeof(WORD) + strlen(requested) + 1)) return false;
            const auto* name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(image + thunk);
            if (std::memcmp(name->Name, requested, strlen(requested) + 1)) continue;
            auto** slot = reinterpret_cast<void**>(image + e.FirstThunk + offset);
            if (*slot != original) return false;
            slots.push_back({slot, *slot, replacement});
        }
    }
    return true;
}
}
