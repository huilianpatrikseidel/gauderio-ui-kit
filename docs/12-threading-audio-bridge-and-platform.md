# 12 — Threading, Sincronização de Dados em Tempo Real para UI (`guik_realtime_sync`), Plataforma e Qualidade

> **Fronteira de Escopo (100% Exclusivo para UI):** O **Gauderio UI Kit** **não implementa DSP, síntese, decodificação de áudio, cálculo de FFT, cálculo de LUFS/True-Peak ou I/O de placa de som**. Este documento define exclusivamente a infraestrutura de **threading da interface** e as **primitivas genéricas *lock-free* de troca de dados** (`guik_realtime_sync`) para que qualquer thread produtora externa do aplicativo alimente widgets visuais a 60 FPS e receba eventos de interação sem bloqueios.

---

## 1. Modelo de Threading e Tarefas (`MainThreadExecutor` & `TaskPool`)

### Regras de Afinidade de Thread
1. **Árvore de Widgets, `ThemeManager`, `AnimationEngine` e `Signal`:** operam **estritamente na Main Thread (UI)**. Toda mutação valida `GUIK_ASSERT_MAIN_THREAD()` em builds Debug.
2. **Thread Produtora de Tempo Real da Aplicação (ex.: motor externo do app):** **jamais** toca widgets, **jamais** chama `SDL_PushEvent` (que usa mutex interno e pode alocar); apenas escreve/lê estruturas atômicas pré-alocadas em `guik_realtime_sync`.
3. **Worker Threads (`TaskPool`):** executam tarefas assíncronas de interface/aplicação fora da Main Thread (ex.: preparação de tiles visuais para `ImageViewport`, construção de pirâmide de visualização `WaveformPeakData`, ordenação/filtragem de 100.000 linhas em `DataTable`, tarefas em lote registradas pela aplicação no `TaskQueuePanel`).

### `MainThreadExecutor` (`app.post`)
- Fila MPSC (*Multi-Producer, Single-Consumer*) lock-free para workers despacharem atualizações de UI de volta à Main Thread (`app.post([weak_widget, data]() { ... })`).
- Ao enfileirar de um worker normal, acorda `SDL_WaitEventTimeout` via evento único coalescido (`std::atomic<bool> wakeup_pending`).

### `TaskPool` (Pool com Prioridades, Cancelamento e Progresso)
```cpp
namespace guik {

enum class TaskPriority : uint8_t {
    High,   // Tiles visíveis de ImageViewport, thumbnails na viewport
    Normal, // Pirâmide visual de WaveformDisplay, ordenação/filtro de DataTable
    Low     // Tarefas em lote enfileiradas pela aplicação
};

struct CancellationToken {
    bool isCancelled() const noexcept;
};

struct TaskProgress {
    float fraction{0.f}; // [0.0..1.0]
    std::string stage;
};

TaskHandle submitTask(
    TaskPriority priority,
    std::string name,
    std::function<void(const CancellationToken&, std::function<void(TaskProgress)>)> work,
    std::function<void()> on_complete_main_thread = {}
);

} // namespace guik
```
- Conecta-se nativamente ao `TaskQueuePanel` e à barra de progresso nativa do SO (barra de tarefas do Windows / Dock do macOS).

---

## 2. Sincronização Lock-Free de Dados em Tempo Real (`guik_realtime_sync`)

O target CMake **`guik_realtime_sync`** é uma pequena biblioteca C++20 apenas com STL (**zero dependências de SDL3, Yoga, ThorVG, `sokol_gfx` ou áudio**). Ele define apenas os **contratos de transporte de dados prontos para exibição** entre a aplicação consumidora e os widgets 60 FPS:

```mermaid
flowchart LR
    subgraph AppSide["Lógica Externa da Aplicação (Fora do guik)"]
        AppEngine["Motor / Dados do Aplicativo\n(calcula níveis, FFT, posições, etc.)"]
    end
    subgraph Sync["guik_realtime_sync (Contratos Lock-Free — ZERO DSP / ZERO GPU)"]
        In["Dados Prontos → UI:\n• AtomicMeterData\n• LatestFrameMailbox<T>\n• SpscQueue<T>\n• TransportSnapshot (+ timestamp)\n• WaveformPeakData (shared_ptr)"]
        Out["Interações da UI → App:\n• ParamSyncStore (atômicos + gesture)\n• SpscQueue<UiCommand>"]
    end
    subgraph UIThread["Main Thread (guik UI — 60 FPS ou Armed-Poll)"]
        Widgets["LevelMeter, SpectrumAnalyzer, Scope,\nKnob, VirtualKeyboard, Transport"]
    end

    AppEngine -->|"publica valores prontos"| In
    In -->|"lê para desenhar"| Widgets
    Widgets -->|"publica interação do usuário"| Out
    Out -->|"consome na lógica do app"| AppEngine
```

### 2.1 Dados Prontos da Aplicação → Widgets UI

| Primitivo | Estrutura Subjacente | Papel Exclusivo de Apresentação | Widgets Consumidores |
| :--- | :--- | :--- | :--- |
| **`AtomicMeterData`** | `std::atomic<float>` (valores numéricos prontos: `peak_db`, `rms_db`, `true_peak_db`, `lufs_m/s/i`) + `clip_latch` + `generation` | A aplicação calcula os valores; o `LevelMeter` apenas aplica a **animação visual de queda/retenção na tela** | `LevelMeter`, `MixerStrip` |
| **`LatestFrameMailbox<T>`** | **Triple Buffer (3 slots + índice atômico)** | Semântica de **"último quadro pronto"** — evita acúmulo FIFO se a UI atrasar | `SpectrumAnalyzer` (bins prontos), `OscilloscopePhaseMeter` (pontos prontos), `ADSREnvelopeEditor`/`LfoEditor` (fase visual) |
| **`SpscQueue<T, N>`** | Ring buffer circular *lock-free* alinhado a *cache line* (`64 B`) | Entrega contínua de fatias visuais sem perda para histórico | `Spectrogram` (linhas waterfall), `OscilloscopePhaseMeter` (modo livre) |
| **`TransportSnapshot`** | *Seqlock* leve contendo `{ position_ticks_or_samples, rate, bpm, time_sig, playing, recording, app_load_pct, steady_time_ns }` | **Interpolação visual por timestamp:** suaviza o movimento do `TimelinePlayhead` a 60 FPS entre atualizações espaçadas da aplicação | `TransportDisplay`, `TimelinePlayhead`, `StepSequencer` |
| **`WaveformPeakData`** | `std::shared_ptr<const WaveformPeakData>` imutável (pirâmide visual de min/max/RMS construída a partir de amostras fornecidas pelo app) | Zero decodificação de arquivo no kit; troca atômica de instância | `WaveformDisplay` |

### 2.2 Acordar da Hibernação (*Armed-Poll* sem Lock na Thread Produtora)
Como uma thread de tempo real da aplicação não deve chamar `SDL_PushEvent`:
1. Todo widget visual em tempo real registra um `RealtimeWatch` com três estados:
   - **`Disarmed`** (nenhum medidor armado ou janela minimizada): zero timers → **`Sleeping` (`< 0.1%` CPU)**.
   - **`ArmedSilent`** (widget armado aguardando novos dados): `ApplicationLoop` faz `SDL_WaitEventTimeout(50)` (**~20 Hz**, apenas lendo inteiros atômicos `generation` / `active_level`, **sem renderizar nenhum frame**).
   - **`Active60Hz`**: assim que qualquer atômico muda (novo valor acima do piso ou novo quadro no `LatestFrameMailbox`), o loop sobe para **VSync 60 FPS**; ao cessar a atividade e concluir a animação visual de queda, volta para `ArmedSilent` (0 frames renderizados).

### 2.3 Interações da UI → Aplicação (Parâmetros, Comandos e Prevenção de Feedback Loop)
- **`ParamSyncStore`:** tabela pré-alocada de valores normalizados indexados por `ParamId` (`uint32_t`) com `std::atomic<float> value`, `ui_revision`, `external_revision` e `in_gesture`.
  - **Responsabilidade da UI:** escrever o alvo normalizado no arrasto e sinalizar `beginGesture` / `endGesture` (para Undo e automação). Qualquer suavização de sinal pertence à aplicação consumidora, nunca ao `guik`.
  - **Prevenção de Feedback Loop:** cada atualização distingue origem (`FromUI` vs `FromAppExternal`). Quando a aplicação atualiza o valor externamente (ex.: automação ou preset), o widget redesenha **sem re-emitir `onValueChanged` de volta** e ignora ecos obsoletos enquanto `in_gesture == true` ou `external_revision < ui_revision`.
- **Fila de Comandos (`SpscQueue<UiCommand, 1024>`):** opção *lock-free* para entregar eventos discretos da UI (`NoteOn`, `NoteOff`, `TransportPlay/Stop/Seek`) com timestamp caso o app prefira consumi-los fora da Main Thread (além dos `Signal` tradicionais na Main Thread).

---

## 3. Integração de Plataforma e Embedding em Janela Externa (Ex.: Plugins CLAP / VST3 / AU)

### 3.1 Recursos Nativos Complementares (`guik_platform_extras`)
Camada fina opcional isolada por SO fora do SDL3:
- **macOS Native MenuBar Bridge (`NSMenu`):** espelha `MenuBar` na barra global do macOS quando `use_native_macos_menubar == true`.
- **Progresso na Barra de Tarefas:** `ITaskbarList3` (Windows), `NSDockTile` (macOS) e `LauncherEntry` D-Bus (Linux) ligados ao `TaskPool`.
- **Notificações do SO, Bandeja opcional e Instância Única:** repasse de abertura de arquivos do Explorer/Finder via `onOpenFileRequested`.

### 3.2 Modo `EmbeddedPlugin` (Apenas Camada de Janela/View)
Caso uma aplicação construída com `guik` seja empacotada como plugin embutido em um host (DAW):
- **Abstração `NativeWindowView`:** o `SdfRenderer` e o `EventRouter` aceitam uma view filha nativa (`HWND` / `NSView*` / `X11 Window`) fornecida pelo host — o `guik` continua fazendo **apenas UI**, sem implementar nenhum protocolo de áudio CLAP/VST3/AU.
- **Modo `WindowChromeMode::EmbeddedPlugin`:** desliga `TitleBar`, `WindowControls`, hit-test de borda e `SDL_WaitEvent` próprio; o repaint é acionado pelo timer do host com `ApplicationContext` 100% instanciável (zero singletons globais, suportando múltiplas janelas de UI simultâneas).

---

## 4. Qualidade, Testes Automatizados e Orçamento de Performance

### 4.1 Infraestrutura de Testes (`guik_tests`)
- **Backend `OffscreenSdfRenderer`:** renderização headless determinística para CI sem GPU.
- **Golden Images por Matriz de DPI:** `100%`, `125%`, `150%`, `200%`.
- **Event Record & Replay:** gravação/reprodução de fluxos de mouse, teclado, resize e troca de tema.
- **Teste Obrigatório de Contraste WCAG no CI (`guik_tests --wcag`):** valida AA (`>= 4.5:1` texto / `>= 3.0:1` bordas) e AAA (`>= 7.0:1` no High Contrast) nos 4 presets.
- **Ferramentas em Runtime no `guik_showcase`:** Overlay de Debug de Layout (`F12`) e Editor de Tema + `AccentColor` ao vivo com export/import JSON.

### 4.2 Orçamento de Performance (Metas Empíricas para a Fase 0 e CI)

| Cenário de Benchmark | Hardware Alvo de Referência | Meta (Orçamento) |
| :--- | :--- | :---: |
| **Idle completo** (*Exif GUI Editor* aberto, sem animação, após timeout do caret) | Dual-core antigo / laptop integrado | `< 0.1%` CPU, `0` frames/s |
| **Idle armado** (medidores armados sem atividade, *Armed-Poll* 20 Hz) | Dual-core antigo / laptop integrado | `< 0.3%` CPU, `0` frames/s |
| **100 `Knob` neumórficos + 16 `LevelMeter` + `SpectrumAnalyzer` a 60 FPS** | GPU integrada (Intel HD 3000/4000 ou equivalente) | Frame time GPU `< 4.0 ms`, CPU `< 2.0 ms` |
| **Dual Kawase Backdrop Blur (`FastKawase`, 1080p)** | GPU integrada antiga | `< 1.0 ms` (`0 ms` após snapshot em modais) |
| **Zoom contínuo em `WaveformDisplay` (via `WaveformPeakData` pré-computada)** | Laptop modesto | `< 0.5 ms` CPU/GPU por frame |
| **Scroll em `DataTable` virtualizada com 100.000 linhas** | Laptop modesto | `60 FPS` estáveis, `< 2.0 ms` CPU |
| **Tamanho do binário estático** (Exif Editor sem módulo musical, Release + LTO + strip) | Win64 / macOS / Linux | `<= 6 MB` (meta ideal: `2–5 MB`) |

---

## 5. HTTP Nativo, Auto-Updater (`latest.json`) e Kit Inno Setup 7 (`x64`)

O módulo `guik_platform_extras` centraliza a camada de rede e atualização automática reutilizável por todas as aplicações construídas sobre o Gauderio UI Kit (`AppWindowShell`):

- **`HttpClient` (`guik/platform/http_client.hpp`):** `httpGet(...)` em memória (tiles de mapa, manifestos JSON) e `httpDownloadFile(...)` com streaming direto para disco em blocos de 64 KiB, política automática de redirects (CDN GitHub Releases), callback de progresso e `CancellationToken`. Implementado nativamente em **WinHTTP** (Windows), **NSURLSession** (macOS) e **libcurl** (Linux).
- **SHA-256 (`guik/core/crypto_sha256.hpp`):** `sha256Hex(...)` e `sha256File(...)` FIPS 180-4 sem dependências externas.
- **`UpdateManager` + `UpdateDialog` (`AppWindowShell::setUpdateConfig` / `checkForUpdates`):**
  - Lê o manifesto `latest.json` (versão `SemVer` de 3 ou 4 dígitos, changelog localizado e metadados por SO).
  - **Windows:** baixa o instalador `.exe`, valida o SHA-256 e dispara `/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS` antes de solicitar o encerramento limpo do app.
  - **macOS:** baixa o bundle `.dmg`/`.zip`, valida o SHA-256 e abre via Finder/Workspace.
  - **Linux (Flatpak):** detecta sandbox via `Platform::isRunningInFlatpak()` (`/.flatpak-info` / `FLATPAK_ID`) e orienta atualização via Flathub ou `flatpak update <app-id>`.
- **Identidade visual em Instaladores Inno Setup 7 (`x64`):**
  - `guik_inno_splash.dll` (`tools/inno_splash_dll.cpp`, ~18 KB, zero dependência além de `USER32`/`GDI32`/`KERNEL32`) anexa via `GuikSplashAttach(HWND, bgRgb, accentRgb, patternId, fps)` ao painel lateral do Inno Setup e renderiza o shader procedural OKLCH **em tempo real** a 30 FPS usando `SetPropW` (substituindo o antigo `cerne-installer-kit`).
  - `guik_inno_tokens --accent #RRGGBB --out installer_guik_tokens.iss` exporta diretamente da paleta `DarkStudio` (`ThemeManager`) todas as constantes `$BBGGRR` de cores e tipografia (`Jost` / `Space Mono`).
- **`AboutDialogDesc`:** `engine_tag` inicia vazio por padrão; campos específicos de domínio (como a versão do motor ExifTool) são inseridos na aba **About** via `extra_info_rows`.

