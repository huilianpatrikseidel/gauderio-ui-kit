# Gauderio UI Kit (`guik`) — Documentação Técnica Oficial

**Gauderio UI Kit** (`namespace gauderio::ui`, alias `guik::`) é um framework **exclusivamente de interface gráfica (UI)** desktop em **C++20** para **Windows (10+, D3D11 FL 10_0+), macOS (12+, Metal) e Linux (Wayland/X11, OpenGL 3.3 Core)**, construído sobre **renderização GPU SDF**, **SDL3**, **Yoga**, **ThorVG**, **FreeType + HarfBuzz + libgrapheme + SheenBidi + libunibreak** e **AccessKit**.

> **Fronteira Estrita de Escopo (100% UI — Zero DSP / Zero I/O de Mídia):**
> O `guik` cuida **exclusivamente de apresentação, layout, entrada e interação visual**. Ele **não** processa áudio, **não** calcula FFT/LUFS/True-Peak, **não** aplica filtros de áudio, **não** gera som MIDI e **não** decodifica arquivos RAW/EXIF/WAV/FLAC. Widgets musicais e visuais apenas **exibem dados prontos** fornecidos pela aplicação consumidora (arrays de picos, bins de espectro, leituras em dB, curvas) e emitem eventos de interação de volta para a aplicação.

> **Fonte Única de Verdade (Contagens Reconciliadas):**
> - **12 documentos técnicos** (`01` a `12`) + este índice (`README.md`) + **5 mockups SVG** (`docs/mockups/`).
> - **114 entradas catalogadas** no total:
>   - **8** primitivos arquiteturais base ([03](03-core-primitives.md));
>   - **6** componentes de janela e borda customizada ([10](10-window-management.md));
>   - **100** widgets concretos (**76** padrão/desktop/editores em [04](04-widgets-layout-navigation.md)–[06](06-widgets-inputs-controls.md) + **24** de interface musical/visualização em [07](07-widgets-audio-controls.md)–[08](08-widgets-audio-timeline-dsp.md)), priorizados em **`70 P0`**, **`19 P1`** e **`11 P2` (sob demanda)**.

---

## Mapa da Documentação (12 Documentos)

| Documento | Escopo |
| :--- | :--- |
| [01-architecture.md](01-architecture.md) | DAG modular CMake, linha de base de hardware, loop híbrido (`Sleeping` `< 0.1%` / `ArmedSilent` / `ActiveVSync`), shaders SDF, *damage regions*, cache de camada estática, mapeamento Dual Kawase + `CaptureOnOpen`, Grayscale AA e HiDPI. |
| [02-design-tokens.md](02-design-tokens.md) | Contrato tipado `ThemeTokens` (sRGB API / Linear GPU / OKLab-OKLCH), **sistema de Accent Color (OKLCH)**, pares `on_*` validados **WCAG 2.1**, **4 presets** (`Dark Studio`, `Light Daylight`, `Soft Neumorphic`, `High Contrast`) e molas criticamente amortecidas ($\zeta = 1.0$). |
| [03-core-primitives.md](03-core-primitives.md) | **8 primitivos base**, política de ownership (`WidgetPtr` / `WeakRef<T>`), convenção estrita de nomenclatura (`onValueChanged`/`onValueCommitted`/`onSelectionChanged`/`onOpenChanged`/`onBeforeClose`) e `ControlState` derivado. |
| [04-widgets-layout-navigation.md](04-widgets-layout-navigation.md) | **30 widgets** de Layout, Exibição Básica, Navegação, Docking, Tabelas/Árvores, Mídia (`ImageViewport` 50–100 MP com tiling/ICC, `ThumbnailGrid`, `MapView`) e Editores (`CodeEditor`, `DesignerCanvas`). |
| [05-widgets-overlays-feedback.md](05-widgets-overlays-feedback.md) | **21 widgets** de Overlays, Menus Flutuantes, Iconografia SVG/Lottie (ThorVG), Badges e Progresso (com teto de 30 FPS em decorativos). |
| [06-widgets-inputs-controls.md](06-widgets-inputs-controls.md) | **25 widgets** de Botões, Chaves, Texto, Seletores, **`Knob` unificado (padrão + neumórfico)**, **`CurveEditor`** (ex-Matriz 2D), Pickers, `TagInput`, `PathPicker` e `RenamePatternEditor`. |
| [07-widgets-audio-controls.md](07-widgets-audio-controls.md) | **10 widgets de interface musical** (somente UI): Controles, `PanControl`, `MixerStrip`, `KeyZoneEditor` (Tecla × Velocity × Round-Robin), Canal (WCAG + hachura `MuteImplicit`) e Transporte. |
| [08-widgets-audio-timeline-dsp.md](08-widgets-audio-timeline-dsp.md) | **14 widgets de visualização/timeline musical** (somente UI — consomem dados prontos do app): **ticks PPQ inteiros + `TempoMap`/`MeterMap`**, `WaveformDisplay` (zero-crossing + loop crossfade + slices), `EqualizerGraph` (curva visual + `slope`), `LfoEditor`, `Spectrogram` e `LevelMeter` (balísticas visuais IEC/VU/TruePeak/LUFS). |
| [09-roadmap-and-project-structure.md](09-roadmap-and-project-structure.md) | Árvore de diretórios completa, targets CMake (incluindo **`guik_realtime_sync`** de data-feed genérico), `guik_showcase` progressivo e **Roadmap Fases 0 a 5** (Spikes de risco → 1a → 1b → P0 Exif → P0 Sampler → P1/P2 → Distribuição/Plugins). |
| [10-window-management.md](10-window-management.md) | **6 componentes de janela** com borda customizada padrão (incluindo **`SplashWindow`** SDF transparente com blur mascarado e shapes animados procedurais por `AccentColor`), Win11 Snap Layouts (`WM_NCHITTEST`/`HTMAXBUTTON`), Wayland CSD (sombra SDF + margem transparente), macOS Cocoa, HiDPI Per-Monitor e `EmbeddedPlugin`. |
| [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md) | Motor de texto (`libgrapheme`, `SheenBidi`, `libunibreak`, `HarfBuzz`, `FreeType`), eventos *Capture/Target/Bubble*, foco, `UndoStack`, `ShortcutManager` (escopos + scancodes), **AccessKit**, i18n/RTL, ownership e licenças. |
| [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md) | `MainThreadExecutor`, `TaskPool`, primitivas genéricas de **data-feed em tempo real (`guik_realtime_sync`)** para UI 60 FPS sem travar threads externas (*Armed-Poll*, `LatestFrameMailbox`, `ParamSyncStore` anti-feedback), plataforma/plugins (**CLAP/VST3/AU**) e CI (WCAG, Golden Images, Orçamentos). |

---

## Mockups Vetoriais SVG (`docs/mockups/`)

| Mockup | O que Valida Visualmente |
| :--- | :--- |
| [01-window-chrome-and-dialog.svg](mockups/01-window-chrome-and-dialog.svg) | Borda customizada padrão `44 dp` (`Jost` minúsculas sem ícone, `MenuBar`, abas `WorkspaceSwitcher` marcadas somente por linha `2 dp`, `WindowControls`), `DialogWindow` de configurações (Tema, Accent Color, Raio Global, Escala), variação **Light Daylight**, estado **Inativo** e **macOS Adaptive**. |
| [02-core-controls-and-inputs.svg](mockups/02-core-controls-and-inputs.svg) | Comparativo lado a lado **Dark Studio** vs. **Light Daylight** com tokens WCAG 2.1 AA+ (`Jost` / `Space Mono`, `radius.base = 4 dp`). |
| [03-music-neumorphic-controls.svg](mockups/03-music-neumorphic-controls.svg) | Estética plana sóbria de estúdio com contorno `AccentSubtle` (100% coesa, sem gradientes 3D nem sombras): `TransportControls`, LCD (`Space Mono`), `Knob` plano (`FlatArc`/`FlatTicks`/`ArcWithValue`), `MixerStrip` (`ChannelFader` plano com trilho ativo, `PanControl`, `LevelMeter`, `ChannelStateControls`), `XYPad`, `DrumPadGrid` e `VirtualKeyboard` arquitetural. |
| [04-curves-waveform-and-exif-preview.svg](mockups/04-curves-waveform-and-exif-preview.svg) | Os dois domínios com o mesmo Design System: `WaveformDisplay`, `ADSREnvelopeEditor`, `EqualizerGraph` + `SpectrumAnalyzer` (Decent Sampler) e `ImageViewport`, `DataTable` EXIF e `CurveEditor` (Exif Editor). |
| [05-splash-screen.svg](mockups/05-splash-screen.svg) | **`SplashWindow`** (Dark Studio + Light Daylight): labels na base, versão limpa sem caixa (`Space Mono`), contorno `AccentSubtle` e **shapes animados procedurais via GPU shader** variando por matiz OKLCH da `AccentColor` (`SilkRibbons` no Laranja, `AuroraFlow` no Azul). |

---

## Índice Mestre & Matriz Widget × App × Prioridade (114 Entradas)

Legenda de Aplicação: **`Ambos`** (Exif + Sampler), **`Exif`** (Exif GUI Editor), **`Sampler`** (Decent Sampler Editor), **`Opcional`** (padrão geral/mobile sob demanda).

### Primitivos Arquiteturais Base — 8 entradas ([03-core-primitives.md](03-core-primitives.md))
| # | Primitivo | Classe C++20 | Fase | Apps |
| :-: | :--- | :--- | :-: | :--- |
| P1 | Control | `guik::Control` | 1b | Ambos |
| P2 | Input Control | `guik::InputControl` | 1b | Ambos |
| P3 | Range Control | `guik::RangeControl` | 1b | Ambos |
| P4 | Overlay (Base) | `guik::OverlayBase` | 1b | Ambos |
| P5 | Menu (Base) | `guik::MenuBase` | 1b | Ambos |
| P6 | Interactive Plot Canvas | `guik::InteractivePlotCanvas` | 1b | Ambos |
| P7 | Scroll View (Não-Virtualizado) | `guik::ScrollView` | 1b | Ambos |
| P8 | Virtual Scroll View (1D/2D) | `guik::VirtualScrollView` | 1b | Ambos |

### Janelas e Borda Customizada Padrão — 6 entradas ([10-window-management.md](10-window-management.md))
| # | Componente | Classe C++20 | Fase | Apps |
| :-: | :--- | :--- | :-: | :--- |
| W1 | Janela Principal | `guik::Window` | 1b | Ambos |
| W2 | Barra de Título Customizada | `guik::TitleBar` | 1b | Ambos |
| W3 | Seletor de Áreas de Trabalho | `guik::WorkspaceSwitcher` | 1b | Ambos |
| W4 | Controles de Janela | `guik::WindowControls` | 1b | Ambos |
| W5 | Janela de Diálogo OS-Level | `guik::DialogWindow` | 1b | Ambos |
| W6 | Tela de Carregamento Transparente | `guik::SplashWindow` | 3 | Sampler *(Opcional)* |

### Layout, Exibição, Navegação, Dados, Mídia e Editores — 30 widgets ([04-widgets-layout-navigation.md](04-widgets-layout-navigation.md))
| # | Widget | Classe C++20 | Tier | Fase | Apps |
| :-: | :--- | :--- | :-: | :-: | :--- |
| 1 | Container | `guik::Container` | `P0` | 2 | Ambos |
| 2 | Label / RichText | `guik::Label` | `P0` | 2 | Ambos |
| 3 | Divider | `guik::Divider` | `P0` | 2 | Ambos |
| 4 | Image | `guik::Image` | `P0` | 2 | Ambos |
| 5 | Card | `guik::Card` | `P0` | 2 | Ambos |
| 6 | Accordion | `guik::Accordion` | `P0` | 2 | Ambos |
| 7 | Splitter | `guik::Splitter` | `P0` | 2 | Ambos |
| 8 | Dock Manager | `guik::DockManager` | `P1` | 4 | Ambos |
| 9 | Scrollbar | `guik::Scrollbar` | `P0` | 2 | Ambos |
| 10 | Status Bar | `guik::StatusBar` | `P0` | 2 | Ambos |
| 11 | Toolbar / ButtonGroup | `guik::Toolbar` | `P0` | 2 | Ambos |
| 12 | Tab Bar (Tabs) | `guik::TabBar` | `P0` | 2 | Ambos |
| 13 | Menu Bar | `guik::MenuBar` | `P0` | 2 | Ambos |
| 14 | Navigation Bar | `guik::NavigationBar` | `P1` | 4 | Ambos |
| 15 | Navigation Menu | `guik::NavigationMenu` | `P0` | 2 | Ambos |
| 16 | Drawer Menu | `guik::DrawerMenu` | `P2` | 4 | Opcional |
| 17 | Ribbon | `guik::Ribbon` | `P2` | 4 | Opcional |
| 18 | Breadcrumbs | `guik::Breadcrumbs` | `P0` | 2 | Ambos |
| 19 | Link (Hyperlink) | `guik::Link` | `P1` | 4 | Ambos |
| 20 | Anchor Link | `guik::AnchorLink` | `P2` | 4 | Opcional |
| 21 | Back-to-Top Button | `guik::BackToTopButton` | `P2` | 4 | Opcional |
| 22 | Carousel | `guik::Carousel` | `P2` | 4 | Opcional |
| 23 | Data Table / Property Grid | `guik::DataTable` | `P0` | 2 | Ambos |
| 24 | Tree View / Tree Table | `guik::TreeView` | `P0` | 2 | Ambos |
| 25 | Thumbnail Grid (2D) | `guik::ThumbnailGrid` | `P0` | 2 | Exif |
| 26 | Image Viewport (Tiling/ICC) | `guik::ImageViewport` | `P0` | 2 | Exif |
| 27 | Map View (GPS) | `guik::MapView` | `P1` | 4 | Exif |
| 28 | Task Queue Panel | `guik::TaskQueuePanel` | `P0` | 2 | Exif |
| 29 | Code Editor (XML/JSON) | `guik::CodeEditor` | `P0` | 3 | Sampler |
| 30 | Designer Canvas (WYSIWYG) | `guik::DesignerCanvas` | `P0` | 3 | Sampler |

### Overlays, Menus Flutuantes e Feedback — 21 widgets ([05-widgets-overlays-feedback.md](05-widgets-overlays-feedback.md))
| # | Widget | Classe C++20 | Tier | Fase | Apps |
| :-: | :--- | :--- | :-: | :-: | :--- |
| 31 | Overlay *(base concreta)* | `guik::Overlay` | `P0` | 1b | Ambos |
| 32 | Dialog | `guik::Dialog` | `P0` | 2 | Ambos |
| 33 | Lightbox | `guik::Lightbox` | `P1` | 4 | Exif |
| 34 | Popup (Popover) | `guik::Popup` | `P0` | 2 | Ambos |
| 35 | Popup Tip | `guik::PopupTip` | `P1` | 4 | Ambos |
| 36 | Tooltip | `guik::Tooltip` | `P0` | 2 | Ambos |
| 37 | Expandable Menu *(base concreta)* | `guik::ExpandableMenu` | `P0` | 1b | Ambos |
| 38 | Dropdown Menu | `guik::DropdownMenu` | `P0` | 2 | Ambos |
| 39 | Contextual Menu | `guik::ContextualMenu` | `P0` | 2 | Ambos |
| 40 | Submenu | `guik::Submenu` | `P0` | 2 | Ambos |
| 41 | Megamenu | `guik::Megamenu` | `P2` | 4 | Opcional |
| 42 | Pie Menu (Radial) | `guik::PieMenu` | `P2` | 4 | Opcional |
| 43 | Side Sheet (Drawer / Flyout) | `guik::SideSheet` | `P1` | 4 | Ambos |
| 44 | Bottom Sheet | `guik::BottomSheet` | `P2` | 4 | Opcional |
| 45 | Snackbar (Toast) | `guik::Snackbar` | `P0` | 2 | Ambos |
| 46 | Badge | `guik::Badge` | `P0` | 2 | Ambos |
| 47 | Icon (SVG / Lottie) | `guik::Icon` | `P0` | 2 | Ambos |
| 48 | Progress Indicator *(base + Circular)* | `guik::ProgressIndicator` | `P0` | 1b | Ambos |
| 49 | Progress Bar | `guik::ProgressBar` | `P0` | 2 | Ambos |
| 50 | Spinner | `guik::Spinner` | `P0` | 2 | Ambos |
| 51 | Skeleton Screen | `guik::SkeletonScreen` | `P1` | 4 | Exif |

### Entradas, Seleção, Curvas e Pickers — 25 widgets ([06-widgets-inputs-controls.md](06-widgets-inputs-controls.md))
| # | Widget | Classe C++20 | Tier | Fase | Apps |
| :-: | :--- | :--- | :-: | :-: | :--- |
| 52 | Button | `guik::Button` | `P0` | 2 | Ambos |
| 53 | Split Button | `guik::SplitButton` | `P0` | 2 | Ambos |
| 54 | Segmented Button | `guik::SegmentedButton` | `P0` | 2 | Ambos |
| 55 | Floating Button (FAB) | `guik::FloatingButton` | `P2` | 4 | Opcional |
| 56 | State-Switch Control *(base concreta)* | `guik::StateSwitchControl` | `P0` | 1b | Ambos |
| 57 | Toggle (Switch) | `guik::Toggle` | `P0` | 2 | Ambos |
| 58 | Checkbox (+ CheckboxList) | `guik::Checkbox` | `P0` | 2 | Ambos |
| 59 | Radio Button (+ RadioGroup) | `guik::RadioButton` | `P0` | 2 | Ambos |
| 60 | Textbox | `guik::Textbox` | `P0` | 2 | Ambos |
| 61 | Dropdown List | `guik::DropdownList` | `P0` | 2 | Ambos |
| 62 | Combo Box | `guik::ComboBox` | `P0` | 2 | Ambos |
| 63 | Listbox | `guik::Listbox` | `P0` | 2 | Ambos |
| 64 | Input Stepper | `guik::InputStepper` | `P0` | 2 | Ambos |
| 65 | Slider (Simples e Range Duplo) | `guik::Slider` | `P0` | 2 | Ambos |
| 66 | Knob *(unificado: Arc / Dots / Neumórfico)* | `guik::Knob` | `P0` | 3 | Sampler |
| 67 | Curve Editor *(ex-2D-Matrix, base ADSR)* | `guik::CurveEditor` | `P0` | 3 | Ambos |
| 68 | Picker *(base concreta)* | `guik::Picker` | `P0` | 1b | Ambos |
| 69 | Color Picker | `guik::ColorPicker` | `P0` | 2 | Ambos |
| 70 | Date Picker (Locale + EXIF) | `guik::DatePicker` | `P0` | 2 | Exif |
| 71 | Calendar Picker | `guik::CalendarPicker` | `P0` | 2 | Exif |
| 72 | Wheel Picker | `guik::WheelPicker` | `P2` | 4 | Opcional |
| 73 | Wheel-Style Date Picker | `guik::WheelDatePicker` | `P2` | 4 | Opcional |
| 74 | Tag Input / Chip | `guik::TagInput` | `P0` | 2 | Exif |
| 75 | Path Picker (File/Folder) | `guik::PathPicker` | `P0` | 2 | Ambos |
| 76 | Rename Pattern Editor | `guik::RenamePatternEditor` | `P1` | 4 | Exif |

### Interface Musical: Controles, Canal, Zonas e Transporte — 10 widgets ([07-widgets-audio-controls.md](07-widgets-audio-controls.md))
| # | Widget | Classe C++20 | Tier | Fase | Apps |
| :-: | :--- | :--- | :-: | :-: | :--- |
| 77 | Teclado Virtual Neumórfico | `guik::VirtualKeyboard` | `P0` | 3 | Sampler |
| 78 | Fader de Canal | `guik::ChannelFader` | `P0` | 3 | Sampler |
| 79 | Pan / Stereo Width Control | `guik::PanControl` | `P0` | 3 | Sampler |
| 80 | Matriz de Pads (Drum Pad / Sample Grid) | `guik::DrumPadGrid` | `P1` | 4 | Sampler |
| 81 | Controlador XY | `guik::XYPad` | `P1` | 4 | Sampler |
| 82 | Controles de Estado de Canal (M/S/R) | `guik::ChannelStateControls` | `P0` | 3 | Sampler |
| 83 | Faixa de Mixer Composta | `guik::MixerStrip` | `P1` | 4 | Sampler |
| 84 | Editor de Zonas (Tecla × Velocity × RR) | `guik::KeyZoneEditor` | `P0` | 3 | Sampler |
| 85 | Display de Informações (LCD / Transport) | `guik::TransportDisplay` | `P0` | 3 | Sampler |
| 86 | Barra de Transporte | `guik::TransportControls` | `P0` | 3 | Sampler |

### Interface Musical: Timeline, Sequenciamento, Curvas e Medição Visual — 14 widgets ([08-widgets-audio-timeline-dsp.md](08-widgets-audio-timeline-dsp.md))
| # | Widget | Classe C++20 | Tier | Fase | Apps |
| :-: | :--- | :--- | :-: | :-: | :--- |
| 87 | Ponteiro de Timeline (Playhead PPQ) | `guik::TimelinePlayhead` | `P0` | 3 | Sampler |
| 88 | Régua de Tempo (`TempoMap`) e Loop | `guik::TimelineRuler` | `P0` | 3 | Sampler |
| 89 | Visualizador de Forma de Onda (Slices/XFade) | `guik::WaveformDisplay` | `P0` | 3 | Sampler |
| 90 | Piano Roll (MIDI Note Grid PPQ) | `guik::PianoRoll` | `P1` | 4 | Sampler |
| 91 | Sequenciador de Passos | `guik::StepSequencer` | `P1` | 4 | Sampler |
| 92 | Trilha de Automação (PPQ) | `guik::AutomationLane` | `P1` | 4 | Sampler |
| 93 | Equalizador Gráfico / Paramétrico (+ Slope) | `guik::EqualizerGraph` | `P0` | 3 | Sampler |
| 94 | Editor de Envelope ADSR / DAHDSR | `guik::ADSREnvelopeEditor` | `P0` | 3 | Sampler |
| 95 | Editor Visual de LFO | `guik::LfoEditor` | `P1` | 4 | Sampler |
| 96 | Matriz de Roteamento / Patchbay | `guik::RoutingMatrix` | `P1` | 4 | Sampler |
| 97 | Medidor de Nível (IEC / VU / TruePeak / LUFS) | `guik::LevelMeter` | `P0` | 3 | Sampler |
| 98 | Analisador de Espectro (FFT Triple Buffer) | `guik::SpectrumAnalyzer` | `P0` | 3 | Sampler |
| 99 | Espectrograma Waterfall | `guik::Spectrogram` | `P1` | 4 | Sampler |
| 100 | Osciloscópio, Fase e Goniômetro | `guik::OscilloscopePhaseMeter` | `P1` | 4 | Sampler |
