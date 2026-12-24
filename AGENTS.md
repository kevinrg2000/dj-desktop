# Engineering guidance

Read README.md and the specifications in docs/ before implementing. This is an offline-first native Android application, not a web wrapper or remote controller.

- Preferred stack: Kotlin/Jetpack Compose UI; C++/NDK/Oboe engine with narrow JNI interface.
- Never make the UI thread or an independent player responsible for deck synchronization. Native engine owns the sample clock. Real-time callback must be bounded, preallocated, and free of locks, I/O, logging, JNI, allocations, and ML inference.
- Implement in vertical slices with test coverage; start with Phase 0 and two-deck audio, not all advanced UI features.
- Test using allowed local audio supplied by the user, or authorized QA media. No unauthorized fetching, bundled copyrighted tracks, source reconstruction, or generated music as fixtures. Keep inputs private.
- No backend, Internet permission, telemetry, or paid SDK introduced without an explicit decision. Keep original recordings intact; derived edits are non-destructive.
- Verify dependency/model licensing before adoption. Avoid vendor branding or copying another product's interface/assets.
- Use Gradle wrapper, pinned version catalog and repeatable builds; protect signing keys. Never commit credentials or personal media files.
- Verify actual playback and an installable APK; an emulator/mock UI alone is not proof of audio quality or routing.
- Document acceptance criteria and test results accurately, including device limitations, before claiming a feature is done.
