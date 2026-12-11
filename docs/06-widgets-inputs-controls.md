# 06 — Widgets de Entrada, Seleção, Curvas e Pickers (25 Widgets)

Catálogo completo de botões, chaves de estado, entradas de texto, seletores, controles contínuos (incluindo o **`Knob` unificado** com modo neumórfico), editor de curvas 2D (**`CurveEditor`**) e pickers. Todos seguem a convenção `onValueChanged` / `onValueCommitted` / `onSelectionChanged` / `onOpenChanged` ([03-core-primitives.md](03-core-primitives.md)), tokens com contraste WCAG validado (`on_primary`, `on_danger`) ([02-design-tokens.md](02-design-tokens.md)) e strings i18n ([11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md)).

> [!IMPORTANT]
> **Contrato de Animações a Nível de Framework (*Zero Animation Boilerplate* nas Aplicações):**
> Todas as micro-animações de estado e transição residem **exclusivamente dentro do `guik`** — aplicações consumidoras nunca escrevem código manual de interpolação ou fade de UI. Qualquer ajuste futuro de timing, mola ou estilo no framework propaga-se automaticamente a todos os softwares (Exif GUI Editor, Decent Sampler Editor, etc.):
> - **`Button`:** transição suave de cor em OKLab no hover (`110 ms`, `EaseOutCubic`).
> - **`StateSwitchControl` & `Toggle`:** mola criticamente amortecida (`motion.spring_snappy`, $\zeta = 1.0$) deslizando o thumb e interpolando cor da trilha em OKLab tanto ao ligar quanto ao desligar (`0 ↔ 1`).
> - **`Checkbox`:** transição bidirecional suave (`135 ms`, `EaseOutCubic`) de preenchimento, borda e checkmark (`0 ↔ 1`).
> - **`RadioButton`:** mola criticamente amortecida (`motion.spring_snappy`) escalando o ponto interno e interpolando borda ao marcar e desmarcar (`0 ↔ 1`).
> - **`SegmentedButton` & `WorkspaceSwitcher`:** indicador ativo deslizante com mola `spring_snappy`.
> - **`DropdownList`:** abertura (`150 ms`, `EaseOutCubic`) e fechamento (`135 ms`, `EaseInOutCubic`) com morph dos cantos inferiores, recorte progressivo, renderização na **camada overlay diferida do `DrawList` (`beginOverlay`/`endOverlay`/`flushOverlays`)** para nunca ser ocultado por widgets irmãos (inclusive dentro de `Dialog` ou `ScrollView`), hit-test prioritário de popups ativos no `EventRouter`, e fechamento animado automático ao perder foco.
> - **`ThemeManager`:** fade global suave em OKLab (`250 ms`) interpolando todos os tokens de cor (incluindo bordas, texto desabilitado, scrim, acento e sombras) preservando automaticamente `custom_accent_` entre presets *Dark* / *Light*.
> - Todas as animações respeitam `motion.reduced_motion` e encerram com retorno imediato do loop híbrido a **`Sleeping` (`0%` CPU)**.

---

## 1. `Button` `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** 1 `SdfRoundedBox` (ou `SdfNeumorphicBox`) + anel de foco externo separado (`sizing.focus_ring_offset`) + ícone SVG opcional + rótulo.
- **Estados:** `Normal`, `Hovered`, `Pressed`, `Focused`, `FocusVisible`, `Loading`, `Disabled`.
- **Eventos:** `onClick(const PointerEvent&)`, `onLongPress()`.
- **Propriedades:** `label`, `variant` (`Primary | Secondary | Outline | Ghost | Danger | Neumorphic`), `size` (`Sm | Md | Lg`), `shape` (`Rounded | Pill | Square | Circle`), `leading_icon`, `trailing_icon`, `loading` (`false`), `full_width` (`false`), `repeat_on_hold` (`false`).
- **Tokens:** `color.accent.primary`, `primary_hover`, `primary_active`, `accent.on_primary`, `color.bg.surface`, `surface_hover`, `surface_active`, `color.status.danger`, `danger_hover`, `danger_active`, `status.on_danger`, `color.border.default`, `focus`, `color.text.primary`, `disabled`, `neu.*`, `radius.sm`, `pill`, `sizing.control_*`, `icon_sm`, `focus_ring_*`, `spacing.sm`, `md`, `typography.size_md`, `weight_semibold`, `effect.opacity_disabled`, `motion.duration_fast`.

---

## 2. `SplitButton` `[P0]`
- **Herança:** `Control -> Widget` (botão primário + gatilho `DropdownMenu` unido com divisor interno de `1 dp`)
- **Estados:** `PrimaryHovered` / `PrimaryPressed`, `ArrowHovered` / `ArrowPressed`, `Expanded` (menu aberto), `FocusVisible`, `Disabled`.
- **Eventos:** `onClick()` (ação padrão), `onItemTriggered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `label`, `icon`, `variant` (`Secondary`), `size` (`Md`), `menu_items`, `sync_label_to_last_action` (`false`).
- **Tokens:** Tokens de `Button` + `DropdownMenu`.

---

## 3. `SegmentedButton` (Segmented Control) `[P0]`
- **Herança:** `InputControl -> Control -> Widget`
- **Renderização SDF:** Moldura externa limpa (`radius.sm`) com fundo sutil de seleção (`color.bg.surface_selected`) + **linha inferior de `2 dp` em `color.accent.primary`** (deslizando via `motion.spring_snappy` $\zeta = 1.0$, sem checkmark; apenas o `WorkspaceSwitcher` da barra de título usa fundo transparente).
- **Estados:** Por segmento: `Normal`, `Hovered`, `Selected`, `Pressed`, `FocusVisible`, `Disabled`.
- **Eventos:** `onSelectionChanged(std::span<const size_t> selected_indices)`.
- **Propriedades:** `segments`, `multi_select` (`false`), `selection_indicator` (`FillAndBottomLine | BottomAccentLine`, padrão `FillAndBottomLine`), `show_checkmark` (`false`), `shape` (`Rounded | Pill`, padrão `Rounded`), `equal_width` (`true`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `surface_selected`, `color.border.default`, `subtle`, `focus`, `color.accent.primary`, `color.text.primary`, `secondary`, `disabled`, `radius.sm`, `sizing.control_sm`, `control_md`, `icon_sm`, `spacing.sm`, `typography.size_sm`, `weight_semibold`, `motion.spring_snappy`.

---

## 4. `FloatingButton` (FAB) `[P2]`
- **Herança:** `Button -> Control -> Widget`
- **Estados:** Herda `Button` + `Extended` / `Compact`.
- **Eventos:** `onClick(const PointerEvent&)`.
- **Propriedades:** `icon`, `label`, `extended` (`false`), `corner` (`BottomRight`), `margin` (`{24.f, 24.f}`).
- **Tokens:** `color.accent.primary`, `primary_hover`, `primary_active`, `accent.on_primary`, `radius.pill`, `elevation.fab`, `z_index.floating`, `sizing.control_lg`, `icon_md`, `spacing.md`, `lg`, `motion.spring_snappy`.

---

## 5. `StateSwitchControl` `[P0 — Base de Chaves Binárias]`
- **Herança:** `InputControl -> Control -> Widget` *(implementada **antes** de `Toggle` e `ChannelStateControls`)*
- **Renderização SDF:** Botão binário polimórfico (circular, quadrado ou pílula) que alterna ícone SVG, rótulo e cor semântica com redundância não-cromática.
- **Estados:** `Normal` (`value == false`), `Checked` (`value == true`), `Hovered`, `Pressed`, `FocusVisible`, `Disabled`, `ReadOnly`.
- **Eventos:** `onValueChanged(bool active)`, `onValueCommitted(bool active)`.
- **Propriedades:** `value` (`bool = false`), `on_icon` / `off_icon`, `on_label` / `off_label`, `active_color` / `active_ink` (`std::optional<Color>`), `shape` (`Circle | Rounded | Pill`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `color.accent.primary`, `accent.on_primary`, `primary_subtle`, `color.border.default`, `focus`, `color.text.primary`, `radius.pill`, `sizing.control_md`, `icon_md`, `motion.duration_fast`.

---

## 6. `Toggle` (Toggle Switch) `[P0]`
- **Herança:** `StateSwitchControl -> InputControl -> Control -> Widget`
- **Renderização SDF:** Trilho em pílula + thumb circular animado com `motion.spring_snappy` ($\zeta = 1.0$) e leve alongamento ao pressionar.
- **Estados:** Herda `StateSwitchControl` (`Normal`, `Checked`, `Hovered`, `Pressed`, `FocusVisible`, `Disabled`, `ReadOnly`).
- **Eventos:** `onValueChanged(bool checked)`, `onValueCommitted(bool checked)`.
- **Propriedades:** `value` (`bool = false`), `label`, `show_inline_labels` (`false`), `on_text` / `off_text` (i18n), `size` (`Sm | Md | Lg`).
- **Tokens:** `color.accent.primary`, `primary_hover`, `accent.on_primary`, `color.bg.surface_subtle`, `surface_elevated`, `color.border.default`, `focus`, `color.text.primary`, `radius.pill`, `elevation.sm`, `typography.size_xs`, `weight_semibold`, `effect.opacity_disabled`, `motion.spring_snappy`.

---

## 7. `Checkbox` (e `CheckboxList`) `[P0]`
- **Herança:** `InputControl -> Control -> Widget`
- **Estados:** `Normal` (`Unchecked`), `Checked`, `Indeterminate`, `Hovered`, `Pressed`, `FocusVisible`, `Error`, `Disabled`, `ReadOnly`.
- **Eventos:** `onValueChanged(CheckState state)`, `onValueCommitted(CheckState state)`; em `CheckboxList`: `onSelectionChanged(std::span<const size_t>)`.
- **Propriedades:** `value` (`CheckState = Unchecked`), `tristate` (`false`), `label`, `description`, `label_placement` (`End | Start`).
- **Tokens:** `color.bg.input`, `input_disabled`, `color.accent.primary`, `primary_hover`, `accent.on_primary`, `color.border.default`, `strong`, `focus`, `color.status.danger`, `color.text.primary`, `secondary`, `disabled`, `radius.xs`, `spacing.sm`, `typography.size_md`, `motion.spring_snappy`.

---

## 8. `RadioButton` (e `RadioGroup`) `[P0]`
- **Herança:** `InputControl -> Control -> Widget`
- **Estados:** `Normal`, `Checked` (Selected), `Hovered`, `Pressed`, `FocusVisible`, `Error`, `Disabled`, `ReadOnly`.
- **Eventos:** Em `RadioButton`: `onValueChanged(bool selected)`; em `RadioGroup`: `onSelectionChanged(std::string_view selected_value)`.
- **Propriedades:** `option_value`, `label`, `selected`, `orientation` (no `RadioGroup`: `Vertical | Horizontal`).
- **Tokens:** `color.bg.input`, `color.accent.primary`, `primary_hover`, `color.border.default`, `strong`, `focus`, `color.status.danger`, `color.text.primary`, `disabled`, `radius.pill`, `spacing.sm`, `typography.size_md`, `motion.spring_snappy`.

---

## 9. `Textbox` (Text Field / Input Field) `[P0]`
- **Herança:** `InputControl -> Control -> Widget` (sobre `TextDocument` em [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md))
- **Renderização SDF:** Seleção por grafema (`libgrapheme`), BiDi (`SheenBidi`), wrap (`libunibreak`), IME completo, menu de contexto padrão, e **parada automática do piscar do caret após 10 s de inatividade** (mantendo `< 0.1%` CPU em repouso).
- **Estados:** `Normal`, `Hovered`, `Focused`, `FocusVisible`, `Dirty`, `ReadOnly`, `Error`, `Warning`, `Disabled`.
- **Eventos:** `onValueChanged(std::string_view text)`, `onValueCommitted(std::string_view text)`, `onSubmit(std::string_view text)`, `onSelectionChanged(TextRange)`, `onClear()`.
- **Propriedades:** `value` (`std::string`), `placeholder` (i18n), `multiline` (`false`), `password_mode` (`false`), `clearable` (`false`), `max_length` (`0`), `input_filter`, `leading_icon`, `trailing_widget`, `monospace` (`false`).
- **Tokens:** `color.bg.input`, `input_disabled`, `surface_subtle`, `color.border.default`, `strong`, `focus`, `color.accent.primary`, `primary_subtle`, `color.status.danger`, `warning`, `color.text.primary`, `secondary`, `muted`, `disabled`, `typography.font_ui`, `font_mono`, `size_md`, `radius.sm`, `sizing.control_md`, `spacing.sm`, `border.width_thin`.

---

## 10. `DropdownList` `[P0]`
- **Herança:** `Picker -> InputControl -> Control -> Widget`
- **Renderização SDF:** Campo de disparo com `radius.sm` e menu flutuante elevado; a opção selecionada dentro da lista mantém o **fundo sutil de seleção (`color.bg.surface_selected`) + linha inferior de `2 dp` em `color.accent.primary`** (sem checkmark).
- **Estados:** `Normal`, `Hovered`, `Focused`, `FocusVisible`, `Expanded`, `Error`, `Disabled`, `ReadOnly`.
- **Eventos:** `onSelectionChanged(std::optional<size_t> index, std::string_view value)`, `onOpenChanged(bool open)`.
- **Propriedades:** `options`, `selected_index`, `selection_indicator` (`FillAndBottomLine | BottomAccentLine`, padrão `FillAndBottomLine`), `placeholder` (chave i18n `guik.dropdown.placeholder`), `max_dropdown_height` (`280.0f`), `clearable` (`false`).
- **Tokens:** `color.bg.input`, `surface_elevated`, `surface_hover`, `surface_selected`, `color.accent.primary`, `color.border.default`, `strong`, `focus`, `color.text.primary`, `muted`, `disabled`, `radius.sm`, `md`, `sizing.control_md`, `icon_sm`, `spacing.sm`, `elevation.md`, `z_index.dropdown`, `motion.duration_fast`.

---

## 11. `ComboBox` `[P0]`
- **Herança:** `Picker -> InputControl -> Control -> Widget` (combina `Textbox` + botão limpar `×` + lista filtrável)
- **Estados:** Herda `Textbox` + `Expanded`, `Filtering`.
- **Eventos:** `onValueChanged(std::string_view value, bool is_custom)`, `onValueCommitted(std::string_view value, bool is_custom)`, `onFilterTextChanged(std::string_view query)`, `onOpenChanged(bool open)`.
- **Propriedades:** `options`, `value`, `allow_custom_value` (`true`), `filter_mode` (`None | Prefix | ContainsCaseInsensitive | Fuzzy | Custom`), `open_on_focus` (`false`), `clearable` (`true`).
- **Tokens:** Tokens de `Textbox` + `DropdownList`.

---

## 12. `Listbox` `[P0]`
- **Herança:** `VirtualScrollView -> ScrollView -> Widget` (contrato de `InputControl`)
- **Estados:** Por item: `Normal`, `Hovered`, `Selected`, `Focused`, `Disabled`; global: `Empty`, `Disabled`.
- **Eventos:** `onSelectionChanged(std::span<const size_t> indices)`, `onItemTriggered(size_t index)`.
- **Propriedades:** `items` (ou `std::shared_ptr<IListDataSource>`), `selection_mode` (`Single | Multiple | Extended`), `item_height` (`32.0f`), `show_checkboxes` (`false`), `reorderable` (`false`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `surface_selected`, `color.border.default`, `focus`, `color.text.primary`, `muted`, `disabled`, `radius.md`, `spacing.xs`, `sm`, `typography.size_md`, `sizing.scrollbar_width`.

---

## 13. `InputStepper` `[P0]`
- **Herança:** `RangeControl -> InputControl -> Control -> Widget`
- **Estados:** Herda `RangeControl` + `AtMin`, `AtMax`, `EditingText`.
- **Eventos:** `onValueChanged(double value, double normalized)`, `onValueCommitted(double value)`, `onDragStart(double)`, `onDragEnd(double)`, `onResetToDefault(double)`.
- **Propriedades:** `min_value`, `max_value`, `value`, `step` (`1.0`), `precision` (`0`), `editable_text` (`true`), `button_layout` (`SplitSides | RightCluster | RightVertical`), `wrap_around` (`false`).
- **Tokens:** `color.bg.input`, `surface_hover`, `color.accent.primary`, `primary_hover`, `accent.on_primary`, `color.border.default`, `focus`, `color.text.primary`, `disabled`, `typography.font_mono`, `size_md`, `tabular_nums`, `radius.sm`, `sizing.control_md`, `spacing.xs`.

---

## 14. `Slider` `[P0]`
- **Herança:** `RangeControl -> InputControl -> Control -> Widget`
- **Estados:** Herda `RangeControl` (`Normal`, `Hovered`, `Dragging`, `FineAdjusting`, `FocusVisible`, `Disabled`, `ReadOnly`).
- **Eventos:** `onValueChanged(double value, double normalized)`, `onValueCommitted(double value)`, `onRangeChanged(double low, double high)` (no modo duplo), `onDragStart`, `onDragEnd`, `onResetToDefault`.
- **Propriedades:** `orientation` (`Horizontal | Vertical`), `range_mode` (`false`), `show_value_bubble` (`Never | OnHoverOrDrag | OnDrag | Always`), `show_ticks`, `tick_interval`, `show_minmax_labels`, `leading_icon`, `trailing_icon`.
- **Tokens:** `color.bg.surface_subtle`, `color.accent.primary`, `primary_hover`, `primary_subtle`, `color.bg.tooltip`, `color.text.primary`, `secondary`, `inverse`, `color.border.focus`, `radius.pill`, `elevation.sm`, `typography.font_mono`, `size_xs`, `tabular_nums`, `motion.duration_fast`.

---

## 15. `Knob` (Virtual Knob Unificado — Plano Sóbrio & Opcional Neumórfico) `[P0 — Áudio / Controle Rotativo]`
- **Herança:** `RangeControl -> InputControl -> Control -> Widget`
- **Decisão Arquitetural:** unifica os antigos `Knob` e `NeumorphicKnob` em um **único widget** com padrão **plano arquitetural sóbrio** (`FlatArc`, `FlatTicks`, `ArcWithValue` — mesma superfície fosca e borda de `1 dp` de botões/pads, zero gradiente 3D ou sombra projetada) e modo opcional `Neumorphic` ativado sob demanda no preset *Soft Neumorphic*. Elimina duplicação de arrasto, precisão fina, duplo clique de reset, arco de modulação visual e binding `ParamSyncStore`.
- **Renderização SDF:** 2 draw calls GPU: disco SDF plano com borda nítida de `1 dp` (ou `SdfNeumorphicCircle` quando `style == Neumorphic`) + `SdfArc` / ticks radiais (unipolar `0..100%` ou bipolar com centro no topo `12h`). Arrasto vertical infinito usa `relative_mouse_drag` com fallback seguro no Wayland.
- **Estados:** Herda `RangeControl` (`Normal`, `Hovered`, `Dragging`, `FineAdjusting`, `FocusVisible`, `Disabled`, `ReadOnly`) + `Modulated` (arco secundário animado quando a aplicação fornece `modulation_offset`).
- **Eventos:** `onValueChanged(double value, double normalized)`, `onValueCommitted(double value)`, `onDragStart(double)`, `onDragEnd(double)`, `onResetToDefault(double)`, `onContextMenu(Vec2F pos)`.
- **Propriedades:** `style` (`FlatArc | FlatTicks | ArcWithValue | Neumorphic`, padrão `FlatArc`), `ring_style` (`ContinuousArc | RadialTicks | LedSegments | None`), `led_segment_count` (`21`), `pointer_style` (`Line | Dot | Notch`), `diameter` (`54.0f`), `bipolar` (`false`), `start_angle_deg` (`135.0f`), `end_angle_deg` (`405.0f`), `drag_mode` (`Vertical | Horizontal | Circular`), `drag_sensitivity_px` (`180.0f`), `fine_drag_multiplier` (`0.1f`), `double_click_resets` (`true`), `value_display_mode` (`AlwaysBelow | CenterValue | ReplaceLabelOnDrag | FloatingTooltip | Hidden`), `modulation_offset` (`0.0f`), `bound_param` (`std::optional<ParamSyncBinding>`).
- **Tokens:** `neu.*`, `color.audio.knob_arc_track`, `knob_arc_fill`, `knob_pointer`, `color.accent.secondary`, `color.bg.surface`, `color.border.default`, `focus`, `color.text.primary`, `secondary`, `typography.font_ui`, `font_mono`, `size_xs`, `md`, `tabular_nums`, `elevation.sm`, `effect.opacity_disabled`, `motion.duration_fast`.

---

## 16. `CurveEditor` *(NN/g: 2D-Matrix Input Control)* `[P0 — Base de ADSR / Curvas]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Nota de Nomenclatura:** renomeado de `Matrix2DControl` para **`CurveEditor`** para evitar colisão semântica com `RoutingMatrix`. Base direta do `ADSREnvelopeEditor` e ideal para curvas RGB/Luminância em fotografia.
- **Renderização SDF:** Grade + histograma de fundo opcional em 1 batch + spline monotônica cúbica/Bézier (`SdfBezier`) + linhas guias em cruz no ponto ativo + nós arrastáveis.
- **Estados:** `Normal`, `Hovered` (ponto ou segmento), `Dragging`, `FineAdjusting`, `Disabled`, `ReadOnly`.
- **Eventos:** `onValueChanged(std::span<const CurvePoint>)`, `onValueCommitted(std::span<const CurvePoint>)`, `onSelectionChanged(std::optional<size_t> point_index)`.
- **Propriedades:** `points`, `interpolation` (`Linear | MonotoneCubic | CatmullRom | CubicBezier`), `channels`, `background_histogram`, `lock_endpoints_x` (`true`), `grid_subdivisions` (`4`), `allow_add_remove` (`true`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `color.border.default`, `color.accent.primary`, `primary_subtle`, `color.audio.curve_primary`, `curve_fill`, `grid_beat`, `color.text.primary`, `typography.font_mono`, `size_xs`, `radius.sm`.

---

## 17. `Picker` `[P0 — Base de Seletores]`
- **Herança:** `InputControl -> Control -> Widget` *(implementada **antes** de `DropdownList`, `ComboBox`, `ColorPicker` e `DatePicker`)*
- **Estados:** `Normal`, `Hovered`, `Focused`, `FocusVisible`, `Expanded`, `Error`, `Disabled`, `ReadOnly`.
- **Eventos:** `onOpenChanged(bool open)`, `onValueCommitted(const PickerValue&)`.
- **Propriedades:** `presentation` (`Inline | Popover | Dialog | BottomSheet`), `picker_body` (`WidgetPtr`), `preview_slot` (`WidgetPtr`).
- **Tokens:** `color.bg.input`, `surface_elevated`, `color.border.default`, `focus`, `radius.sm`, `md`, `elevation.md`, `z_index.popover`.

---

## 18. `ColorPicker` `[P0]`
- **Herança:** `Picker -> InputControl -> Control -> Widget`
- **Renderização SDF:** Plano 2D SV + barra Hue + barra Alpha sobre xadrez gerados 100% em fragment shader (0 texturas) + Eyedropper + campos `HEX`/`RGB`/`HSL`/`Alpha` + paleta de swatches.
- **Estados:** `Normal`, `Dragging` (SV/Hue/Alpha), `EyedropperActive`, `Error` (HEX inválido), `Disabled`.
- **Eventos:** `onValueChanged(Color color_srgb)`, `onValueCommitted(Color color_srgb)`.
- **Propriedades:** `value` (`Color`), `show_alpha` (`true`), `show_eyedropper` (`true`), `color_format` (`Hex | Rgb | Hsl | Oklch`), `swatches`.
- **Tokens:** `color.bg.surface_elevated`, `input`, `color.border.default`, `focus`, `color.text.primary`, `secondary`, `typography.font_mono`, `size_sm`, `radius.sm`, `md`, `pill`, `spacing.sm`, `elevation.md`.

---

## 19. `DatePicker` `[P0 — Exif]`
- **Herança:** `Picker -> InputControl -> Control -> Widget`
- **Renderização SDF:** Campo formatado via locale (ou **`DateFormatPreset::ExifIso` → `YYYY:MM:DD HH:MM:SS`**) + gatilho para `CalendarPicker` ou `WheelDatePicker`.
- **Estados:** Herda `Textbox` + `Picker` (`Normal`, `Expanded`, `Error`, `Disabled`, `ReadOnly`).
- **Eventos:** `onValueChanged(DateTime value)`, `onValueCommitted(DateTime value)`, `onRangeChanged(DateTime start, DateTime end)`.
- **Propriedades:** `value`, `min_date`, `max_date`, `picker_style` (`Calendar | Wheel`), `include_time` (`false`), `format_preset` (`LocaleDefault | Iso8601 | ExifIso | Custom`), `custom_format`, `range_selection` (`false`).
- **Tokens:** Tokens de `Textbox` + `CalendarPicker` / `WheelDatePicker`.

---

## 20. `CalendarPicker` `[P0]`
- **Herança:** `Picker -> InputControl -> Control -> Widget`
- **Renderização SDF:** Grade mensal interativa `7×6` com cabeçalho `< Mês Ano >`, atalho `Hoje`, cabeçalhos de dias da semana, destaque circular no dia selecionado, dias de meses adjacentes esmaecidos e seleção por clique com atualização automática do mês exibido.
- **API:** `setYearMonthDay(y, m, d, emit_signal = false)`, `setViewMonth(y, m)`, `prevMonth()`, `nextMonth()`, `selectToday(emit_signal = true)`, `daysInMonth(y, m)`, `weekdayOf(y, m, d)`.
- **Estados:** Por dia: `Normal`, `OutsideMonth`, `Hovered`, `Selected`.
- **Eventos:** `onDateSelected(int year, int month, int day)`, `onMonthNavigated(int year, int month)`.
- **Tokens:** `color.bg.surface_elevated`, `surface_hover`, `color.accent.primary`, `accent.on_primary`, `primary_subtle`, `color.border.default`, `focus`, `color.text.primary`, `secondary`, `muted`, `disabled`, `radius.md`, `pill`, `spacing.xs`, `sm`, `typography.size_sm`, `tabular_nums`, `elevation.md`.

---

## 21. `WheelPicker` `[P2]`
- **Herança:** `InputControl -> Control -> Widget`
- **Renderização SDF:** Rolo vertical com atenuação progressiva e snap criticamente amortecido (`motion.spring_gentle`, $\zeta = 1.0$).
- **Estados:** `Normal`, `Scrolling`, `Dragging`, `Snapping`, `FocusVisible`, `Disabled`.
- **Eventos:** `onSelectionChanged(size_t index, std::string_view value)`, `onValueCommitted(size_t index, std::string_view value)`.
- **Propriedades:** `items`, `selected_index`, `visible_rows` (`5`), `row_height` (`34.0f`), `loop` (`false`).
- **Tokens:** `color.bg.surface_elevated`, `surface_selected`, `color.border.default`, `focus`, `color.text.primary`, `muted`, `radius.md`, `sm`, `typography.size_md`, `weight_semibold`, `tabular_nums`, `elevation.md`, `motion.spring_gentle`.

---

## 22. `WheelDatePicker` `[P2]`
- **Herança:** `InputControl -> Control -> Widget` (compõe colunas sincronizadas de `WheelPicker`, ordem definida pelo locale ou override)
- **Estados:** Herda `WheelPicker`.
- **Eventos:** `onValueChanged(DateTime)`, `onValueCommitted(DateTime)`.
- **Propriedades:** `value`, `min_year` (`1900`), `max_year` (`2100`), `include_time` (`false`), `column_order` (`LocaleDefault | DayMonthYear | MonthDayYear | YearMonthDay`).
- **Tokens:** Idênticos a `WheelPicker`.

---

## 23. `TagInput` (e `Chip`) `[P0 — Exif]`
- **Herança:** `InputControl -> Control -> Widget`
- **Renderização SDF:** Campo envolvente com pílulas (`Chip`) removíveis (`×`), entrada inline com `Enter`/vírgula, autocomplete via `Popup` e suporte a *wrap* multi-linha — ideal para keywords IPTC/XMP no **Exif GUI Editor** e tags de instrumentos no **Decent Sampler**.
- **Estados:** Global: `Normal`, `Focused`, `Error`, `Disabled`, `ReadOnly`; por chip: `Normal`, `Hovered`, `Selected`, `Invalid`.
- **Eventos:** `onValueChanged(std::span<const std::string> tags)`, `onValueCommitted(std::span<const std::string> tags)`, `onTagAdded(std::string_view tag)`, `onTagRemoved(std::string_view tag)`.
- **Propriedades:** `tags`, `suggestions`, `allow_duplicates` (`false`), `delimiters` (`{',', ';'}`), `max_tags` (`0`), `placeholder` (i18n).
- **Tokens:** `color.bg.input`, `surface_selected`, `surface_hover`, `color.border.default`, `focus`, `color.accent.primary`, `primary_subtle`, `color.text.primary`, `muted`, `radius.sm`, `pill`, `spacing.xs`, `typography.size_sm`.

---

## 24. `PathPicker` `[P0 — Exif / Sampler]`
- **Herança:** `InputControl -> Control -> Widget` (combina `Textbox` + botão de diálogo nativo SDL3 `SDL_ShowOpenFileDialog` / `OpenFolder` / `SaveFile` + validação visual de existência + `onFileDrop`)
- **Estados:** Herda `Textbox` + `PathMissingWarning` / `DragFileHover`.
- **Eventos:** `onValueChanged(std::string_view path)`, `onValueCommitted(std::string_view path)`.
- **Propriedades:** `mode` (`OpenFile | OpenMultiFile | SaveFile | OpenFolder`), `filters` (`std::vector<FileDialogFilter>`), `value`, `validate_exists` (`true`), `placeholder` (i18n).
- **Tokens:** Tokens de `Textbox` + `Button`.

---

## 25. `RenamePatternEditor` `[P1 — Exif]`
- **Herança:** `InputControl -> Control -> Widget`
- **Renderização SDF:** Editor de padrão de renomeação em lote combinando `Textbox` com barra de **tokens clicáveis** (`{YYYY}`, `{MM}`, `{DD}`, `{Camera}`, `{Lens}`, `{ISO}`, `{OriginalName}`, `{Seq:000}`) e linha inferior de **preview ao vivo** (com aviso imediato de caracteres inválidos no sistema de arquivos ou colisão de nomes).
- **Estados:** `Normal`, `Focused`, `Warning` (colisão prevista), `Error` (caractere proibido `/ \ : * ?`), `Disabled`.
- **Eventos:** `onValueChanged(std::string_view pattern)`, `onValueCommitted(std::string_view pattern)`.
- **Propriedades:** `pattern`, `available_tokens` (`std::vector<PatternTokenSpec>`), `sample_preview_resolver` (`std::function<std::string(std::string_view)>`), `validate_filename_chars` (`true`).
- **Tokens:** `color.bg.input`, `surface_subtle`, `color.accent.primary_subtle`, `color.border.default`, `focus`, `color.status.warning`, `danger`, `color.text.primary`, `secondary`, `typography.font_mono`, `size_sm`, `radius.sm`, `pill`.
