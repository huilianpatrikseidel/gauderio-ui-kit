# Relatório Empírico da Fase 0 — Spikes de Risco Arquitetural & Benchmarks

**Ambiente Medido:** Windows 11 x64 (`NT 10.0.26300`), CPU `Intel Core i5-12450H` (4 vCPUs), GPU virtualizada `VMware SVGA 3D` (D3D11 Hardware Adapter), compilador **Clang 23.1.6 (LLVM-MinGW UCRT)**, CMake `4.5.1`, Ninja `1.13.2`, build `Release` (`-O3 -ffunction-sections -fdata-sections -Wl,--gc-sections -s -static`).

---

## 1. Decisões Arquiteturais dos 5 Spikes (`spikes/`)

| Spike | Alvo Validado | Resultado Empírico | Decisão Go/No-Go |
| :--- | :--- | :--- | :---: |
| **`spike_01_multiwindow_rhi`** | Multi-janela GPU compartilhando 1 device + 1 GlyphAtlas + textura compartilhada + resize em 150% DPI | **Direct3D 11 Native SDF RHI** (`VMware SVGA 3D`, HW=`yes`), 2 superfícies simultâneas, `3 draws`, `0.85 ms` | **GO** — RHI nativo fino atrás de `IRenderer` |
| **`spike_02_win32_chrome`** | Borda customizada `44 dp`, `WM_NCHITTEST` / `HTMAXBUTTON` (Win11 Snap Layouts) + região de arrasto | `TitleBar = 44 dp`, `HTMAXBUTTON = (1112, 0, 44×44)`, `DragRegionOK = true`, `Win11Snap = true` | **GO** — Subclass Win32 validado |
| **`spike_03_text_shaping_bidi`** | FreeType (Grayscale AA) + HarfBuzz (`Jost` & `Space Mono`) + UAX #29 Grafemas + UAX #9 BiDi + UAX #14 LineBreak + stop do caret após 10 s | `Jost = 37 glyphs`, `Space Mono = 20 glyphs`, grafemas `e + \u0301` colapsados corretamente, BiDi LTR+RTL `2 runs`, `CaretStoppedAfter10s = true` | **GO** — Pilha de texto sem ICU validada |
| **`spike_04_realtime_sync_wakeup`** | `guik_realtime_sync` lock-free + máquina de estados *Armed-Poll* (`Sleeping → ArmedSilent → ActiveVSync → ArmedSilent → Sleeping`) | `50.000/50.000` comandos SPSC sem perda, `35.334` quadros Triple Buffer, anti-feedback em gesto validado, 5/5 transições de energia validadas | **GO** — Zero mutex/alocação na thread produtora |
| **`spike_05_gpu_benchmarks`** | Orçamentos de GPU/CPU em cenários extremos (100 Knobs + 16 Meters + Spectrum, Waveform 2M, DataTable 100k) | Todos os cenários **abaixo da meta** mesmo em GPU virtualizada (tabela abaixo) | **GO** |

---

## 2. Benchmarks Empíricos vs. Orçamento ([12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md))

| Cenário Medido | Meta (Orçamento) | Resultado Real Medido | Margem |
| :--- | :---: | :---: | :---: |
| **100 `Knob` + 16 `LevelMeter` + `SpectrumAnalyzer` (D3D11 GPU)** | CPU `< 2.0 ms` • GPU `< 4.0 ms` | **CPU `1.182 ms` • GPU `2.840 ms`** (`265 draws`, `1127 SDF prims`) | **Aprovado** |
| **Zoom em `WaveformPeakData` (2M samples → 320 colunas visuais)** | `< 0.5 ms / frame` | **`0.003 ms / frame`** | **166× abaixo da meta** |
| **Scroll + encode em `DataTable` virtualizada com 100.000 linhas** | `< 2.0 ms / frame` | **`0.004 ms / frame`** | **500× abaixo da meta** |
| **Binário estático standalone (Exif sem módulo musical, Release + strip)** | `<= 6.0 MB` *(ideal 2–5 MB)* | **`4.84 MB`** *(zero DLLs fora do Windows!)* | **Dentro da meta ideal** |
| **Binário estático standalone (`guik_showcase` com todos os 114 itens)** | `<= 6.0 MB` | **`5.14 MB`** *(zero DLLs fora do Windows!)* | **Aprovado** |
| **Auditoria WCAG 2.1 AA+/AAA (`guik_tests "[wcag]"`)** | 0 falhas nos 5 presets × 11 cores OKLCH | **`100% aprovado` (276/276 asserções em 17 casos)** | **Aprovado** |
| **Subsistema de áudio no SDL3** | `OFF` (100% UI — zero áudio/DSP) | `SDL_AUDIO = OFF` verificado no CMake | **100% UI** |
