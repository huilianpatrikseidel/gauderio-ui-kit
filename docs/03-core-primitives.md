# 03 — Núcleo Retained-Mode, Primitivos Base, Convenções, Estados e Eventos

Todos os widgets do **Gauderio UI Kit** derivam de um conjunto coeso de **primitivos arquiteturais** em `namespace gauderio::ui` (`guik::`). Este documento estabelece a política de ownership, a convenção estrita de nomenclatura, a máquina de estados derivada (fonte única de verdade) e os contratos das classes base.

---

## 1. Hierarquia dos Primitivos Base e Política de Ownership

- **Ownership na Árvore:** exclusivo via `using WidgetPtr = std::unique_ptr<Widget>;`. Todo widget recebe um `WidgetId` monotônico único.
- **Referências Não-Proprietárias:** jamais armazenar `Widget*` cru em campos persistentes; usar exclusivamente **`WeakRef<T>`** (resolução segura que retorna `nullptr` se o alvo foi destruído — detalhes em [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md#6-política-de-ownership-segurança-de-signal-e-licenças)).

```mermaid
classDiagram
    class Widget {
        +WidgetId id
        +LayoutProps layout
        +LayerCachePolicy layer_cache
        +bool visible
        +DirtyFlags dirty
        +onMount / onUnmount / onResize
    }
    class Control {
        +bool enabled
        +bool focusable
        +ControlState state() const
        +onPointer* / onKey* / onFocus / onBlur
    }
    class InputControl {
        +bool read_only
        +ValidationState validation_state
        +bool dirty
        +onBeforeChange / onValueChanged / onValueCommitted
    }
    class RangeControl {
        +double min, max, value, step
        +ScaleCurve curve
        +bool bipolar
        +onValueChanged / onValueCommitted / onDragStart / onDragEnd
    }
    class OverlayBase {
        +bool open, modal
        +bool close_on_backdrop, close_on_escape
        +ZLayer z_layer
        +BlurSnapshotMode blur_snapshot_mode
        +onOpenChanged / onBeforeClose
    }
    class MenuBase {
        +std::vector~MenuItem~ items
        +onItemTriggered / onOpenChanged
    }
    class InteractivePlotCanvas {
        +Viewport2D view
        +GridSnapConfig snap
        +onViewportChanged / onCanvasClick
    }
    class ScrollView {
        +ScrollPolicy scroll_x, scroll_y
        +onScroll
    }
    class VirtualScrollView {
        +size_t item_count
        +onScroll / onVisibleRangeChanged
    }

    Widget <|-- Control
    Widget <|-- OverlayBase
    Widget <|-- ScrollView
    ScrollView <|-- VirtualScrollView
    Control <|-- InputControl
    Control <|-- MenuBase
    Control <|-- InteractivePlotCanvas
    InputControl <|-- RangeControl
```

---

## 2. Convenção Estrita de Nomenclatura (Lint de API)

Para eliminar inconsistências entre widgets, **toda a API pública** segue estas regras:

| Categoria | Padrão Obrigatório | Exemplos Corretos | Evitar |
| :--- | :--- | :--- | :--- |
| **Alteração de valor (ao vivo)** | `onValueChanged(...)` | `Textbox`, `Checkbox`, `Toggle`, `Slider`, `Knob`, `ColorPicker`, `DatePicker`, `XYPad`, `ComboBox`, `InputStepper` | `onChange`, `onChanged`, `onValueChange`, `onToggled` |
| **Confirmação / ponto de Undo** | `onValueCommitted(...)` | Dispara em `Enter`, `Blur`, `onDragEnd` ou fim de snap | `onCommit`, `onColorCommitted` |
| **Seleção em coleção** | `onSelectionChanged(...)` | `Listbox`, `DropdownList`, `RadioGroup`, `SegmentedButton`, `DataTable`, `TreeView`, `PianoRoll` | `onSelected`, `onSelectChanged`, `onIndexChanged` |
| **Abertura / Expansão** | `onOpenChanged(bool open)` | `Overlay`, `Dialog`, `Popup`, `SideSheet`, `BottomSheet`, `DropdownMenu`, `Submenu`, `Accordion` | `onExpandChanged`, `onToggle` |
| **Guarda cancelável pré-fechamento** | `onBeforeClose(CloseReason, bool& allow)` | `Overlay`, `Dialog`, `Window`, `DialogWindow` | `onDismissRequest` |
| **Ação discreta / clique** | `onClick(...)` / `onItemTriggered(...)` | `Button`, `Link`, `Card`, `MenuBase` | Misturar `onActivated` em botões |
| **Prop de fechar ao clicar no fundo** | `close_on_backdrop` (`bool`) | Todos derivados de `OverlayBase` | `close_on_backdrop_click` |
| **Camada Z** | `z_layer` (`ZLayer` enum) → resolve para `z_index.*` (`int`) | `OverlayBase::z_layer = ZLayer::Dialog` | Confundir enum `z_layer` com token `z_index` |

---

## 3. Máquina de Estados Derivada (`ControlState` — Fonte Única de Verdade)

> **Regra Anti-Duplicação:** `ControlState` **não é mutável diretamente pelo usuário**. As propriedades tipadas (`enabled`, `read_only`, `validation_state`, `dirty`, `open/expanded`, `checked/selected`) são a **única fonte de verdade**; `Control::state()` projeta dinamicamente o bitmask combinando propriedades + estado efêmero de interação (ponteiro/teclado/arrasto) para consulta do renderizador e de acessibilidade.

```cpp
namespace guik {

enum class ControlState : uint32_t {
    Normal        = 0,
    Hovered       = 1 << 0,  // Efêmero: ponteiro sobre a caixa de hit-test
    Pressed       = 1 << 1,  // Efêmero: botão primário ou Space/Enter pressionado
    Focused       = 1 << 2,  // Efêmero: foco lógico ativo
    FocusVisible  = 1 << 3,  // Efêmero: foco originado por teclado (exibe anel SDF)
    Dragging      = 1 << 4,  // Efêmero: captura ativa de ponteiro em arrasto
    FineAdjusting = 1 << 5,  // Efêmero: modificador de precisão (Shift/Ctrl) durante Dragging
    Selected      = 1 << 6,  // Derivado de propriedade de seleção
    Checked       = 1 << 7,  // Derivado de valor booleano / CheckState::Checked
    Indeterminate = 1 << 8,  // Derivado de CheckState::Indeterminate
    Expanded      = 1 << 9,  // Derivado de open / expanded == true
    Dirty         = 1 << 10, // Derivado de valor alterado desde o último commit
    Disabled      = 1 << 11, // Derivado de enabled == false (ou ancestral desabilitado)
    ReadOnly      = 1 << 12, // Derivado de read_only == true
    Error         = 1 << 13, // Derivado de validation_state == ValidationState::Error
    Warning       = 1 << 14, // Derivado de validation_state == ValidationState::Warning
    Loading       = 1 << 15  // Derivado de loading == true
};

} // namespace guik
```

---

## 4. Sistema de Eventos Universais (`Signal<Args...>`)

Todos os eventos são **main-thread affine**, ordenados FIFO e seguros contra re-entrância (ver [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md#62-semântica-de-signalargs)).

### Eventos de Ciclo de Vida (herdados de `Widget`)
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onMount` / `onUnmount` | `Signal<>` | Anexação ou remoção de uma `Window` ativa |
| `onResize` | `Signal<RectF>` | Alteração de geometria computada pelo Yoga |
| `onThemeChanged` | `Signal<const ThemeTokens&>` | Troca global de preset, `AccentColor` ou patch de tokens |

### Eventos de Entrada (herdados de `Control`, roteamento *Capture → Target → Bubble*)
| Evento | Assinatura C++20 | Quando Dispara |
| :--- | :--- | :--- |
| `onPointerEnter` / `onPointerLeave` | `Signal<const PointerEvent&>` | Entrada/saída na área de hit-test |
| `onPointerDown` / `onPointerUp` / `onPointerMove` | `Signal<const PointerEvent&>` | Mouse, caneta ou toque (inclui `button`, `modifiers`, `click_count`) |
| `onWheel` / `onPinchZoom` | `Signal<const WheelEvent&>` / `Signal<const PinchEvent&>` | Roda, trackpad 2 dedos e pinça |
| `onKeyDown` / `onKeyUp` | `Signal<const KeyEvent&>` | Contém ambos `keycode` lógico e `scancode` físico |
| `onTextInput` | `Signal<std::string_view>` | Texto UTF-8 composto via IME |
| `onFocus` / `onBlur` | `Signal<FocusReason>` | Ganho ou perda de foco |
| `onContextMenu` | `Signal<Vec2F>` | Botão direito ou tecla Menu / `Shift+F10` |
| `onFileDrop` | `Signal<std::span<const std::string>>` | Arquivos arrastados do SO sobre o widget |
| `onStateChanged` | `Signal<ControlState prev, ControlState next>` | Mudança no bitmask derivado `state()` |

---

## 5. Propriedades Universais (herdadas de `Widget`)

| Propriedade | Tipo C++20 | Padrão | Descrição |
| :--- | :--- | :--- | :--- |
| `name` | `std::string` | `""` | Chave opcional para âncoras, busca, testes e debug |
| `visible` | `bool` | `true` | Quando `false`, remove do layout Yoga e da pintura |
| `opacity` | `float` | `1.0f` | Opacidade de grupo (`< 1.0` usa render target pooled para composição correta) |
| `layout` | `LayoutProps` | Flex padrão | Propriedades Yoga em `LogicalPx` (`dp`), suportando direção LTR/RTL |
| `surface_style` | `SurfaceStyle` | `Default` | `Flat`, `Outlined`, `Elevated`, `NeumorphicOutset`, `NeumorphicInset`, `Glass` |
| `layer_cache` | `LayerCachePolicy` | `None` | `None`, `Auto` (cache de subárvore estática atrás de medidores 60 FPS) |
| `tooltip` | `std::string` | `""` | Chave i18n ou texto que acopla automaticamente um `Tooltip` |
| `style_override` | `std::optional<StyleOverride>` | `std::nullopt` | Sobrescrita pontual sem quebrar o tema global |
| `accessible_label` / `accessible_role` | `std::string` / `SemanticRole` | Auto | Projeção na árvore AccessKit ([11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md#4-acessibilidade-nativa-accessibilitybridge-via-accesskit)) |

---

## 6. Especificação dos Primitivos Base

### 6.1 `Control` (`Widget`)
- **Estados Derivados:** `Normal`, `Hovered`, `Pressed`, `Focused`, `FocusVisible`, `Dragging`, `Disabled`.
- **Propriedades:** `enabled` (`bool = true`), `focusable` (`bool = true`), `tab_index` (`int = 0`), `cursor` (`CursorType = Default`), `hit_slop` (`EdgeInsets = {0}`).
- **Tokens:** `color.border.focus`, `sizing.focus_ring_width`, `sizing.focus_ring_offset`, `effect.opacity_disabled`, `motion.duration_fast`.

### 6.2 `InputControl` (`Control -> Widget`)
- **Estados Derivados:** Herda `Control` + `ReadOnly`, `Error`, `Warning`, `Dirty`.
- **Eventos:** `onBeforeChange(const ValueEvent&, bool& allow)`, `onValueChanged(...)`, `onValueCommitted(...)`, `onValidationChanged(ValidationResult)`.
- **Propriedades:** `label`, `help_text`, `error_message`, `read_only` (`bool = false`), `required` (`bool = false`), `validation_state` (`None | Valid | Warning | Error`), `dirty` (`bool = false`), `popup_tip_text`.
- **Tokens:** `color.bg.input`, `color.bg.input_disabled`, `color.border.default`, `color.border.strong`, `color.border.focus`, `color.status.danger`, `color.status.warning`, `color.text.*`, `radius.sm`, `sizing.control_md`.

### 6.3 `RangeControl` (`InputControl -> Control -> Widget`)
- **Estados Derivados:** Herda `InputControl` + `Dragging`, `FineAdjusting`.
- **Eventos:** `onValueChanged(double value, double normalized)`, `onValueCommitted(double final_value)`, `onDragStart(double initial_value)`, `onDragEnd(double final_value)`, `onResetToDefault(double default_value)`.
- **Propriedades:** `min_value`, `max_value`, `default_value`, `value`, `step` (`0` = contínuo), `scale_curve` (`Linear | Logarithmic | Exponential | Decibel | Skewed`), `skew_factor`, `bipolar`, `fine_drag_multiplier` (`0.1f`), `relative_mouse_drag` (`bool = true`, com fallback automático no Wayland), `double_click_resets` (`bool = true`), `wheel_step_enabled` (`bool = true`), `unit_suffix`, `value_formatter`, `bound_param` (`std::optional<ParamSyncBinding>` — sincronia opcional com `ParamSyncStore` sem feedback loop).
- **Tokens:** `color.accent.primary`, `color.bg.surface_subtle`, `color.text.primary`, `typography.font_mono`, `typography.tabular_nums`, `motion.duration_fast`.

### 6.4 `OverlayBase` (`Widget`)
- **Estados Derivados:** `Closed`, `Opening`, `Expanded` (Open), `Closing`.
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`, `onBackdropClick()`.
- **Propriedades:** `open` (`bool = false`), `modal` (`bool = false`), `backdrop_dim` (`bool = false`), `backdrop_blur` (`bool = false`), `blur_snapshot_mode` (`CaptureOnOpen` para modais / `LiveCapped30Hz` opcional), `close_on_backdrop` (`bool = true`), `close_on_escape` (`bool = true`), `trap_focus` (`bool = true` se modal), `restore_focus_on_close` (`bool = true`), `z_layer` (`ZLayer`), `anchor` (`WeakRef<Widget>`), `placement` (`Placement` com auto-flip).
- **Tokens:** `color.bg.backdrop`, `color.bg.surface_elevated`, `color.bg.glass_tint`, `color.bg.glass_fallback`, `elevation.md`, `elevation.lg`, `effect.blur_quality`, `effect.backdrop_blur_md`, `z_index.*`, `motion.duration_normal`, `motion.ease_decelerate`, `motion.ease_accelerate`.

### 6.5 `MenuBase` (`Control -> Widget`)
- **Estados Derivados:** `Normal`, `Expanded` + por item: `Hovered`, `Pressed`, `Disabled`, `Checked`, `Expanded` (Submenu).
- **Eventos:** `onItemTriggered(const MenuItemId&)`, `onItemHovered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `items` (`std::vector<MenuItem>`), `show_shortcuts`, `show_icons`, `typeahead_search`, `max_height` (`400.0f` dp).
- **Tokens:** `color.bg.surface_elevated`, `color.bg.surface_hover`, `color.bg.surface_selected`, `color.border.default`, `color.border.subtle`, `color.text.*`, `radius.md`, `spacing.xs`, `spacing.sm`, `sizing.icon_sm`, `elevation.md`, `z_index.dropdown`.

### 6.6 `InteractivePlotCanvas` (`Control -> Widget`)
- **Papel:** Motor vetorial 2D compartilhado por `CurveEditor`, `ADSREnvelopeEditor`, `EqualizerGraph`, `AutomationLane`, `WaveformDisplay`, `PianoRoll`, `KeyZoneEditor`, `SpectrumAnalyzer`, `Spectrogram`, `OscilloscopePhaseMeter`, `ImageViewport`, `DesignerCanvas` e `MapView`.
- **Recursos:** coordenadas `Mundo ↔ Tela` (`Linear` ou `Logarithmic`), suporte nativo a eixo X em **ticks inteiros PPQ (`int64_t`)** via `TempoMap` para timelines musicais, zoom/pan suave, grade, snap e marquee selection.
- **Estados Derivados:** `Normal`, `Hovered`, `Panning`, `Zooming`, `BoxSelecting`, `Dragging`.
- **Eventos:** `onViewportChanged(RectD world_bounds)`, `onCanvasClick(Vec2D world_pos, Modifiers)`, `onMarqueeSelection(RectD world_rect)`.
- **Tokens:** `color.bg.surface_subtle`, `color.border.subtle`, `color.audio.grid_*`, `color.audio.curve_primary`, `color.audio.curve_fill`, `color.accent.primary_subtle`, `typography.font_mono`, `typography.size_xs`.

### 6.7 `ScrollView` (`Widget`) e `VirtualScrollView` (`ScrollView -> Widget`)
- **`ScrollView` (Não-Virtualizado):** contêiner genérico com `Scrollbar` horizontal/vertical para formulários, painéis de propriedades e conteúdos heterogêneos de altura variável (usado por `Container.scrollable == true`).
- **`VirtualScrollView` (Virtualizado `O(visíveis)`):** especialização de alta escala para `Listbox`, `DropdownList`, `ComboBox`, `DataTable`, `TreeTable` e `ThumbnailGrid` (virtualização 1D e 2D, suportando **alturas de linha variáveis** via árvore de *prefix-sums* / Fenwick tree além do modo rápido de altura fixa!).
- **Eventos:** `onScroll(Vec2F offset)`, `onVisibleRangeChanged(size_t first_idx, size_t last_idx)`, `onReachTop()`, `onReachBottom()`.
- **Tokens:** `sizing.scrollbar_width`, `sizing.scrollbar_hover_width`, `color.bg.surface_subtle`, `color.border.strong`, `motion.spring_gentle`.
