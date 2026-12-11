# 09 — Estrutura do Projeto, CMake, Showcase Progressivo e Roadmap (Fases 0 a 5)

Este documento define a árvore de diretórios C++20, o grafo CMake reconciliado com [01-architecture.md](01-architecture.md), a evolução honesta e progressiva do aplicativo **`guik_showcase`**, a matriz de prioridades (`P0`/`P1`/`P2`) e o roadmap em **6 fases (Fase 0 a Fase 5)** com ordenação estrita **base → derivado**.

---

## 1. Estrutura de Diretórios Planejada

```text
gauderio-ui-kit/
├── CMakeLists.txt                     # Projeto raiz C++20 + opções modulares
├── CMakePresets.json                  # Presets Windows (MSVC/Clang), macOS (Clang/Metal), Linux (GCC/Clang)
├── LICENSE / LICENSE-FONTS.txt        # MIT para o framework + aviso SIL OFL 1.1 para Jost / Space Mono
├── docs/                              # Documentação completa (01 a 12 + README)
├── assets/
│   ├── fonts/                         # Jost (UI padrão) + Space Mono (Displays/Mono) — SIL OFL 1.1
│   ├── icons/                         # Conjunto base de ícones SVG (ThorVG)
│   └── locales/                       # en-US.json, pt-BR.json
├── shaders/                           # GLSL anotado compilado via sokol-shdc → D3D11/Metal/GL3.3
│   ├── sdf_primitives.glsl            # RoundedBox, NeumorphicBox/Circle, Arc, Shadow, Bezier
│   ├── sdf_color_picker.glsl          # Plano SV, Hue, Alpha, Xadrez procedural
│   ├── sdf_audio_meters.glsl          # LED/VU Meter, Waveform, PianoRoll Grid, Spectrogram LUT
│   ├── sdf_splash_bg.glsl             # Shapes animados procedurais da SplashWindow (6 padrões por matiz OKLCH)
│   └── kawase_blur.glsl               # Dual Kawase Downsample & Upsample
├── include/guik/
│   ├── realtime_sync/                 # Target guik_realtime_sync (ZERO deps UI/GPU e ZERO DSP!)
│   │   ├── atomic_meter_data.hpp      # AtomicMeterData (leituras prontas Peak/RMS/TruePeak/LUFS)
│   │   ├── latest_frame_mailbox.hpp   # Triple Buffer (SpectrumFrame, ScopeFrame, EnvelopeVisualPhase)
│   │   ├── spsc_queue.hpp             # Fila lock-free alinhada a cache-line
│   │   ├── transport_snapshot.hpp     # TransportSnapshot (+ steady_time_ns) + TempoMap/MeterMap (PPQ)
│   │   ├── param_sync_store.hpp       # ParamSyncStore (UI↔App atômico + gestos + anti-feedback)
│   │   └── waveform_peak_data.hpp     # Pirâmide visual imutável de picos min/max/RMS
│   ├── core/                          # Target guik_core
│   │   ├── application.hpp            # ApplicationContext (instanciável, 0 singletons globais!)
│   │   ├── signal.hpp                 # Signal<Args...> FIFO, main-thread affine, re-entrância segura
│   │   ├── weak_ref.hpp               # WidgetId + WidgetRegistry + WeakRef<T>
│   │   ├── theme_tokens.hpp           # ThemeTokens (sRGB), OKLCH Accent derivation, 4 presets, JSON I/O
│   │   ├── animation.hpp              # AnimationEngine (Easing, Springs zeta=1.0, 30fps decorative cap)
│   │   ├── task_pool.hpp              # MainThreadExecutor + TaskPool (prioridades, cancelamento)
│   │   ├── command_undo.hpp           # CommandRegistry, UndoStack (coalescing), ShortcutManager (scancodes)
│   │   ├── i18n.hpp                   # StringTable + Locale formatting + RTL
│   │   ├── irenderer.hpp              # Interface abstrata IRenderer (desacopla core de sokol_gfx)
│   │   ├── text/                      # TextDocument, TextLayout (libgrapheme/SheenBidi/libunibreak)
│   │   ├── a11y/                      # AccessibilityBridge (AccessKit)
│   │   ├── window/                    # WindowManager, Window, TitleBar, WorkspaceSwitcher, WindowControls, DialogWindow, SplashWindow
│   │   └── primitives/                # Widget, Control, InputControl, RangeControl, OverlayBase, MenuBase, ScrollView, VirtualScrollView, InteractivePlotCanvas
│   ├── render/                        # Target guik_render_sdf
│   │   ├── sdf_renderer.hpp           # Implementação GPU (sokol_gfx ou RHI próprio), damage regions, layer cache
│   │   ├── offscreen_renderer.hpp     # Backend headless para testes Golden Image no CI
│   │   ├── kawase_blur.hpp            # Dual Kawase 1/4 res + CaptureOnOpen snapshot
│   │   ├── svg_cache.hpp              # ThorVG LRU atlas (MonochromeMask + FullColor + Lottie)
│   │   └── font_manager.hpp           # FreeType (Grayscale AA) + HarfBuzz + GlyphAtlas
│   ├── platform/                      # Target guik_platform_extras
│   │   ├── win32_chrome.hpp           # Subclass WM_NCHITTEST/HTMAXBUTTON (Win11 Snap), ITaskbarList3
│   │   ├── macos_bridge.hpp           # NSMenu bridge, NSDockTile, FullSizeContentView
│   │   ├── linux_csd.hpp              # Wayland/X11 shadows, XDG Portal accent/theme
│   │   └── plugin_view.hpp            # NativeWindowView para embedding de UI (CLAP/VST3/AU)
│   ├── widgets/
│   │   ├── layout/                    # Container, Label, Divider, Image, Card, Accordion, Splitter, DockManager, DataTable, TreeView, ThumbnailGrid, ImageViewport, MapView, TaskQueuePanel, CodeEditor, DesignerCanvas, ...
│   │   ├── overlays/                  # Overlay, Dialog, Lightbox, Popup, PopupTip, Tooltip, ExpandableMenu, DropdownMenu, ContextualMenu, Submenu, SideSheet, Snackbar, Badge, Icon, ProgressIndicator, ProgressBar, Spinner, ...
│   │   ├── inputs/                    # Button, SplitButton, SegmentedButton, StateSwitchControl, Toggle, Checkbox, RadioButton, Textbox, DropdownList, ComboBox, Listbox, InputStepper, Slider, Knob, CurveEditor, Picker, ColorPicker, DatePicker, CalendarPicker, TagInput, PathPicker, ...
│   │   └── music/                     # VirtualKeyboard, ChannelFader, PanControl, DrumPadGrid, XYPad, ChannelStateControls, MixerStrip, KeyZoneEditor, TransportDisplay, TransportControls, TimelinePlayhead, TimelineRuler, WaveformDisplay, PianoRoll, StepSequencer, AutomationLane, EqualizerGraph, ADSREnvelopeEditor, LfoEditor, RoutingMatrix, LevelMeter, SpectrumAnalyzer, Spectrogram, OscilloscopePhaseMeter
│   └── guik.hpp
├── src/                               # Implementação espelhando include/guik/
├── spikes/                            # Fase 0: protótipos descartáveis de risco (multi-janela, Win11 Snap, Wayland CSD, texto/IME, benchmarks)
├── apps/
│   └── showcase/                      # Aplicativo progressivo guik_showcase (100% UI + gerador mock visual)
└── tests/                             # Catch2: WCAG contrast, unitários (RangeControl, SpscQueue, TripleBuffer, Undo, Layout), golden images, event replay
```

---

## 2. Targets CMake Modulares (DAG Estrito — 100% UI)

| Target CMake | Dependências Diretas | Consumido por |
| :--- | :--- | :--- |
| **`guik_realtime_sync`** | C++20 STL apenas (**0 deps UI/GPU/Áudio**) | Threads produtoras do app, `guik_widgets_music`, `guik_tests` |
| **`guik_core`** | `SDL3`, `Yoga`, `AccessKit`, `libgrapheme`, `SheenBidi`, `libunibreak` | `guik_render_sdf`, `guik_platform_extras`, `guik_widgets_std`, `guik_tests` |
| **`guik_render_sdf`** | `guik_core`, `sokol_gfx` *(ou RHI próprio)*, `ThorVG`, `FreeType`, `HarfBuzz` | `guik_widgets_std`, `guik_tests` (via `OffscreenSdfRenderer`) |
| **`guik_platform_extras`** | `guik_core`, libs nativas do SO (`dwmapi`/`comctl32`, `Cocoa`, `D-Bus`) | Aplicações desktop e UIs embarcadas |
| **`guik_widgets_std`** | `guik_core`, `guik_render_sdf` | **Exif GUI Editor**, **Decent Sampler Editor**, `guik_widgets_music`, `guik_tests` |
| **`guik_widgets_music`** | `guik_widgets_std`, `guik_realtime_sync` | **Decent Sampler Editor**, `guik_showcase`, `guik_tests` *(Exif Editor NÃO linka!)* |
| **`guik_showcase`** | `guik_widgets_music`, `guik_platform_extras` | Executável interativo de demonstração e teste comportamental |
| **`guik_tests`** | `guik_widgets_music`, `guik_realtime_sync`, `guik_render_sdf` (offscreen), `Catch2` | CI (unitários, WCAG contrast, golden images, event replay, orçamento perf) |

---

## 3. Evolução Progressiva e Realista do `guik_showcase`

Em vez de pressupor widgets de fases futuras já na Fase 1, o `guik_showcase` evolui em etapas alinhadas às entregas reais:

- **Showcase 1a (Mínimo — 1 janela nativa):** renderiza cartões de teste SDF (bordas, sombras, neumorfismo `erf()`, curvas Bézier, Kawase blur), barra de troca ao vivo dos **4 presets** (`Dark` / `Light` / `Neumorphic` / `HighContrast`) + seleção de **Accent Color (OKLCH)** + slider de `user_ui_scale` (`75%–200%`), overlay de debug Yoga (`F12`) e HUD de telemetria (`SLEEPING <0.1% CPU` vs `ACTIVE`, FPS, draw calls, DPI).
- **Showcase 1b (Multi-Janela + Chrome Customizado):** ativa `Window` com borda customizada (`TitleBar`, `WorkspaceSwitcher`, `WindowControls`), botão para abrir `DialogWindow` em 2º monitor, testes de texto BiDi/IME/grafemas/AccessKit e primeiros primitivos (`Overlay`, `StateSwitchControl`, `ProgressIndicator`, `ExpandableMenu`, `Picker`, `ScrollView`).
- **Showcase 2 (Desktop Completo + Protótipo *Exif GUI Editor*):** incorpora `MenuBar`, `NavigationMenu`, `Splitter`, `PropertyGrid` (inspetor de estados/propriedades ao vivo), `ColorPicker`, console de eventos, `ThumbnailGrid`, `ImageViewport` (tiling 50 MP + ICC) e aba **Exif Prototype**.
- **Showcase 3 (Interface Musical + Protótipo *Decent Sampler Editor*):** incorpora um **Gerador de Dados Mock Visuais** (puramente matemático — curvas senoidais/barras fictícias sem áudio nem placa de som) alimentando `guik_realtime_sync` para testar o comportamento visual da aba **Decent Sampler Prototype** (`VirtualKeyboard`, `KeyZoneEditor`, `WaveformDisplay`, `Knob` neumórfico, `ADSREnvelopeEditor`, `DesignerCanvas`, `CodeEditor`, `EqualizerGraph`, `LevelMeter`, `SpectrumAnalyzer`).
- **Showcase 4 (Catálogo Total + Editor de Tema JSON):** inclui widgets `P1`/`P2`, `DockManager`, `MapView`, `PianoRoll`, `Spectrogram`, `RoutingMatrix` e exportador JSON de temas.

---

## 4. Roadmap Revisado (Fases 0 a 5 — Riscos Primeiro, Bases Antes de Derivados)

### Fase 0 — Spikes de Risco Arquitetural e Benchmarks Empíricos *(1–2 semanas, código descartável em `spikes/`)*
Antes de comprometer o design do núcleo, validar os 5 maiores riscos técnicos em código mínimo real:
1. **Spike Multi-Janela GPU:** abrir 2 janelas com `sokol_gfx` compartilhando textura/atlas no Windows (D3D11 FL `10_0+`), macOS (Metal) e Linux (GL 3.3 / Wayland). *Decisão Go/No-Go:* confirmar `sokol_gfx` vs. RHI próprio fino atrás de `IRenderer`.
2. **Spike Chrome Customizado por SO:** validar `WM_NCHITTEST` / `HTMAXBUTTON` (Win11 Snap Layouts via subclass), `NSWindowStyleMaskFullSizeContentView` (macOS) e sombra SDF + margem transparente de resize no **Wayland/GNOME**.
3. **Spike Texto + IME + BiDi:** integrar `FreeType` + `HarfBuzz` + `libgrapheme` + `SheenBidi` + `libunibreak` + `SDL_SetTextInputArea` (acentuação morta ABNT2 + CJK).
4. **Spike Sincronização Lock-Free + Wake-Up:** validar `Armed-Poll` (20 Hz → 60 Hz → Sleeping) + `LatestFrameMailbox` + `TransportSnapshot` com interpolação visual por timestamp sem mutex na thread produtora.
5. **Benchmarks em Hardware Alvo:** medir em GPU integrada modesta (ex.: Intel HD antiga) o custo real de 100 knobs SDF neumórficos, Dual Kawase 1/4 res, zoom em waveform e tamanho do binário estático (estabelecendo a baseline dos orçamentos de [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#42-orçamento-de-performance-metas-empíricas-para-a-fase-0-e-ci)).

---

### Fase 1a — Fundação Single-Window, Render SDF, Temas WCAG/OKLCH e Transversais
- Targets `guik_realtime_sync`, `guik_core`, `guik_render_sdf` (incluindo `OffscreenSdfRenderer`) e `guik_tests`.
- `ApplicationContext` (zero singletons globais), `Signal` seguro contra re-entrância, `WidgetRegistry`/`WeakRef<T>`, `MainThreadExecutor` + `TaskPool`.
- `SdfRenderer` (todos os primitivos SDF em espaço Linear RGB, *damage regions*, *static layer caching*, group opacity FBO, `DualKawaseBlurPass` com `CaptureOnOpen`).
- `ThemeManager` com os **4 presets WCAG** (`Dark Studio`, `Light Daylight`, `Soft Neumorphic`, `High Contrast`), derivação **OKLCH de `AccentColor`**, import/export JSON e **teste `guik_tests --wcag` ativo no CI desde o dia 1**.
- `AnimationEngine` (molas criticamente amortecidas $\zeta = 1.0$, teto de 30 FPS para decorativos, `reduced_motion`).
- `EventRouter` (*Capture → Target → Bubble*), `FocusManager`, `UndoStack`, `ShortcutManager` (escopos + scancodes), `StringTable` (i18n `en-US`/`pt-BR` + RTL) e integração base **AccessKit**.
- `Showcase 1a` + benchmarks automáticos no CI.

---

### Fase 1b — Multi-Janela, Chrome Customizado, Texto Completo e **Todas as Classes Base**
- `WindowManager` multi-janela, HiDPI Per-Monitor/Fracionário (*pixel snapping*, `effect.user_ui_scale`), *Live Resize* (`SDL_AddEventWatch`), `Window`, `TitleBar`, `WorkspaceSwitcher`, `WindowControls`, `DialogWindow` + `guik_platform_extras`.
- Pipeline completo `ThorVG` (`SvgAssetCache`) + `FontManager` (Grayscale AA + fallback + Emoji) + `TextDocument` / `TextLayout`.
- **Todas as classes base e abstratas antes de qualquer derivado:**
  - `Widget`, `Control`, `InputControl`, `RangeControl`, `OverlayBase`, `MenuBase`, `ScrollView`, `VirtualScrollView` (1D/2D + alturas variáveis), `InteractivePlotCanvas`;
  - Bases concretas de herança: **`Overlay`**, **`StateSwitchControl`**, **`ProgressIndicator`**, **`ExpandableMenu`**, **`Picker`**.
- `Showcase 1b` + primeiros testes *Golden Image* em `100%`/`125%`/`150%`/`200%`.

---

### Fase 2 — Widgets `P0` Desktop Compartilhados + Validação **Exif GUI Editor**
- **Básicos & Layout (`P0`):** `Container`, `Label`/`RichText`, `Divider`, `Image`, `Card`, `Accordion`, `Splitter`, `Scrollbar`, `StatusBar`, `Toolbar`, `TabBar`, `MenuBar`, `NavigationMenu`, `Breadcrumbs`, `TreeView`/`TreeTable`, `DataTable`/`PropertyGrid` (`RowId` estável + altura variável).
- **Overlays & Feedback (`P0`):** `Dialog`, `Popup`, `Tooltip`, `DropdownMenu`, `ContextualMenu`, `Submenu`, `Snackbar`, `Badge`, `Icon`, `ProgressBar`, `Spinner`.
- **Inputs & Pickers (`P0`):** `Button`, `SplitButton`, `SegmentedButton`, `Toggle`, `Checkbox`, `RadioButton`, `Textbox`, `DropdownList`, `ComboBox`, `Listbox`, `InputStepper`, `Slider`, `ColorPicker`, `DatePicker` (modo EXIF), `CalendarPicker`, `TagInput`/`Chip`, `PathPicker`.
- **Especializados Exif (`P0`):** `ThumbnailGrid` (2D assíncrona), `ImageViewport` (tiling 50–100 MP + mipmaps + ICC + 1:1 físico), `TaskQueuePanel`.
- **Marco:** protótipo funcional do **Exif GUI Editor** no `Showcase 2`, validando `< 0.1%` CPU em repouso, 100k linhas e foto de 60 MP.

---

### Fase 3 — Widgets `P0` de Interface Musical & Medição Visual + Validação **Decent Sampler Editor**
- **Controles & Zonas (`P0`):** `Knob` (unificado: Arc/Dots/Neumorphic + `ParamSyncStore`), `VirtualKeyboard` (neumórfico + scancodes), `ChannelFader`, `PanControl`, `ChannelStateControls` (WCAG + hachura `MuteImplicit`), `KeyZoneEditor` (Tecla × Velocity × Round-Robin), `TransportDisplay` (LCD tabular + `TransportSnapshot`), `TransportControls`.
- **Editores & Visualização (`P0` + `SplashWindow`):** `SplashWindow` (SDF arredondada + fundo transparente + blur mascarado + shader procedural animado por matiz OKLCH da `AccentColor` + `postProgress`), `CodeEditor` (XML `.dspreset` + diagnósticos), `DesignerCanvas` (WYSIWYG com handles e guias inteligentes), `TimelinePlayhead` (PPQ + interpolação visual), `TimelineRuler` (`TempoMap`/`MeterMap`), `WaveformDisplay` (`WaveformPeakData` + zero-crossing + loop crossfade + slices), `EqualizerGraph` (curva visual via `curve_evaluator` + `slope`), `CurveEditor` + `ADSREnvelopeEditor` (DAHDSR), `LevelMeter` (balísticas visuais IEC/VU/TruePeak/LUFS sobre leituras prontas), `SpectrumAnalyzer` (`LatestFrameMailbox`).
- **Marco:** protótipo funcional do **Decent Sampler Editor** no `Showcase 3` alimentado pelo **Gerador de Dados Mock Visuais** (zero áudio/DSP) rodando a 60 FPS estáveis e validando o orçamento de GPU/CPU.

---

### Fase 4 — Widgets `P1` Complementares & `P2` Sob Demanda
- **Tier `P1` (alto valor desktop/áudio):** `DockManager` (tear-off + layout JSON), `MapView` (GPS com `IMapTileProvider`), `RenamePatternEditor`, `NavigationBar`, `Link`, `Lightbox`, `PopupTip`, `SideSheet`, `SkeletonScreen`, `DrumPadGrid`, `XYPad`, `MixerStrip`, `PianoRoll`, `StepSequencer`, `AutomationLane`, `LfoEditor`, `RoutingMatrix` (grade + cabos Bézier), `Spectrogram`, `OscilloscopePhaseMeter`.
- **Tier `P2` (padrões mobile/web — implementados estritamente sob demanda para proteger o cronograma desktop):** `DrawerMenu`, `Ribbon`, `AnchorLink`, `BackToTopButton`, `Carousel`, `Megamenu`, `PieMenu`, `BottomSheet`, `FloatingButton`, `WheelPicker`, `WheelDatePicker`.

---

### Fase 5 — Plataforma, Distribuição e Plugin Hosting (CLAP / VST3 / AU)
- Empacotamento nativo por SO (instaladores MSIX/InnoSetup, `.dmg` + assinatura/notarização Apple, AppImage/Flatpak Linux).
- Relatório de crash (*minidump* opt-in / Breakpad ou Crashpad) e canal de atualização automática (Sparkle/WinSparkle ou verificador leve).
- Suporte completo a **Plugin Hosting (`NativeWindowView` + `WindowChromeMode::EmbeddedPlugin`)** para **CLAP, VST3 e AU**, garantindo múltiplas instâncias simultâneas no mesmo DAW sem estado global.
