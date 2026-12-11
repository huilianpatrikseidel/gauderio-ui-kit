# 01 — Arquitetura Técnica do Gauderio UI Kit (`guik`)

Este documento define a arquitetura central do **Gauderio UI Kit** (`namespace gauderio::ui`, alias curto `namespace guik = gauderio::ui`), um framework **exclusivamente de interface gráfica (UI)** em **C++20** projetado para entregar **binários estáticos compactos (meta 2–5 MB)**, **`< 0.1%` de CPU em repouso** e **60 FPS estáveis em hardware modesto** no **Windows, macOS e Linux**.

> **Escopo Estrito (100% UI):** O `guik` **não contém nenhum motor de áudio, DSP, FFT, síntese MIDI ou decodificação de mídia/EXIF**. Toda lógica de áudio, imagem e arquivos vive na aplicação consumidora; o framework fornece apenas widgets de apresentação/interação e primitivas genéricas de sincronização de dados em tempo real (`guik_realtime_sync`) para que threads externas alimentem a UI a 60 FPS sem travar.

> A contagem canônica de widgets e matriz de prioridades (`P0/P1/P2`) tem como fonte única de verdade o índice mestre em [README.md](README.md).

---

## 1. Princípios Arquiteturais e Hardware Mínimo

O framework atende simultaneamente dois perfis extremos de aplicação desktop:

| Perfil | Exemplo de Referência | Exigências Arquiteturais |
| :--- | :--- | :--- |
| **Utilitário Desktop Estático / Dados** | **Exif GUI Editor** | `< 0.1%` CPU em repouso (`Sleeping`), tabelas virtualizadas com 100k+ linhas, visualização de imagens 50–100 MP com tiling/mipmaps e perfis ICC (decodificados pelo app), texto/IME/acessibilidade nativos. |
| **Interface Criativa / Visualização em Tempo Real** | **Decent Sampler Editor** | Atualização a 60 FPS restrita às regiões ativas (*damage regions* + cache de camada estática), neumorfismo analítico SDF, curvas vetoriais, sincronização *lock-free* para exibir dados vindos do motor externo do app (`guik_realtime_sync`) e possibilidade de *embedding* em hosts de plugin (**CLAP/VST3/AU**). |

### Linha de Base Real de Plataforma e Hardware
- **Windows:** **Windows 10+ (x64/ARM64)** *(linha de base oficial do SDL3; Windows 7 não é suportado pelo SDL3)*. Backend **Direct3D 11** aceitando **`D3D_FEATURE_LEVEL_10_0+`** — garantindo execução inclusive em GPUs integradas antigas como **Intel HD 2000/3000 (Sandy Bridge, D3D 10.1)** e **HD 4000+ (D3D 11.0)**.
- **macOS:** **macOS 12+ (Apple Silicon e Intel)** com backend **Metal**.
- **Linux:** **Wayland e X11** com backend **OpenGL 3.3 Core**.

---

## 2. Grafo Modular de Dependências (DAG Consistente com CMake)

O núcleo `guik_core` depende apenas de uma interface abstrata **`IRenderer`** — nunca diretamente de `sokol_gfx` ou drivers de GPU. Isso garante que `guik_render_sdf` (e o backend headless `OffscreenSdfRenderer` de testes) dependam de `guik_core`, eliminando ciclos, enquanto `guik_realtime_sync` (primitivas genéricas de *data-feed* lock-free para alimentar widgets 60 FPS) permanece **100% livre de dependências gráficas** para ser linkado por qualquer thread produtora da aplicação.

```mermaid
flowchart BT
    OS["SDL3 + AccessKit + Yoga + libgrapheme/SheenBidi/libunibreak"]
    Sync["guik_realtime_sync (Atômicos, Triple Buffer, SPSC — ZERO deps UI/GPU)"]
    Core["guik_core (Widget Tree, IRenderer, Eventos, Foco, Undo, Shortcuts, ThemeManager, TaskPool)"]
    Render["guik_render_sdf (sokol_gfx/RHI, Shaders SDF, Kawase Blur, ThorVG, FreeType+HarfBuzz, Offscreen)"]
    Std["guik_widgets_std (Widgets Desktop, Overlays, Inputs, Dados e Mídia)"]
    MusicW["guik_widgets_music (Widgets Visuais de Interface Musical — somente UI)"]
    AppExif["Exif GUI Editor"]
    AppDS["Decent Sampler Editor / guik_showcase"]

    OS --> Core
    Core --> Render
    Core --> Std
    Render --> Std
    Std --> MusicW
    Sync --> MusicW
    Std --> AppExif
    MusicW --> AppDS
    Sync --> AppDS
```

| Camada / Target | Bibliotecas Base | Licenças | Papel Exato |
| :--- | :--- | :--- | :--- |
| **`guik_realtime_sync`** | STL C++20 apenas | `MIT` | Primitivas genéricas *lock-free* para alimentação de dados em tempo real (UI ↔ thread produtora externa, zero DSP — ver [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md)). |
| **`guik_core`** | **SDL3**, **Yoga**, **AccessKit**, **libgrapheme**, **SheenBidi**, **libunibreak** | `zlib`, `MIT`, `Apache-2.0`, `ISC` | Janela/eventos/IME/diálogos nativos, Flexbox, acessibilidade nativa, segmentação Unicode/BiDi/wrap, `ThemeManager`, `AnimationEngine`, `UndoStack`, `ShortcutManager`, `TaskPool`. |
| **`guik_render_sdf`** | **`sokol_gfx`** *(validado na Fase 0)*, **ThorVG**, **FreeType**, **HarfBuzz** | `zlib`, `MIT`, `FTL` | Pipeline GPU SDF, Dual Kawase Blur, cache SVG/Lottie (ThorVG), shaping e atlas tipográfico, e backend `OffscreenSdfRenderer`. |

> [!IMPORTANT]
> **Risco de Multi-Janela com `sokol_gfx` (Spike Obrigatório da Fase 0):**
> Como `sokol_gfx` foi concebido historicamente em torno de um único dispositivo/contexto, a **Fase 0** executa um *spike* dedicado validando múltiplos *swapchains*, compartilhamento de atlases (SVG/Fontes) e contextos GL no Linux/Wayland. Caso surja fricção estrutural em multi-janela com `sokol_gfx`, o isolamento atrás de `IRenderer` permite trocar o RHI por uma camada fina própria sobre D3D11 / Metal / OpenGL 3.3 (~1.500 linhas) **sem alterar nenhum widget**.

---

## 3. Loop Híbrido de Energia (`Sleeping` → `ArmedSilent` → `ActiveVSync`)

```mermaid
stateDiagram-v2
    [*] --> Sleeping
    Sleeping --> ProcessingEvents: Evento OS (input, resize, tema, app.post)
    ProcessingEvents --> LayoutAndPaint: DirtyFlags != None
    ProcessingEvents --> Sleeping: Sem impacto visual
    LayoutAndPaint --> ActiveVSync: Animações ativas OU áudio/transporte ativo
    LayoutAndPaint --> ArmedSilent: Medidores armados, mas sinal em silêncio
    LayoutAndPaint --> Sleeping: Tudo estático e desarmado
    ArmedSilent --> ActiveVSync: Poll 20 Hz detecta atômico alterado (sem renderizar antes!)
    ArmedSilent --> Sleeping: Engine parada / janela minimizada
    ActiveVSync --> LayoutAndPaint: Próximo VSync (ou 30 FPS para decorativos)
    ActiveVSync --> ArmedSilent: Sinal voltou ao silêncio e decaimento findou
    ActiveVSync --> Sleeping: Animações findaram e nenhum medidor armado
```

- **`Sleeping` (`< 0.1%` CPU):** suspenso em `SDL_WaitEventTimeout` até o próximo evento real do SO ou timer pontual (`Tooltip`, `Snackbar`). O piscar do caret em `Textbox` cessa automaticamente após **10 s de inatividade de teclado**, garantindo retorno real ao sono.
- **`ArmedSilent` (`< 0.3%` CPU, `0` frames renderizados):** quando o app mantém medidores visuais armados mas sem sinal ativo, um poll leve a **20 Hz** verifica apenas os inteiros atômicos de `guik_realtime_sync` — **sem jamais chamar `SDL_PushEvent` da thread de tempo real do aplicativo** (ver [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#22-acordar-da-hibernação-armed-poll-sem-lock-na-thread-produtora)).
- **`ActiveVSync` + Teto de 30 FPS para Decorativos:** animações interativas e medidores de áudio rodam no ritmo do monitor (60+ FPS); animações puramente decorativas (`Spinner`, `SkeletonScreen` shimmer) têm **teto de 30 FPS** para economizar GPU/bateria.

---

## 4. Pipeline Gráfico SDF, Damage Regions e Camadas Estáticas

### 4.1 Primitivos SDF Nativos (`DrawList`)
Cada comando envia uma instância compacta (~64–80 bytes) em batches instanciados para *Uber-Shaders SDF* operando em **espaço de cor Linear RGB** (convertido de sRGB no upload):

| Primitivo SDF | Geometria no Fragment Shader | Observação Técnica |
| :--- | :--- | :--- |
| **`SdfRoundedBox`** | Caixa com 4 raios independentes, borda anti-aliased (`fwidth`), gradiente e recorte | Base universal de superfícies, botões, abas, notas MIDI |
| **`SdfNeumorphicBox` / `Circle`** | Sombra externa escura + highlight claro + *inset* interno em 1 draw call via aproximação analítica `erf()` | `erf()` é exata para retângulos alinhados aos eixos e uma aproximação analítica calibrada para cantos arredondados (validada contra referência gaussiana na Fase 0) |
| **`SdfArc` / `SdfRing`** | Arco contínuo ou segmentado em LEDs com *round caps* | `Knob`, `Spinner`, `ProgressIndicator` circular |
| **`SdfCapsuleSegment` / `SdfBezier`** | Segmentos e curvas cúbicas Bézier + preenchimento sob curva | `CurveEditor`, `ADSREnvelopeEditor`, `EqualizerGraph`, `AutomationLane`, `RoutingMatrix` |
| **`SdfShadow`** | Sombra projetada analítica (`offset, blur, spread, color`) | Elevação de overlays, menus e cards |
| **`SdfTexturedQuad`** | Quad com recorte arredondado opcional (Alpha Mask ou RGBA) | Ícones ThorVG, glifos FreeType, `ImageViewport`, `Image` |

### 4.2 Otimizações Contra Redesenho Integral a 60 FPS
Regerar e repintar 100% da interface quando apenas um `LevelMeter` muda desperdiça fill-rate em hardware fraco. O `SdfRenderer` implementa três mecanismos complementares:
1. **Cache de Camada Estática (*Static Layer Caching*):** subárvores pesadas e estáticas (ex.: rack inteiro de 40 knobs parados ou grade do *Mixer*) podem ser marcadas como `LayerCachePolicy::Auto` — o framework rasteriza a subárvore para uma textura em cache uma única vez e só redesenha sobre ela os widgets marcados como `DirtyFlags::Paint` (ex.: `LevelMeter`, `TimelinePlayhead`, `SpectrumAnalyzer`).
2. **Regiões de Dano (*Damage Regions / Scissor Rects*):** quando apenas regiões isoladas são marcadas *dirty*, o passo de pintura restringe o `DrawList` e o `scissor` retangular às áreas afetadas (com preservação de backbuffer quando suportado pelo swapchain, ou composição rápida a partir da camada estática em cache).
3. **Render Target para Opacidade de Grupo (`opacity < 1.0`):** quando um contêiner com múltiplos filhos tem `opacity` intermediária (ex.: fade-in de `Dialog` ou `Snackbar`), a subárvore é composta em um *Render Target* temporário pooled antes de ser mesclada com a opacidade do grupo — evitando transparência incorreta ("efeito raio-X") entre filhos sobrepostos.

---

## 5. Análise Técnica de Blur: Custo, Mapeamento Kawase e Estratégia de Camadas

### A) Sombras Analíticas e Neumorfismo
Calculados diretamente no fragment shader via `erf()` em 1 draw call, sem passes de textura intermediários. Os alvos de custo são validados empiricamente no benchmark da Fase 0 ([12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#42-orçamento-de-performance-metas-empíricas-para-a-fase-0-e-ci)).

### B) Dual Kawase Backdrop Blur (Vidro Fosco em Overlays)
- **Mapeamento de Tokens (`LogicalPx`) para Passes Kawase em `1/4` de Resolução:**
  Seja $r_{\text{phys}} = r_{\text{dp}} \times \text{effective\_scale}$ o raio físico desejado e $r_{\text{q}} = r_{\text{phys}} / 4$ o raio no buffer reduzido:

| Token | Raio Lógico | `FastKawase` (2 níveis down/up) | `HighKawase` (3 níveis down/up) | `Off` |
| :--- | :---: | :--- | :--- | :--- |
| `effect.backdrop_blur_sm` | `6 dp` | 1 nível, offset `max(0.5, 0.45 * r_q)` | 2 níveis, offset escalonado | Usa `color.bg.glass_fallback` |
| `effect.backdrop_blur_md` | `12 dp` | 2 níveis, offset `max(0.75, 0.55 * r_q)` | 3 níveis, offset escalonado | Usa `color.bg.glass_fallback` |
| `effect.backdrop_blur_lg` | `20 dp` | 2 níveis, offset `max(1.0, 0.75 * r_q)` | 3 níveis, offset escalonado | Usa `color.bg.glass_fallback` |

- **Estratégia Contra Invalidação a 60 FPS (Modais sobre Áudio Ativo):**
  - Se um `Dialog` ou `Lightbox` modal abre sobre uma interface com medidores de áudio rodando a 60 FPS, recalcular o blur todo frame seria desperdício. Por isso `OverlayBase` expõe **`blur_snapshot_mode`**:
    - `BlurSnapshotMode::CaptureOnOpen` (**padrão para modais**): captura e borra o fundo **1 única vez na abertura** (e em caso de resize da janela) → **0 ms/frame** enquanto o modal estiver aberto!
    - `BlurSnapshotMode::LiveCapped30Hz` (opcional para `Popup`/`SideSheet` não-modais): limita atualizações do blur a no máximo 30 Hz quando o fundo muda.

---

## 6. Sistema de Temas Dinâmicos e Accent Color em Tempo Real (`ThemeManager`)

```cpp
namespace guik {

enum class ThemeMode { Dark, Light, Neumorphic, HighContrastDark, HighContrastLight, Custom };

class ThemeManager {
public:
    void setPreset(ThemeMode preset, bool animate = true);
    void setTheme(ThemeTokens custom_theme, bool animate = true);

    // Deriva automaticamente primary, on_primary, hover, active, subtle, focus e selected via OKLCH:
    void setAccentColor(Color seed_srgb, bool animate = true);

    // Variáveis universais de raio: altera TODOS os componentes de uma única vez
    void setCornerRadius(float base_dp, float scale = 1.0f);

    // Sincronização opcional com preferências do SO (Dark/Light, HighContrast, Accent Color)
    void setFollowSystemTheme(bool enabled);
    void setFollowSystemAccentColor(bool enabled);

    // Override fino + serialização JSON para editor de temas ao vivo
    void patchTokens(std::function<void(ThemeTokens&)> mutator, bool animate = true);
    std::string exportJson() const;
    bool importJson(std::string_view json);

    const ThemeTokens& current() const noexcept; // Acesso O(1)
    Signal<const ThemeTokens&> onThemeChanged;
};

} // namespace guik
```

- Trocas de tema ou `AccentColor` propagam imediatamente para **todas as janelas abertas** (`Window` e `DialogWindow`) via crossfade em **OKLab** (`motion.duration_theme_morph`), sem reiniciar o app nem re-rasterizar ícones SVG monocromáticos.

---

## 7. Pipeline de Iconografia SVG (ThorVG) e Tipografia (Grayscale AA)

- **SVG + Lottie (`SvgAssetCache` via ThorVG):** carrega de arquivo, memória embutida (`std::span<const std::byte>`) ou string; rasteriza sob demanda exatamente em `ceil(logical_size * effective_scale)` no atlas LRU. Ícones monocromáticos usam canal alpha puro (1 byte/pixel) com *tinting* dinâmico em shader.
- **Tipografia (`FontManager`):** pipeline completo `libgrapheme` → `SheenBidi` → `libunibreak` → `HarfBuzz` → `FreeType` (detalhado em [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md)).
  - **Anti-Aliasing Padrão:** **Grayscale AA com posicionamento subpixel horizontal** em todos os 3 SOs (funciona perfeitamente sobre fundos translúcidos, vidro fosco, animações e telas Retina/HiDPI — evitando artefatos de subpixel LCD removidos no macOS).

---

## 8. Motor de Animações (`AnimationEngine`)

- Baseado em `std::chrono::steady_clock` (independente de taxa de quadros).
- **Tweens com Easing** (`CubicBezier`) e **Molas (`SpringAnim`)**: os presets padrão `spring_snappy` e `spring_gentle` são **estritamente criticamente amortecidos ($\zeta = 1.0$, zero overshoot)**, evitando frestas na borda da janela em `SideSheet`/`BottomSheet`; o overshoot elástico existe apenas no preset opt-in `spring_expressive` ($\zeta \approx 0.72$).
- Respeita `motion.reduced_motion` (sincronizado com o SO) e aplica teto de **30 FPS** em animações decorativas contínuas.

---

## 9. Redimensionamento Fluido, Responsividade e HiDPI Nativo (Per-Monitor & Fracionário)

- **Fórmula Canônica:** $\text{effective\_scale} = \text{os\_dpi\_scale} \times \text{effect.user\_ui\_scale}$.
- **Separação `LogicalPx` × `PhysicalPx`:** árvore Yoga e Design Tokens operam em `LogicalPx`; o SwapChain opera sempre na resolução física (`SDL_GetWindowSizeInPixels`).
- **Escalas Fracionárias (`125%`, `150%`, `175%`):** *pixel snapping* automático de bordas `1 dp`, divisores, linhas de grade, carets e baselines tipográficas; re-rasterização sob demanda de SVGs e glifos por janela/monitor.
- **Live Resize sem Travamento:** `SDL_AddEventWatch` repinta continuamente durante o arrasto das bordas no Windows/macOS sem tela preta.
- **Responsividade por Contêiner:** Flexbox Yoga + breakpoints de largura nos widgets estruturais (`TitleBar`, `Ribbon`, `NavigationMenu`, `Splitter`).

---

## 10. Documentos Complementares da Arquitetura

- **Gerenciamento Multi-Janela e Borda Customizada:** [10-window-management.md](10-window-management.md)
- **Texto, Eventos, Foco, Undo, Atalhos, Acessibilidade e Licenças:** [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md)
- **Threading, Ponte Bidirecional UI ↔ Áudio, Plugin Hosting e Qualidade/CI:** [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md)
