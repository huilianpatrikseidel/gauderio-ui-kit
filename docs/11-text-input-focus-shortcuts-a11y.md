# 11 — Motor de Texto, Foco, Eventos, Atalhos, Undo, Acessibilidade e Governança

Este documento especifica os **sistemas transversais** do **Gauderio UI Kit** (`guik::`) que sustentam todos os widgets desde a Fase 1 — evitando retrabalho caro em fases posteriores.

---

## 1. Motor de Texto Completo (`guik::text`)

O **HarfBuzz** realiza apenas *shaping* (conversão de run de texto unidirecional em glifos posicionados). Para entregar um `Textbox`, `CodeEditor`, `RichText` e tabelas EXIF robustos sem explodir o orçamento de binário (evitando ICU, que adiciona 20–30 MB), o pipeline de texto combina bibliotecas C/C++ minúsculas e permissivas:

| Etapa | Biblioteca | Licença | Custo Binário Est. | Responsabilidade |
| :--- | :--- | :--- | :---: | :--- |
| **Segmentação de Grafemas** | **libgrapheme** | `ISC` | ~60 KB | Movimento de caret (`Left`/`Right`), `Backspace`/`Delete` e seleção por *extended grapheme clusters* (acentos combinantes, bandeiras e emojis ZWJ sem quebrar UTF-8 no meio). |
| **Algoritmo Bidirecional (UAX #9)** | **SheenBidi** | `Apache-2.0` | ~90 KB | Separação em *runs* LTR/RTL para textos mistos (ex.: metadados EXIF contendo árabe/hebraico junto a texto latino). |
| **Quebra de Linha (UAX #14)** | **libunibreak** | `zlib` | ~50 KB | Oportunidades corretas de *word-wrap* em múltiplos idiomas (incluindo CJK sem espaços). |
| **Shaping & OpenType** | **HarfBuzz** | `MIT` | ~450 KB | Kerning, ligaduras, posicionamento de marcas e recursos OpenType (`tnum` para números tabulares no LCD/tabelas). |
| **Rasterização de Glifos** | **FreeType** | `FTL` | ~350 KB | Rasterização **Grayscale AA com posicionamento subpixel horizontal** (padrão em todos os 3 SOs; nunca usa subpixel LCD sobre fundos translúcidos/animados/Retina). |

### Recursos Obrigatórios do Editor de Texto Base (`TextDocument` / `TextLayout`)
- **Seleção & Caret:** navegação por grafema, por palavra (`Ctrl+Setas`), linha (`Home`/`End`), documento (`Ctrl+Home`/`End`), clique duplo (palavra), triplo (linha), seleção estendida com `Shift`.
- **IME (Input Method Editor):** sincroniza `SDL_SetTextInputArea` com o retângulo exato do caret em tela para janelas candidatas de acentuação morta e CJK; exibe *pre-edit / composition underline* antes do commit.
- **Fallback de Fontes e Emoji:** cadeia ordenada `Fonte Primária → Fontes de Fallback do SO (CJK/Símbolos Musicais ♯♭♮) → Fonte Emoji (color/monochrome)` resolvida por *codepoint* via `FontManager`.
- **Menu de Contexto Padrão:** todo `Textbox` e `CodeEditor` expõe automaticamente um `ContextualMenu` com *Desfazer, Refazer, Recortar, Copiar, Colar, Selecionar Tudo*.
- **Otimização de Repouso do Caret:** o piscar do caret (530 ms) **para automaticamente após 10 s de inatividade de teclado** (padrão macOS/moderno), permitindo que a aplicação volte a dormir (`Sleeping`, `< 0.1% CPU`) mesmo com um campo focado.

---

## 2. Roteamento de Eventos, Captura de Ponteiro e Foco (`EventRouter` & `FocusManager`)

### 2.1 Fluxo Capture → Target → Bubble
Todo evento de ponteiro ou teclado percorre a árvore em 3 fases determinísticas:
1. **Capture (Raiz → Alvo):** permite que contêineres pais (ex.: `ScrollView`, `Splitter`, `OverlayManager`, `ShortcutManager`) interceptem eventos antes dos filhos.
2. **Target (Alvo):** o widget folha atingido pelo hit-test (ou o widget com foco de teclado).
3. **Bubble (Alvo → Raiz):** propaga de volta enquanto `event.handled == false`.

### 2.2 Captura de Ponteiro e Arrasto Infinito (Knobs / Faders / Sliders)
- Ao iniciar `Dragging`, o widget solicita `window.capturePointer(this->weakRef())`: todos os `onPointerMove` e `onPointerUp` vão diretamente a ele mesmo que o cursor saia da janela.
- **Arrasto Relativo / Infinito (Knobs):** opcionalmente ativa `SDL_SetWindowRelativeMouseMode` durante o arrasto vertical.
  - **Fallback seguro no Wayland:** se o compositor não suportar `zwp_pointer_constraints_v1` ou negar trava de ponteiro, o `RangeControl` faz degradação transparente para arrasto absoluto contínuo baseado em delta até as bordas da tela sem quebrar a interação.
- **Gestos Touch & Trackpad:** eventos unificados de `PinchZoom` (`ImageViewport`, `WaveformDisplay`, `PianoRoll`) e `TwoFingerPan` (scroll bidimensional suave).

### 2.3 Gerenciamento de Foco (`FocusManager`)
- **Tab Order:** percurso em profundidade respeitando `tab_index` e ignorando widgets ocultos ou desabilitados.
- **Distinção `Focused` vs. `FocusVisible`:** foco via clique define `Focused`; foco via `Tab`/setas define `Focused | FocusVisible` (exibindo o anel de foco SDF).
- **Focus Trap & Restauração:** ao abrir `Dialog`, `SideSheet` ou `BottomSheet` modal, o foco fica confinado à subárvore do overlay; ao fechar, retorna automaticamente via `WeakRef<Widget>` ao controle que o abriu.
- **Multi-Janela:** cada `Window` possui seu próprio `FocusManager` independente; alternar janelas preserva o último controle focado em cada uma.

---

## 3. Comandos, Pilha de Undo/Redo e Atalhos (`CommandRegistry`, `UndoStack`, `ShortcutManager`)

### 3.1 `Command` e `UndoStack`
Em vez de cada widget reinventar histórico, o núcleo fornece uma infraestrutura única:
```cpp
namespace guik {

struct UndoCommand {
    virtual ~UndoCommand() = default;
    virtual std::string label() const = 0;          // Ex.: "Alterar Cutoff", "Editar Tag EXIF"
    virtual void redo() = 0;
    virtual void undo() = 0;
    virtual uint64_t mergeId() const { return 0; }  // != 0 permite coalescing
    virtual bool mergeWith(const UndoCommand& newer) { return false; }
};

class UndoStack {
public:
    void push(std::unique_ptr<UndoCommand> cmd);
    void beginTransaction(std::string label);       // Agrupa gestos/operações em lote
    void endTransaction();
    bool undo();
    bool redo();
    Signal<> onStackChanged;
};

} // namespace guik
```
- **Coalescing de Gestos:** `onDragStart` abre transação (ou usa `mergeId`), `onValueChanged` atualiza em tempo real e `onValueCommitted` (`onDragEnd`) fecha a entrada única no `UndoStack`. Arrastar um knob 200 frames gera **1 única entrada** de Undo.

### 3.2 `ShortcutManager` (Escopos, Conflitos e Scancodes)
- **Hierarquia de Escopos (maior → menor prioridade):**
  1. `Scope::TextEditing` (quando um `Textbox` ou `CodeEditor` está focado — bloqueia atalhos de tecla simples como `Space`, `R`, `L`, `C` ou notas musicais do `VirtualKeyboard`!)
  2. `Scope::ModalOverlay` (`Esc`, `Enter`, atalhos de diálogo)
  3. `Scope::FocusedWidget` (ex.: `Delete` em nó selecionado do `EqualizerGraph` ou `PianoRoll`)
  4. `Scope::ActiveWorkspace` (ex.: `VirtualKeyboard` QWERTY só ativo quando habilitado no workspace de áudio)
  5. `Scope::Window` (ex.: `Ctrl+1..9` para `WorkspaceSwitcher`)
  6. `Scope::Global` (ex.: `Ctrl+Z`, `Ctrl+Shift+Z`, `Ctrl+S`, `Ctrl+`/`-`/`0` para `user_ui_scale`)
- **Scancodes Físicos (`SDL_Scancode`) vs. Keycodes Lógicos (`SDL_Keycode`):**
  - Comandos mnemônicos (`Ctrl+S`, `Ctrl+Z`) usam **Keycode** (respeitam o layout do teclado do usuário).
  - O mapeamento musical do **`VirtualKeyboard`** usa obrigatoriamente **Scancode físico** (`SDL_SCANCODE_A`, `SDL_SCANCODE_W`, `SDL_SCANCODE_S`...), garantindo geometria piano correta em teclados **ABNT2, US, AZERTY e QWERTZ**!
- **Detecção de Conflitos:** ao registrar atalhos no mesmo escopo, o `ShortcutManager` emite diagnóstico em debug e permite remapeamento pelo usuário em JSON.

---

## 4. Acessibilidade Nativa (`AccessibilityBridge` via AccessKit)

Uma interface renderizada em GPU/SDF é invisível para leitores de tela por padrão. O `guik` projeta a árvore de widgets em uma **árvore semântica paralela** desde a Fase 1 usando **AccessKit** (`MIT` / `Apache-2.0`, bindings C oficiais), que traduz automaticamente para:
- **Windows:** UI Automation (UIA)
- **macOS:** `NSAccessibility`
- **Linux:** AT-SPI (Orca / D-Bus)

### Contrato Semântico por Widget (`SemanticNode`)
- **Role:** `Button`, `CheckBox`, `Switch`, `RadioButton`, `TextInput`, `Slider`, `SpinButton`, `ComboBox`, `ListBox`, `Table`, `Tree`, `Dialog`, `Menu`, `MenuItem`, `Tab`, `TabPanel`, `Status`, `Alert`, `Group`, `Canvas`.
- **Propriedades Expostas:** `accessible_label`, `accessible_description`, `value_text` (ex.: `"-6.2 dB"` ou `"440 Hz"`), `numeric_min/max/value`, `expanded`, `selected`, `checked`, `disabled`, `bounds_logical`.
- **Live Regions:** `Snackbar` e mensagens de validação (`Error`) anunciam mudanças como `Polite` ou `Assertive` para leitores de tela.
- **Ações de Acessibilidade:** suporta invocar `Click`, `Focus`, `SetValue`, `Increment`/`Decrement` e `ScrollIntoView` originados de ferramentas assistivas.
- **Integração com Preferências do SO:** detecta automaticamente **Alto Contraste** (ativa preset `HighContrastDark`/`Light`), tema escuro/claro do sistema e escala do monitor.

---

## 5. Internacionalização (i18n), Locale e Suporte RTL

- **Tabela de Strings (`StringTable`):** nenhum texto visível ao usuário (ex.: `"Select an item"`, `"Today"`, `"Cancel"`, nomes de meses/dias) fica hardcoded em inglês ou português nos widgets. Todos consultam chaves tipadas via `ctx.tr("guik.dropdown.placeholder")`, com catálogos embutidos `en-US` e `pt-BR` prontos de fábrica e carregamento de arquivos JSON adicionais pela aplicação.
- **Formatação por Locale:**
  - `CalendarPicker` / `DatePicker` respeitam `first_day_of_week`, nomes de meses e máscara de data do locale ativo — enquanto o modo **EXIF** oferece formato explícito `YYYY:MM:DD HH:MM:SS` (`DateFormatPreset::ExifIso`).
  - Separador decimal configurável (`.` vs `,`) com parsing tolerante em campos numéricos.
- **Espelhamento RTL:** suportado nativamente configurando `YGDirectionRTL` na raiz Yoga + inversão lógica de `Start`/`End` (`EdgeInsets::horizontal(start, end)`) e espelhamento automático de ícones direcionais (`chevron`, `arrow`).

---

## 6. Política de Ownership, Segurança de `Signal` e Licenças

### 6.1 Ownership e Zero Ponteiros Crus Dangling
- **Árvore de Widgets:** propriedade exclusiva estrita via `std::unique_ptr<Widget>` (`using WidgetPtr = std::unique_ptr<Widget>`). Todo widget recebe um `WidgetId` monotônico único (`uint64_t`) ao ser construído.
- **Referências Não-Proprietárias:** **proibido armazenar `Widget*` cru** em propriedades persistentes (`anchor`, `scroll_container`, `spectrum_backdrop`, `parent` de diálogo). Usa-se exclusivamente **`WeakRef<T>`** (resolução segura via tabela geracional no `WidgetRegistry` que retorna `nullptr` se o alvo já foi destruído).
- **Observadores de Dados Externos (Áudio/Tabelas):** usam `std::shared_ptr<const T>` ou `Handle` geracional, jamais ponteiros crus que possam expirar.

### 6.2 Semântica de `Signal<Args...>`
- **Afinidade de Thread:** `Signal` opera exclusivamente na **thread principal da UI** (verificado por `GUIK_ASSERT_MAIN_THREAD()` em builds Debug).
- **Ordem e Re-entrância Segura:** ouvintes disparam na ordem FIFO de registro. Se um callback conectar ou desconectar ouvintes (inclusive destruir a si mesmo!) durante `emit()`, o `Signal` usa *deferred compaction* (lista com flag de tombstone + limpeza ao sair do nível mais externo de emissão), evitando invalidação de iteradores e *use-after-free*.
- **RAII:** toda conexão retorna `ScopedConnection` (ou `ConnectionGroup` acoplado ao `Widget`) desconectando automaticamente no destrutor.

### 6.3 Separação Estrita de Licenças
| Camada | Licenças Permitidas | Observações |
| :--- | :--- | :--- |
| **Framework `guik_*`** | `GNU LGPL v3` (`Huilian Patrik Seidel`) com dependências permissivas (`MIT`, `zlib`, `FTL`, `Old MIT`) | Licenciado sob **GNU Lesser General Public License v3 (LGPL v3)**, mantendo interfaces desacopladas por camada. |
| **Fontes Embarcadas** (`Jost`, `Space Mono`) | `SIL OFL 1.1` | Exige inclusão do arquivo `LICENSE-FONTS.txt` na distribuição dos aplicativos (aviso legal padrão OFL). |
| **Decoders de Aplicação** (*Exif GUI Editor*: Exiv2 `GPL`, LibRaw `LGPL/CDDL`, LittleCMS `MIT`; *Decent Sampler*: codecs de áudio) | Definidas **no repositório de cada aplicativo**, fora do `guik` | O `guik` fornece apenas interfaces agnósticas (`IImageDecoder`, `IColorProfileTransform`, `IAudioFileDecoder`) para que a licença de terceiros de um app nunca contamine o kit. |
