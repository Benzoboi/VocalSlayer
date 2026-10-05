# GuitarSlayer / VocalSlayer AI

JUCE-based VST3 plugins (Windows):

- **VocalSlayer AI** (`VocalSlayer/`) - modular vocal chain with an AI that analyses a take and fits the chain to the voice. Docs: [VocalSlayer/VOCALSLAYER.md](VocalSlayer/VOCALSLAYER.md)
- **GuitarSlayer** (`Source/`) - guitar processing plugin.

## Build

Requires CMake 3.22+ and Visual Studio 2022 (JUCE 8 is downloaded automatically).

```
cmake -B build
cmake --build build --config Release --target VocalSlayer_VST3
```

Tests: `VocalSlayerTest`, `VocalSlayerAiTest`, `VocalSlayerSnapshot`, `GuitarSlayerTest` (console apps in `tests/`).
