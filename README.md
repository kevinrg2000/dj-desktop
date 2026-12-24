# DJ Desktop

Professional native, local-first DJ application for macOS and Windows. Inspired by professional DJ workflows with an original interface, no required server, subscription or external controller.

Stack: C++20 + JUCE + CMake, SQLite local library, CoreAudio/WASAPI, GitHub Actions. Local .app and .exe first. JUCE distribution licensing must be reviewed before publishing.

- [Product map](docs/PRODUCT.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Roadmap](docs/ROADMAP.md)
- [Engineering standards](AGENTS.md)
- [Multi-agent workflow and launch prompt](docs/AGENT_WORKFLOW.md)

The repository is initialized with documentation and Codex agent profiles. No working application, compiled binaries or measured audio performance yet. First gate: two authorized local files, independent playback, stereo master and crossfader on both platforms. Use the Codex desktop local project as orchestrator, not Dot or five unrelated chats.
