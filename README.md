# DJ Android

Standalone, offline-first professional DJ application for Android. Project working name: **DJ Android**. Inspired by the functional capabilities of professional DJ software, with an original interface and no dependency on desktop DJ software.

## Technical decision

- Android-native UI: Kotlin + Jetpack Compose
- Real-time audio engine: C++17/20 + Android NDK + Oboe
- Local library: Room/SQLite/FTS; Android Storage Access Framework
- Build: Gradle Kotlin DSL + CMake, signed APK; no backend or account required
- Initial scope: two decks, library, waveform, BPM and beatgrid, cues, loops, basic mixer and recording of authorized local audio.

## Specifications

- [Product scope and feature inventory](docs/PRODUCT.md)
- [Software and audio architecture](docs/ARCHITECTURE.md)
- [Roadmap and QA gates](docs/ROADMAP.md)

The repository is in **specification phase**; an APK and application code have not yet been implemented. The first milestone is a measured native-audio spike on an Android phone, followed by a real two-deck APK.

Do not bundle, fetch, or distribute unauthorized audio. Use only user-supplied or authorized local media; keep all processing local by default. License decisions for third-party DSP/model dependencies must be documented before distribution.

Original planning document: [DJ Android — mapa de producto y arquitectura](https://chatgpt.com/space/page_805857c58bb08191aef008d59dfa4430).
