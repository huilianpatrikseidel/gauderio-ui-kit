# Gauderio UI Kit (`guik`)

Framework **exclusivamente de interface gráfica (UI)** desktop em **C++20** multiplataforma (Windows 10/11, macOS 12+, Linux Wayland/X11) com renderização **GPU SDF**, layout **Yoga Flexbox**, tipografia **FreeType + HarfBuzz** (**Jost** & **Space Mono**, SIL OFL 1.1), **4 presets WCAG 2.1 AA+/AAA**, derivação dinâmica de **Accent Color em OKLCH**, **raios universais (`radius.base`)** e loop de energia híbrido (**`< 0.1%` CPU** em repouso).

> **Escopo Estrito (100% UI — Zero DSP / Zero I/O de Mídia):**
> O `guik` não processa áudio, não calcula FFT/LUFS/True-Peak, não abre placa de som (`SDL_AUDIO=OFF`) e não decodifica arquivos RAW/EXIF/WAV/FLAC. Widgets musicais consomem apenas dados prontos via `guik_realtime_sync` e emitem sinais/comandos de interação de volta para a aplicação consumidora.

---

## Arquitetura Modular (Targets CMake)

| Target | Papel | Dependências |
| :--- | :--- | :--- |
| `guik::realtime_sync` | Contratos *lock-free* (`AtomicMeterData`, `LatestFrameMailbox`, `SpscQueue`, `TransportSnapshot`/`TempoMap`, `ParamSyncStore`, `WaveformPeakData`) | C++20 STL apenas (0 deps UI/GPU/Áudio) |
| `guik::core` | `ApplicationContext` (0 singletons), `ThemeManager` (WCAG/OKLCH), `AnimationEngine` (molas $\zeta = 1.0$), `Signal`, `WeakRef`, `TaskPool`, `UndoStack`, `ShortcutManager`, `TextDocument` (UAX #29/#9/#14), `AccessibilityBridge`, 8 primitivos base, 6 componentes de janela (`SplashWindow` com shader procedural) | `SDL3`, `Yoga`, `FreeType`, `HarfBuzz`, `nlohmann_json` |
| `guik::render_sdf` | `GpuSdfRenderer` (D3D11 nativo multi-janela em device único + shaders SDF/Splash), `OffscreenSdfRenderer` (Golden Images PNG), `FontManager`, `SvgAssetCache` | `guik::core` + API gráfica nativa |
| `guik::platform_extras` | `Win32WindowChrome` (`WM_NCHITTEST`/`HTMAXBUTTON` para Windows 11 Snap Layouts, DWM, `ITaskbarList3`), `EmbeddedPluginHostBridge` (CLAP/VST3/AU UI view) | `guik::core` + libs nativas do SO |
| `guik::widgets_std` | 76 widgets desktop/padrão/editores (`ImageViewport`, `ThumbnailGrid`, `DataTable` 100k, `CodeEditor`, `DesignerCanvas`, etc.) | `guik::core`, `guik::render_sdf` |
| `guik::widgets_music` | 24 widgets de interface musical e medição visual (opcional — o **Exif GUI Editor** não precisa linkar!) | `guik::widgets_std`, `guik::realtime_sync` |

---

## Como Compilar e Testar

Por padrão (`-DGUIK_BUILD_SHARED=ON`), todos os módulos do `guik` (`guik_core.dll`, `guik_render_sdf.dll`, `guik_platform_extras.dll`, `guik_widgets_std.dll`, `guik_widgets_music.dll`) e suas dependências de terceiros (`SDL3.dll`, `freetype.dll`, `harfbuzz.dll`, `yoga.dll`) são compilados como **DLLs compartilhadas** lado a lado na pasta de saída, com bibliotecas de importação em `lib/` (e `-DGUIK_BUILD_SHARED=OFF` disponível para builds estáticos opcionais).

```powershell
# Configurar e compilar (Windows Clang/LLVM-MinGW + Ninja — DLLs por padrão)
.\scripts\build.ps1 -RunTests -RunSpikes

# Ou diretamente via CMake Presets
cmake --preset windows-clang-release
cmake --build --preset windows-clang-release

# Executar toda a suíte de testes (incluindo auditoria WCAG 2.1 AA+/AAA e D3D11 GPU Readback)
ctest --preset windows-clang-release --output-on-failure

# Apenas auditoria WCAG obrigatória de CI
.\build\windows-clang-release\guik_tests.exe "[wcag]"

# Executar o aplicativo interativo guik_showcase
.\build\windows-clang-release\guik_showcase.exe
```

---

## Consumo Seletivo por Aplicativo

```cmake
# App 1: Exif GUI Editor (não linka guik::widgets_music)
target_link_libraries(exif_gui_editor PRIVATE guik::widgets_std guik::platform_extras)

# App 2: Decent Sampler Editor (linka também os widgets musicais 100% UI)
target_link_libraries(decent_sampler_editor PRIVATE guik::widgets_music guik::platform_extras)
```

---

## Documentação Completa

Consulte o índice mestre em [docs/README.md](docs/README.md) (12 documentos técnicos + 5 mockups SVG validados + relatório empírico da Fase 0) e o histórico de versões em [CHANGELOG.md](CHANGELOG.md).

---

## Licença

Copyright © 2026 **Huilian Patrik Seidel**.
Distribuído sob a licença **GNU Lesser General Public License v3.0 (LGPL-3.0)**.
