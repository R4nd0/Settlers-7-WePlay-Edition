"""Release edits on top of the mailbox-worker D3D9On12 variant.

The product runtime ships app-local in the WePlay game copy (see
docs/ON12-PRODUCT-INTEGRATION.md). It must not depend on dxbcSigner.dll, whose
license does not allow plain redistribution, and it must not read lab switches.

- Shaders are signed by the OS callback when the OS d3d9.dll provides it, and
  otherwise by WePlay's own DXBC container checksum (native/on12_dxbc_checksum.h,
  verified against compiler output and dxbcSigner.dll) instead of the
  delay-loaded dxbcSigner.dll. Windows build 26300 does not pass the callback.
- The PSO cache trim stays on; the S7_LAB_PSO_TRIM A/B switch is removed.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Applied after on12_water_patch and on12_mailbox_patch, whose exact upstream
# pins already bind these files; each context must occur exactly once.
EDITS = {
    'src/CMakeLists.txt': [(
        'if(TARGET dxbcsigner_static)\r\n'
        '    target_link_libraries(d3d9on12 dxbcsigner_static)\r\n'
        'else()\r\n'
        '    message(STATUS "Adding DxbcSigner NuGet package...")\r\n'
        '    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/../packages.config ${CMAKE_CURRENT_BINARY_DIR}/packages.config COPYONLY)\r\n'
        '    add_library(dxbcsigner INTERFACE IMPORTED GLOBAL)\r\n'
        '    set_target_properties(dxbcsigner PROPERTIES INTERFACE_LINK_LIBRARIES "${CMAKE_BINARY_DIR}/packages/Microsoft.Direct3D.DxbcSigner.1.0.0/build/native/Microsoft.Direct3D.DxbcSigner.targets")\r\n'
        '    set_target_properties(d3d9on12 PROPERTIES LINK_FLAGS "/DELAYLOAD:dxbcSigner.dll")\r\n'
        '    target_link_libraries(d3d9on12 dxbcsigner)\r\n'
        'endif()\r\n',
        '# WePlay product build: no dxbcSigner.dll; see on12_dxbc_checksum.h.\r\n')],
    'src/9on12Shader.cpp': [
        ('#include <DxbcSigner.hpp>\r\n', '#include "on12_dxbc_checksum.h"\r\n'),
        ('                        //Triggers delayload of dxbcSigner.dll\r\n'
         '                        hr = SignDxbc(combinedCode.get(), combinedLength);\r\n',
         '                        // WePlay product build: own DXBC checksum, no dxbcSigner.dll.\r\n'
         '                        hr = static_cast<HRESULT>(WePlayDxbc::Sign(combinedCode.get(), combinedLength));\r\n')],
    'src/9on12PipelineStateCache.cpp': [
        ('        // S7_LAB_PSO_TRIM=0 restores the unbounded upstream behaviour (lab A/B only).\r\n'
         '        static const bool trimDisabled = []() { char value[4] = {}; return GetEnvironmentVariableA("S7_LAB_PSO_TRIM", value, 4) == 1 && value[0] == \'0\'; }();\r\n'
         '        if (psoCacheTrimLimitSize == MAXDWORD && !trimDisabled)\r\n'
         '            psoCacheTrimLimitSize = 8192;\r\n'
         '        if (psoCacheTrimLimitAge == MAXDWORD && !trimDisabled)\r\n'
         '            psoCacheTrimLimitAge = 60000;',
         '        if (psoCacheTrimLimitSize == MAXDWORD)\r\n'
         '            psoCacheTrimLimitSize = 8192;\r\n'
         '        if (psoCacheTrimLimitAge == MAXDWORD)\r\n'
         '            psoCacheTrimLimitAge = 60000;')],
}
ADDED = {'include/on12_dxbc_checksum.h': 'native/on12_dxbc_checksum.h'}
INPUTS = ('tools/graphics_lab/on12_product_patch.py', *ADDED.values())


def patched(name, raw):
    value = raw.decode('utf-8')
    for before, after in EDITS[name]:
        if value.count(before) != 1:
            raise ValueError('Product source context is missing or ambiguous: ' + name)
        value = value.replace(before, after)
    return value.encode('utf-8')


def apply(directory):
    source = directory / 'sources/D3D9On12'
    for name in EDITS:
        path = source / name
        path.write_bytes(patched(name, path.read_bytes()))
    for name, original in ADDED.items():
        path = source / name
        if path.exists():
            raise ValueError('Product source already exists.')
        path.write_bytes((ROOT / original).read_bytes())
