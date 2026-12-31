# Credits

## Eisenmonoxid — thank you ❤️

Warm greetings, a huge thank-you and lots of love to
[Eisenmonoxid](https://github.com/Eisenmonoxid). Your excellent groundwork made
this project possible. Thank you for sharing the tools and helping the community
keep The Settlers 7 alive.

- [S7Patcher](https://github.com/Eisenmonoxid/S7Patcher): the upstream patcher,
  executable definitions and the starting point for this fork.
- [S7Packer](https://github.com/Eisenmonoxid/S7Packer): the archive-format and
  cryptography implementation followed by our archive tools. Its MIT license
  is included at [tools/lan/LICENSE.S7Packer.txt](tools/lan/LICENSE.S7Packer.txt).
  The standalone 1.2 tool with map archive support is also retained, with its
  current MIT license, under [tools/s7packer](tools/s7packer/README.md).

Upstream copyright and MIT terms remain in [LICENSE](LICENSE). WePlay additions
are maintained by R4nd0 and community contributors.

## Graphics and runtimes

Optional graphics translations and bundled runtimes retain their own licenses
and notices in the installer/package. DXVK is developed by
[the DXVK contributors](https://github.com/doitsujin/dxvk).

The experimental On12 pipeline ([docs/ON12-PRODUCT-INTEGRATION.md](docs/ON12-PRODUCT-INTEGRATION.md))
ships, in `Payload/On12/Licenses`:

- a WePlay build of Microsoft's [D3D9On12](https://github.com/microsoft/D3D9On12)
  with [D3D12TranslationLayer](https://github.com/microsoft/D3D12TranslationLayer)
  and [DirectX-Headers](https://github.com/microsoft/DirectX-Headers) (MIT,
  © Microsoft Corporation). It is loaded only by the WePlay game copy and never
  replaces the Windows component. It does not include `dxbcSigner.dll`.
- [dxwrapper](https://github.com/elishacloud/dxwrapper) 1.9.8700.25 by Elisha
  Riedlinger (zlib license and the notices in its `License.txt`).
- The signed AMD FidelityFX loader, upscaler and frame generation DLLs from the
  [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)
  (AMD binary redistribution license), unmodified.

- **NVIDIA DLSS** Super Resolution and Frame Generation 310.9.16 (`nvngx_dlss.dll`, `nvngx_dlssg.dll`), signed and unmodified, from the
  [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS). © NVIDIA Corporation. They may be used only with NVIDIA graphics cards and only as
  part of this package, under the terms in `NVIDIA-DLSS-LICENSE.txt`; they are not covered by this project's MIT license. NVIDIA, NVIDIA RTX
  and GeForce RTX are trademarks of NVIDIA Corporation, which neither sponsors nor endorses this project.

## NEO save reader

The bounded NEO checkpoint reader uses Mark Adler's upstream **puff 2.3**, from
zlib 1.3.1. Its copyright and permissive zlib terms remain in
[puff.h](native/third_party/puff/puff.h). NEO packages include that notice as
`Package/Tools/Licenses/NEO-Logistics-puff.txt`, alongside
`NEO-Logistics-S7Packer.txt`. The release ZIP also supplies both notices in its
`Licenses` directory. No game archives or saves are distributed with the reader.

## Map generator

`mapsmith.exe` ([docs/MAPS.md](docs/MAPS.md)) builds the new maps from the player's own game
files. It is written in Rust; the licence texts of the crates inside are in
[tools/mapsmith/LICENSES.txt](tools/mapsmith/LICENSES.txt) and in the package.

## Branding

The WePlay artwork is generated community artwork. Asset provenance is recorded
in [assets/branding/ASSETS.txt](assets/branding/ASSETS.txt). Game names and
trademarks remain the property of their owners. This project is independent.

## Optional Maximum graphics effects

DH_UBER_RT and DH_UBER_MOTION by AlucardDH (GPL-2.0), SweetFX SMAA by
CeeJayDK and the SMAA authors (MIT), and ReShade common headers (CC0-1.0).
Pinned revisions, complete modified shader sources and licenses are included
in [the effect bundle](tools/midsummer/effects/THIRD-PARTY.md).

The WePlay atmosphere clock bridge uses the official ReShade 6.8.0 SDK
(BSD-3-Clause OR MIT header notices). Its pinned source and retained license
are under [native/third_party/reshade](native/third_party/reshade/LICENSE.txt);
the enabled profile includes `Atmosphere-LICENSE.txt`.
