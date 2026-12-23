# Third-party software in Vanguard

- **Dear ImGui** 1.91.9 - MIT License, Copyright (c) 2014-2025 Omar Cornut. Full text: `third_party/imgui/LICENSE.txt`.
  Two small changes were made to its Windows backends so the window can draw at the screen's real resolution on high-DPI displays
  (marked `[Vanguard]` in `third_party/imgui/backends/imgui_impl_win32.cpp` and `imgui_impl_dx11.cpp`).
- **Roboto Medium** (font, embedded in `src/ui/font_roboto.cpp`) - Apache License 2.0, Copyright 2011 The Roboto Project Authors.
  <https://www.apache.org/licenses/LICENSE-2.0>
- **stb_truetype / stb_rect_pack / stb_textedit** (bundled with Dear ImGui) - public domain / MIT, by Sean Barrett and contributors.

Used for music in voice channels:

- **libdave** - MIT License, Copyright (c) 2024 Discord. Discord's end-to-end encryption for voice. `licenses/libdave.txt`
- **mlspp** - BSD 2-Clause License, Copyright (c) 2018 Cisco Systems. `licenses/mlspp.txt`
- **BoringSSL** - OpenSSL, SSLeay, ISC and MIT licences. This product includes software developed by the OpenSSL Project for use
  in the OpenSSL Toolkit (<http://www.openssl.org/>) and cryptographic software written by Eric Young (eay@cryptsoft.com).
  `licenses/boringssl.txt`
- **JSON for Modern C++** - MIT License, Copyright (c) 2013-2022 Niels Lohmann. `licenses/nlohmann-json.txt`
- **Opus** - BSD 3-Clause License, Copyright 2001-2023 Xiph.Org, Skype Limited and others. `licenses/opus.txt`
- **dr_mp3** - public domain / MIT-0, by David Reid. `licenses/dr_mp3.txt`

Everything else in this folder (the bot engine, the Ed25519 / SHA-256 / SHA-512 code, the JSON reader, the window and its pages)
was written for Vanguard.
