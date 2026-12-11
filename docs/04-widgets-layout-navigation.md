# 04 — Widgets de Layout, Navegação, Dados, Mídia e Editores (30 Widgets)

Catálogo completo de widgets estruturais, navegação, exibição básica, tabelas/árvores, docking e editores visuais para **Exif GUI Editor** e **Decent Sampler Editor**. Todos seguem a convenção de nomenclatura, `ControlState` derivado e `WeakRef<T>` definidos em [03-core-primitives.md](03-core-primitives.md) e os tokens validados WCAG de [02-design-tokens.md](02-design-tokens.md).

---

## A. Primitivos Estruturais, Exibição Básica e Layout

### 1. `Container` `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** `SdfRoundedBox` (ou `SdfNeumorphicBox`), clipping opcional (`scissor` ou SDF clip). `< 0.1%` CPU em repouso.
- **Estados:** `Normal`, `Hovered` (se interativo), `Focused` (`focus_within`), `Disabled`.
- **Eventos:** `onChildAdded(WidgetId)`, `onChildRemoved(WidgetId)`, `onLayoutComputed(RectF)`.
- **Propriedades:** `variant` (`Transparent | Surface | Subtle | Outlined | Elevated | NeumorphicOutset | NeumorphicInset | Glass`, padrão `Surface`), `clip_children` (`bool = false`), `scrollable` (`bool = false` — acopla **`ScrollView` não-virtualizado** para conteúdos de altura livre), `corner_radius` (`radius.md`), `border_visible` (`bool = true`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_elevated`, `surface_hover`, `glass_tint`, `glass_fallback`, `color.border.subtle`, `default`, `strong`, `neu.*`, `radius.md`, `border.width_thin`, `spacing.md`, `elevation.sm`, `effect.blur_quality`, `effect.backdrop_blur_md`, `effect.opacity_disabled`.

---

### 2. `Label` / `RichText` `[P0]`
- **Herança:** `Control -> Widget` (quando `selectable == true`) ou `Widget`
- **Renderização SDF:** Pipeline completo `libgrapheme → SheenBidi → libunibreak → HarfBuzz → FreeType (Grayscale AA)`. Suporta texto plano ou spans estilizados (*negrito, itálico, código monoespaçado, cor por token e links clicáveis embutidos*), truncamento com elipse (`…`) e seleção/cópia opcional.
- **Estados:** `Normal`, `Disabled`, `TextSelected` (quando `selectable == true`).
- **Eventos:** `onLinkClick(std::string_view href)`, `onSelectionChanged(TextRange)`.
- **Propriedades:** `text` (`std::string`), `spans` (`std::vector<RichTextSpan>`), `text_style` (`Body | Caption | Subtitle | Heading | Mono | Code`), `wrap_mode` (`Word | Character | NoWrap`), `max_lines` (`int = 0`, `0` = ilimitado), `overflow` (`Clip | EllipsisEnd | EllipsisMiddle` — útil para caminhos de arquivo!), `align` (`Start | Center | End`), `selectable` (`bool = false`), `tabular_nums` (`bool = false`).
- **Tokens:** `color.text.primary`, `secondary`, `muted`, `disabled`, `link`, `color.accent.primary_subtle`, `typography.*`.

---

### 3. `Divider` `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** Linha `1 dp` com *pixel snapping* rigoroso para nitidez em escalas fracionárias (`125%`/`150%`); suporta rótulo central/lateral opcional.
- **Estados:** `Normal`.
- **Eventos:** Nenhum.
- **Propriedades:** `orientation` (`Horizontal | Vertical`, padrão `Horizontal`), `label` (`std::string = ""`), `label_align` (`Start | Center | End`), `inset_px` (`float = 0.0f`), `dashed` (`bool = false`).
- **Tokens:** `color.border.subtle`, `color.border.default`, `color.text.muted`, `border.width_thin`, `spacing.sm`, `typography.size_xs`.

---

### 4. `Image` `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** `SdfTexturedQuad` com recorte arredondado opcional, carregamento assíncrono via `TaskPool` (exibe `SkeletonScreen` ou placeholder enquanto decodifica) e suporte a assets `@1x/@2x` para HiDPI. *(Para zoom/pan/tiling de fotos 50–100 MP, use `ImageViewport`.)*
- **Estados:** `Loading`, `Loaded`, `Error` (exibe ícone `image-off` fallback).
- **Eventos:** `onLoadComplete(Vec2I size_px)`, `onLoadError(std::string_view reason)`.
- **Propriedades:** `source` (`ImageSource`: path, memória ou `ImageHandle`), `fit` (`Contain | Cover | Fill | ScaleDown`), `corner_radius` (`CornerRadius = radius.none`), `tint` (`std::optional<Color>`), `placeholder_icon` (`std::string = "image"`), `async_decode` (`bool = true`).
- **Tokens:** `color.bg.surface_subtle`, `color.bg.skeleton_base`, `color.text.muted`, `radius.*`.

---

### 5. `Card` `[P0]`
- **Herança:** `Container -> Widget`
- **Renderização SDF:** `SdfRoundedBox` + `SdfShadow` analítica (ou `SdfNeumorphicBox`); mídia superior recortada com cantos arredondados; contorno globalmente controlado por `effect.card_border_style` (`Neutral`, `AccentSubtle` ou `AccentSolid`) — permitindo borda na **Accent Color** de forma uniforme em todo o app.
- **Estados:** `Normal`, `Hovered` (se `clickable`), `Pressed`, `Selected`, `FocusVisible`, `Disabled`.
- **Eventos:** `onClick(const PointerEvent&)`, `onDoubleClick(const PointerEvent&)`, `onSelectionChanged(bool selected)`.
- **Propriedades:** `header` / `media` / `body` / `footer` (`WidgetPtr`), `orientation` (`Vertical | Horizontal`), `clickable` (`bool = false`), `selectable` (`bool = false`), `elevated` (`bool = true`), `border_style_override` (`std::optional<CardBorderStyle>`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `surface_selected`, `color.border.subtle`, `default`, `strong`, `accent`, `accent_subtle`, `focus`, `color.accent.primary`, `color.text.primary`, `secondary`, `effect.card_border_style`, `radius.md`, `spacing.md`, `lg`, `elevation.sm`, `md`, `motion.duration_fast`.

---

### 6. `Accordion` e `CollapsibleSection` `[P0]`
- **Herança:** `Accordion : Control -> Widget` / `CollapsibleSection : Widget` (hospeda um `Container* content()` interno com filhos reais!)
- **Renderização SDF:** Cabeçalhos em `SdfRoundedBox`, subtítulo de resumo à direita, ícone SVG `chevron_right` / `chevron_down` e alternância de visibilidade limpa no layout Yoga.
- **API `CollapsibleSection`:**
  - Construtor: `CollapsibleSection(title, subtitle = {}, expanded = false, ctx = nullptr)`
  - Métodos: `setTitle()`, `setSubtitle()`, `setExpanded(bool, emit_signal = true)`, `expanded()`, `toggle()`, `content()` (`Container*` para adicionar controles filhos diretamente)
  - Eventos: `onExpandedChanged(bool expanded)`
- **Estados:** `Normal`, `Expanded`, `Hovered`, `Pressed`, `FocusVisible`, `Disabled`.
- **Eventos (`Accordion`):** `onSectionToggled(size_t section_index, bool expanded)`.
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `surface_selected`, `color.border.default`, `subtle`, `focus`, `color.text.primary`, `secondary`, `disabled`, `radius.md`, `spacing.sm`, `md`, `sizing.icon_sm`, `typography.size_md`, `weight_semibold`, `motion.duration_normal`, `spring_gentle`.

---

### 7. `Splitter` `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Divisor estreito (`sizing.splitter_thickness`) com `hit_slop` ergonômico e alça tátil central; live-resize a 60 FPS sem lag.
- **Estados:** `Normal`, `Hovered`, `Dragging`, `Collapsed` (painel em `0 px` exibe seta de restauração).
- **Eventos:** `onValueChanged(std::span<const float> ratios)`, `onValueCommitted(std::span<const float> ratios)`, `onOpenChanged(size_t pane_index, bool expanded)`.
- **Propriedades:** `orientation` (`Horizontal | Vertical`), `panes` (`std::vector<SplitterPane>`: `widget`, `initial_ratio`, `min_size_px`, `max_size_px`, `collapsible`), `live_resize` (`bool = true`), `double_click_action` (`None | ResetRatio | ToggleCollapse`).
- **Tokens:** `color.border.subtle`, `strong`, `color.accent.primary`, `sizing.splitter_thickness`, `radius.pill`, `motion.duration_fast`.

---

### 8. `DockManager` `[P1]`
- **Herança:** `Control -> Widget` (orquestra zonas `Splitter` + `TabBar` acopláveis + *tear-off* para `DialogWindow`)
- **Renderização SDF:** Sobrepõe guias translúcidas de encaixe (*drop zone overlays* esquerda/direita/topo/base/centro-aba) durante arrasto de painéis e persiste toda a árvore de layout em JSON (essencial para layouts customizáveis do **Decent Sampler Editor** e **Exif GUI Editor**).
- **Estados:** `Idle`, `DraggingDockPanel`, `HoveringDropZone` (`Left | Right | Top | Bottom | TabMerge | FloatWindow`), `PanelFloating` (destacado em `DialogWindow` própria, podendo ir para 2º monitor).
- **Eventos:** `onLayoutChanged()`, `onPanelFloatChanged(std::string_view panel_id, bool floating)`, `onPanelClosed(std::string_view panel_id)`.
- **Propriedades:** `panels` (`std::vector<DockPanelSpec>`: `id`, `title`, `icon_svg`, `content`, `closable`, `floatable`), `allow_tear_off` (`bool = true`), `allow_tab_merge` (`bool = true`), `layout_json` (`std::string` — serialização/restauração de workspaces).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `color.accent.primary`, `primary_subtle`, `color.border.default`, `strong`, `radius.sm`, `elevation.lg`, `z_index.floating`, `motion.duration_fast`.

---

### 9. `Scrollbar` `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** 2 comandos `SdfRoundedBox` (`radius.pill`), expansão de largura em hover e auto-hide com fade.
- **Estados:** `Hidden`, `Visible`, `Hovered`, `Dragging`, `Disabled`.
- **Eventos:** `onValueChanged(float offset_px, float normalized)`, `onDragStart()`, `onDragEnd()`.
- **Propriedades:** `orientation` (`Vertical | Horizontal`), `viewport_size`, `content_size`, `scroll_offset`, `min_thumb_length` (`28.0f`), `auto_hide` (`bool = true`), `auto_hide_delay_ms` (`1200.0f`), `show_step_arrows` (`bool = false`), `overlay_mode` (`bool = true`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `strong`, `color.accent.primary`, `radius.pill`, `sizing.scrollbar_width`, `scrollbar_hover_width`, `spacing.xxs`, `motion.duration_fast`, `duration_normal`.

---

### 10. `StatusBar` `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** Faixa inferior compacta (`sizing.control_sm`) com divisor superior `1 dp`, slots `start` / `center` / `end` para mensagens transitórias, `ProgressBar` embutida, contagem de seleção, zoom atual (`ImageViewport`), formato de arquivo ou métricas fornecidas pela aplicação.
- **Estados:** `Normal`, `Busy` (exibe progresso inline), `StatusAlert` (`Info | Warning | Danger`).
- **Eventos:** `onSegmentClick(std::string_view segment_id)`.
- **Propriedades:** `left_items` / `center_items` / `right_items` (`std::vector<WidgetPtr>`), `temporary_message` (`std::string`, com auto-limpeza opcional), `height` (`float = sizing.control_sm`).
- **Tokens:** `color.bg.surface`, `color.border.subtle`, `color.text.secondary`, `muted`, `color.status.*`, `sizing.control_sm`, `spacing.xs`, `sm`, `typography.size_xs`, `typography.font_mono`, `typography.tabular_nums`.

---

### 11. `Toolbar` (e `ButtonGroup`) `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Faixa horizontal ou vertical de ações (`Button`, `SplitButton`, `StateSwitchControl`, `DropdownList`, `Divider`), com recolhimento automático de itens excedentes em menu de overflow (`»`) quando a largura encolhe.
- **Estados:** `Normal`, `OverflowActive`, `Disabled`.
- **Eventos:** `onOverflowOpenChanged(bool open)`.
- **Propriedades:** `orientation` (`Horizontal | Vertical`), `items` (`std::vector<WidgetPtr>`), `density` (`Compact | Normal | Spacious`), `overflow_menu` (`bool = true`), `button_group_connected` (`bool = false` — funde bordas internas de botões adjacentes).
- **Tokens:** `color.bg.surface`, `color.border.subtle`, `default`, `spacing.xs`, `sm`, `sizing.control_sm`, `control_md`, `radius.sm`.

---

## B. Navegação

### 12. `TabBar` (Tabs) `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Abas transparentes sem caixa de fundo no estado padrão (**`Underline`** / **`Topline`**), marcadas **exclusivamente pela linha de acento de `2 dp`** (`color.accent.primary`) deslizante via `motion.spring_snappy` ($\zeta = 1.0$) + scroll horizontal automático em overflow.
- **Estados:** Por aba: `Normal`, `Hovered`, `Selected`, `Pressed`, `Dragging` (reordenação), `Disabled`, `FocusVisible`.
- **Eventos:** `onSelectionChanged(size_t new_index, size_t old_index)`, `onTabCloseRequested(size_t index, bool& allow)`, `onTabReordered(size_t from, size_t to)`, `onAddTabClick()`.
- **Propriedades:** `tabs` (`std::vector<TabItem>`), `active_index`, `variant` (`Underline` [padrão — somente linha inferior de `2 dp`, fundo transparente], `Topline` [somente linha superior de `2 dp`, fundo transparente], `Enclosed`, `Pills`, `VerticalRail`), `placement` (`Top | Bottom | Left | Right`), `scrollable` (`bool = true`), `reorderable` (`bool = false`), `show_add_button` (`bool = false`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `surface_selected`, `color.border.default`, `subtle`, `focus`, `color.accent.primary`, `color.text.primary`, `secondary`, `disabled`, `radius.sm`, `md`, `spacing.sm`, `md`, `sizing.control_md`, `icon_sm`, `typography.size_md`, `weight_medium`, `motion.spring_snappy`.

---

### 13. `MenuBar` `[P0]`
- **Herança:** `MenuBase -> Control -> Widget`
- **Renderização SDF:** Barra de menus embutida na `TitleBar` padrão ([10-window-management.md](10-window-management.md)) ou independente; hover entre itens de topo troca o `DropdownMenu` aberto sem clique adicional.
- **Estados:** `Normal`, `Hovered`, `Expanded` (`MenuOpen`), `AltMnemonicActive`, `Disabled`.
- **Eventos:** `onItemTriggered(const MenuItemId&)`, `onOpenChanged(std::optional<size_t> active_menu)`.
- **Propriedades:** `orientation` (`Horizontal | Vertical`), `menus` (`std::vector<MenuGroup>`), `use_native_macos_menubar` (`bool = true` — usa bridge `NSMenu` em `guik_platform_extras`, ver [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#31-recursos-nativos-complementares-além-do-sdl3)), `trailing_widgets` (`std::vector<WidgetPtr>`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `surface_selected`, `color.border.subtle`, `color.text.primary`, `disabled`, `radius.xs`, `spacing.xs`, `sm`, `sizing.control_sm`, `typography.size_sm`, `weight_medium`, `z_index.sticky`.

---

### 14. `NavigationBar` `[P1]`
- **Herança:** `MenuBase -> Control -> Widget`
- **Renderização SDF:** Barra horizontal fixa de navegação com ícones SVG, rótulos e indicador de rota ativa.
- **Estados:** Por item: `Normal`, `Hovered`, `Selected`, `Pressed`, `FocusVisible`, `Disabled`.
- **Eventos:** `onSelectionChanged(std::string_view route_id)`.
- **Propriedades:** `items` (`std::vector<NavItem>`), `active_id`, `icon_placement` (`Leading | Top | IconOnly`), `leading_slot` / `trailing_slot` (`WidgetPtr`), `sticky` (`bool = true`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `color.accent.primary`, `primary_subtle`, `color.border.subtle`, `color.text.primary`, `secondary`, `radius.sm`, `spacing.sm`, `md`, `sizing.control_lg`, `icon_md`, `typography.size_md`, `weight_medium`, `z_index.sticky`, `motion.duration_fast`.

---

### 15. `NavigationMenu` `[P0]`
- **Herança:** `MenuBase -> Control -> Widget`
- **Renderização SDF:** Sidebar/rail vertical colapsável com indicador lateral de acento, grupos aninhados e busca integrada opcional.
- **Estados:** `Expanded` / `CollapsedRail`, por item: `Normal`, `Hovered`, `Selected`, `FocusVisible`, `Disabled`.
- **Eventos:** `onSelectionChanged(std::string_view item_id)`, `onOpenChanged(bool expanded)`.
- **Propriedades:** `items` (`std::vector<NavTreeItem>`), `active_id`, `collapsible` (`bool = true`), `collapsed` (`bool = false`), `expanded_width` (`240.0f`), `collapsed_width` (`56.0f`), `header` / `footer` (`WidgetPtr`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `color.accent.primary`, `primary_subtle`, `color.border.subtle`, `color.text.primary`, `secondary`, `muted`, `radius.sm`, `spacing.xs`, `sm`, `md`, `sizing.icon_md`, `typography.size_sm`, `md`, `motion.duration_normal`, `spring_gentle`.

---

### 16. `DrawerMenu` `[P2]`
- **Herança:** `SideSheet -> Overlay -> OverlayBase -> Widget` (hospeda `NavigationMenu`)
- **Renderização SDF:** Folha lateral deslizante criticamente amortecida (`motion.spring_gentle`, $\zeta = 1.0$, zero overshoot na borda).
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`.
- **Eventos:** `onOpenChanged(bool open)`, `onSelectionChanged(std::string_view item_id)`.
- **Propriedades:** `side` (`Left | Right`), `width` (`280.0f`), `close_on_select` (`bool = true`), `title`, `items`.
- **Tokens:** `color.bg.surface_elevated`, `backdrop`, `glass_tint`, `glass_fallback`, `color.border.subtle`, `color.text.primary`, `elevation.lg`, `effect.blur_quality`, `backdrop_blur_md`, `z_index.drawer`, `motion.duration_slow`, `spring_gentle`.

---

### 17. `Ribbon` `[P2]`
- **Herança:** `Control -> Widget` (compõe `TabBar` + grupos horizontais de `Toolbar`)
- **Renderização SDF:** Barra de comandos agrupados por abas temáticas; compactação responsiva automática em janelas estreitas.
- **Estados:** `Expanded`, `Minimized`, `Compact`, estados individuais por ferramenta.
- **Eventos:** `onSelectionChanged(std::string_view tab_id)`, `onItemTriggered(std::string_view command_id)`, `onOpenChanged(bool expanded)`.
- **Propriedades:** `tabs` (`std::vector<RibbonTab>`), `minimized` (`bool = false`), `quick_access_items`, `contextual_tabs`.
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `surface_selected`, `color.border.default`, `subtle`, `color.accent.primary`, `color.text.primary`, `secondary`, `muted`, `radius.sm`, `spacing.xs`, `sm`, `md`, `sizing.icon_md`, `lg`, `typography.size_xs`, `sm`, `elevation.md`, `motion.duration_normal`.

---

### 18. `Breadcrumbs` `[P0]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Caminho hierárquico com separadores SVG e colapso automático intermediário (`…` → `DropdownMenu`) quando faltar largura.
- **Estados:** `Normal`, `Hovered`, `Selected` (nível atual), `OverflowCollapsed`, `FocusVisible`.
- **Eventos:** `onItemTriggered(size_t index, std::string_view id)`.
- **Propriedades:** `items` (`std::vector<BreadcrumbItem>`), `separator_svg` (`"chevron-right"`), `max_visible_items` (`0` = automático), `current_clickable` (`bool = false`).
- **Tokens:** `color.text.primary`, `secondary`, `muted`, `color.bg.surface_hover`, `color.border.focus`, `radius.xs`, `spacing.xs`, `sizing.icon_xs`, `typography.size_sm`, `weight_semibold`.

---

### 19. `Link` (Hyperlink) `[P1]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Texto via `FontManager` + sublinhado `1 dp` com *pixel snapping* e ícone externo opcional.
- **Estados:** `Normal`, `Hovered`, `Pressed`, `Visited`, `FocusVisible`, `Disabled`.
- **Eventos:** `onClick(std::string_view href)`.
- **Propriedades:** `text`, `href`, `underline_mode` (`Always | OnHover | Never`), `open_external_url` (`bool = false`), `trailing_icon`, `track_visited` (`bool = false`).
- **Tokens:** `color.text.link`, `link_hover`, `link_visited`, `disabled`, `color.border.focus`, `typography.size_md`, `sizing.icon_xs`, `spacing.xxs`, `motion.duration_fast`.

---

### 20. `AnchorLink` (In-Page / Jump Link) `[P2]`
- **Herança:** `Link -> Control -> Widget` (e agrupador `AnchorNav`)
- **Renderização SDF:** Navegação intra-página com barra lateral de *scroll-spy* acoplada por **`WeakRef<ScrollView>`**.
- **Estados:** `Normal`, `Hovered`, `Pressed`, `Selected` (seção visível), `FocusVisible`.
- **Eventos:** `onClick(std::string_view target_name)`, `onSelectionChanged(std::string_view active_target_name)`.
- **Propriedades:** `target_widget_name` (`std::string`), `scroll_container` (`WeakRef<ScrollView>`), `smooth_scroll` (`bool = true`), `scroll_offset_top` (`12.0f`), `enable_scroll_spy` (`bool = true`).
- **Tokens:** `color.text.link`, `link_hover`, `secondary`, `color.accent.primary`, `color.border.subtle`, `spacing.xs`, `sm`, `border.width_thick`, `typography.size_sm`, `motion.duration_normal`.

---

### 21. `BackToTopButton` `[P2]`
- **Herança:** `FloatingButton -> Button -> Control -> Widget`
- **Renderização SDF:** Botão flutuante monitorando `WeakRef<ScrollView>` com aparição animada acima do limiar.
- **Estados:** `Hidden`, `Visible`, `Hovered`, `Pressed`, `FocusVisible`.
- **Eventos:** `onClick()`.
- **Propriedades:** `scroll_container` (`WeakRef<ScrollView>`), `visibility_threshold` (`240.0f`), `label` (i18n), `icon_svg` (`"arrow-up"`), `smooth_duration_ms` (`280.0f`).
- **Tokens:** `color.accent.primary`, `primary_hover`, `primary_active`, `accent.on_primary`, `radius.pill`, `elevation.fab`, `z_index.floating`, `spacing.lg`, `motion.duration_normal`.

---

### 22. `Carousel` `[P2]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Faixa deslizante horizontal com setas, indicadores em pontos e transição via `motion.spring_gentle`.
- **Estados:** `Normal`, `Transitioning`, `Dragging`, `AutoPlayPaused`, `FocusVisible`.
- **Eventos:** `onSelectionChanged(size_t new_index, size_t old_index)`, `onClick(size_t index)`.
- **Propriedades:** `slides` (`std::vector<WidgetPtr>`), `active_index`, `style` (`SingleSlide | MultiVisible | StackedDeck`), `loop` (`bool = true`), `show_arrows`, `show_dots`, `auto_play_ms` (`0` = off), `pause_on_hover` (`bool = true`).
- **Tokens:** `color.bg.surface`, `surface_elevated`, `color.border.default`, `color.accent.primary`, `color.text.primary`, `muted`, `radius.md`, `pill`, `elevation.sm`, `md`, `spacing.sm`, `sizing.icon_md`, `motion.duration_slow`, `spring_gentle`.

---

## C. Dados Estruturados, Árvores, Mídia e Editores Especializados

### 23. `DataTable` / `PropertyGrid` `[P0]`
- **Herança:** `VirtualScrollView -> ScrollView -> Widget`
- **Renderização SDF:** Virtualização `O(visíveis)` suportando **tanto altura fixa (`O(1)`) quanto altura variável por linha (`O(log N)` via Fenwick tree)** para notas EXIF longas; cabeçalho fixo (`sticky`), redimensionamento/reordenação de colunas, filtragem e ordenação em `TaskPool`.
- **Semântica Estável de `RowId`:** toda seleção, expansão e edição inline referencia o **`RowId` lógico estável (`uint64_t`)** fornecido pelo `ITableDataSource` — jamais o índice visual transitório (que muda ao ordenar ou filtrar!).
- **Estados:** Por linha: `Normal`, `Hovered`, `Selected`, `Expanded` (seção `PropertyGrid`); por célula: `CellEditing`, `Error`; global: `Sorting`, `ResizingColumn`, `Empty`, `Loading`.
- **Eventos:** `onSelectionChanged(std::span<const RowId> selected_ids)`, `onValueCommitted(RowId row_id, ColumnId col_id, const CellValue& new_val)`, `onSortChanged(ColumnId col_id, SortDirection)`, `onRowActivated(RowId row_id)`, `onRowContextMenu(RowId row_id, Vec2F pos)`.
- **Propriedades:** `mode` (`DataTable | PropertyGrid`), `columns` (`std::vector<TableColumn>`), `data_source` (`std::shared_ptr<ITableDataSource>`), `selection_mode` (`None | Single | Extended`), `striped_rows` (`bool = true`), `variable_row_height` (`bool = false`), `default_row_height` (`28.0f`), `filter_query`, `mono_value_column` (`bool = false`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `surface_selected`, `color.border.subtle`, `default`, `focus`, `color.accent.primary`, `color.text.primary`, `secondary`, `muted`, `typography.font_ui`, `font_mono`, `size_sm`, `tabular_nums`, `spacing.xs`, `sm`, `radius.sm`, `z_index.sticky`.

---

### 24. `TreeView` / `TreeTable` `[P0]`
- **Herança:** `VirtualScrollView -> ScrollView -> Widget`
- **Renderização SDF:** Lista hierárquica virtualizada com guias verticais de indentação (`1 dp` pixel-snapped), setas expansoras animadas, ícones de nó e suporte a múltiplas colunas no modo `TreeTable` (ideal para árvore de grupos/samples `.dspreset` no *Decent Sampler* e árvore de pastas/grupos IFD no *Exif Editor*).
- **Estados:** Por nó (`NodeId`): `Collapsed`, `Expanded`, `Hovered`, `Selected`, `Renaming`, `DragTargetInside` / `DragTargetBetween`, `Disabled`.
- **Eventos:** `onSelectionChanged(std::span<const NodeId>)`, `onOpenChanged(NodeId node, bool expanded)`, `onNodeActivated(NodeId node)`, `onNodeRenamed(NodeId node, std::string_view new_name)`, `onNodesReordered(std::span<const NodeId>, NodeId new_parent, size_t index)`.
- **Propriedades:** `data_source` (`std::shared_ptr<ITreeDataSource>`), `columns` (opcional → ativa `TreeTable`), `selection_mode` (`Single | Extended`), `indent_px` (`16.0f`), `show_indent_guides` (`bool = true`), `allow_drag_reorder` (`bool = false`), `allow_inline_rename` (`bool = false`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `surface_selected`, `color.border.subtle`, `focus`, `color.text.primary`, `secondary`, `muted`, `sizing.icon_sm`, `spacing.xs`, `radius.xs`, `typography.size_sm`, `motion.duration_fast`.

---

### 25. `ThumbnailGrid` `[P0 — Exif]`
- **Herança:** `VirtualScrollView -> ScrollView -> Widget`
- **Renderização SDF:** Grade virtualizada **2D** (`O(visíveis)` no render e `O(1)` no hit-test), colunas responsivas pela largura da viewport, atualização individual de textura GPU via `setItemTexture(id, tex, pixel_size)` com preservação de proporção (*aspect-fit*), badges superior-direito (ex.: status/GPS com cores customizadas) e superior-esquerdo (`left_badge_text`, ex.: `"XMP"`), indicador de vídeo (`show_play_indicator`), ponto GPS (`show_geo_dot`), até 3 linhas de texto (`filename`, `secondary_text`, `tertiary_text`) e tooltip SDF em `onRenderOverlay`.
- **Estados:** Por célula: `PlaceholderLoading` (`placeholder_ext`), `Loaded`, `Hovered`, `Selected`, `Focused`.
- **Eventos:** `onSelectionChanged(uint64_t id)`, `onVisibleRangeChanged(size_t first, size_t last)` (dispara priorização de decodificação assíncrona no `TaskPool` do aplicativo).
- **Propriedades:** `setItems(std::vector<ThumbnailItem>)`, `setCellSize(w, h)` / `setTileSize(sz)`, `setSelectedId(id, emit_signal)`, `setItemTexture(id, tex, size)`.
- **Tokens:** `color.bg.canvas`, `surface`, `surface_selected`, `color.border.default`, `focus`, `color.accent.primary`, `color.text.primary`, `muted`, `radius.sm`, `spacing.sm`, `typography.size_xs`.

---

### 25b. `Filmstrip` `[P0 — Exif / Media]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Faixa horizontal virtualizada (`O(visíveis)`) que compartilha exatamente a mesma struct `ThumbnailItem` da `ThumbnailGrid` — ideal para barras de seleção na base de áreas de trabalho de **Mapa** e **Marca d'água / Prévia**. Suporta rolagem horizontal pela roda do mouse (vertical ou horizontal), barra de rolagem horizontal arrastável, atualização assíncrona de textura GPU via `setItemTexture(id, tex, pixel_size)` com preservação de proporção, indicador GPS (`show_geo_dot`), badge superior-direito e `scrollToId(id)`.
- **Estados:** Por item: `PlaceholderLoading`, `Loaded`, `Hovered`, `Selected`.
- **Eventos:** `onSelectionChanged(uint64_t id)`, `onVisibleRangeChanged(size_t first, size_t last)`.
- **Propriedades:** `setItems(std::vector<ThumbnailItem>)`, `setItemSize(w, h)`, `setSelectedId(id, emit_signal)`, `selectedId()`, `selectedIndex()`, `scrollToId(id)`, `setItemTexture(id, tex, size)`.
- **Tokens:** `color.bg.surface_subtle`, `surface`, `surface_hover`, `surface_selected`, `color.border.subtle`, `strong`, `color.accent.primary`, `color.status.info`, `color.text.primary`, `secondary`, `muted`, `radius.xs`.

---

### 26. `ImageViewport` `[P0 — Exif]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF & Arquitetura de Alta Resolução (50–100 MP):**
  - **Tiling GPU + Pirâmide de Mipmaps:** imagens grandes são fatiadas em tiles (`512×512` ou `1024×1024`) com níveis de mipmap gerados no `TaskPool` — jamais excede o limite de textura da GPU (`8192 px`) e elimina completamente *aliasing* em zoom out!
  - **Zero GPU Readback em `onPixelHover`:** lê cor e coordenadas diretamente do buffer/tile em CPU (ou cache leve) sem travar o pipeline gráfico.
  - **Gerenciamento de Cor (ICC / Display P3 / AdobeRGB / sRGB):** aceita um `IColorProfileTransform` / LUT 3D GPU fornecido pela aplicação (ex.: via LittleCMS `MIT`), garantindo fidelidade fotográfica em editores EXIF.
  - **1:1 Pixels Físicos:** suporta alternar entre escala lógica e mapeamento exato 1:1 no framebuffer HiDPI.
- **Estados:** `Idle`, `Panning`, `Zooming`, `ComparingSplit`, `Cropping`, `Loading`, `Error`.
- **Eventos:** `onZoomChanged(float zoom_factor)` (`0.05x` a **`32.0x`**), `onPixelHover(Vec2I pixel_coord, Color pixel_srgb, Color pixel_icc)`, `onCropRegionChanged(RectI image_rect)`.
- **Propriedades:** `image_source` (`std::shared_ptr<ITiledImageSource>`), `color_transform` (`std::shared_ptr<IColorProfileTransform>`), `fit_mode` (`FitContain | PhysicalPixels100 | LogicalPixels100 | FitWidth | Free`), `zoom` / `min_zoom` (`0.05f`) / `max_zoom` (**`32.0f`**), `show_checkerboard` (`bool = true`), `show_pixel_grid` (`bool = true`, ativo em `zoom >= 8.0f`), `show_histogram_overlay` (`bool = false`), `orientation_exif` (`uint8_t = 1` — rotação/espelhamento na UV da GPU).
- **Tokens:** `color.bg.canvas`, `surface_subtle`, `glass_tint`, `glass_fallback`, `color.border.subtle`, `default`, `color.accent.primary`, `color.text.primary`, `typography.font_mono`, `size_xs`, `radius.sm`, `spacing.sm`, `effect.blur_quality`, `backdrop_blur_sm`.

---

### 27. `MapView` `[P1 — Exif]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Mapa deslizante 2D (*slippy map* Web Mercator EPSG:3857 com tiles `256×256` via GPU `DrawList::addImage`) para visualizar/editar coordenadas GPS EXIF: arrasto suave (*pan*), zoom ancorado no cursor pela roda do mouse (`2.0..19.0`), clique sem arrasto para posicionar pino (`onMapClicked`), marcadores clusterizados (`GeoMarker` com contagem e cor pendente/salvo), `drop_pin` destacável, tooltip de hover, `fitToMarkers()` e grade vetorial de fallback enquanto tiles carregam.
- **Provedor de Tiles & Licenciamento:** o `guik` **não embute URLs nem chaves proprietárias**; o app injeta um `IMapTileProvider` (`getTileTexture(z, x, y)` + `requestTile(z, x, y)`) e configura `setAttributionText(...)` (ex.: `© OpenStreetMap contributors`).
- **Helpers de Projeção:** `latLonToWorldPx(lat, lon, zoom)`, `worldPxToLatLon(wx, wy, zoom)`, `latLonToScreen(lat, lon)`, `screenToLatLon(screen)`.
- **Estados:** `Idle`, `Panning`, `Zooming`, `HoveringMarker`, `OfflineFallback`.
- **Eventos:** `onMapClicked(double lat, double lon)`, `onViewportChanged(double lat, double lon, double zoom)`.
- **Propriedades:** `setTileProvider(...)`, `setAttributionText(...)`, `setCenter(lat, lon, zoom)`, `setZoom(zoom)`, `setMarkers(std::vector<GeoMarker>)`, `setPins(std::vector<GeoPin>)`, `setDropPin(std::optional<GeoPin>)`, `fitToMarkers()`.
- **Tokens:** `color.bg.surface_subtle`, `color.accent.primary`, `accent.on_primary`, `color.bg.surface_elevated`, `color.text.primary`, `muted`, `radius.pill`, `elevation.sm`, `typography.size_xs`.

---

### 28. `TaskQueuePanel` `[P0 — Exif]`
- **Herança:** `Control -> Widget` (vinculado diretamente ao `TaskPool` em [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md#1-modelo-de-threading-e-tarefas-mainthreadexecutor--taskpool))
- **Renderização SDF:** Lista compacta de tarefas em lote (gravação EXIF em 500 fotos, conversão/exportação de samples) com `ProgressBar` por item, barra global, status (`Queued | Running | Completed | Cancelled | Failed`) e botões de cancelar/limpar concluídas.
- **Estados:** `Empty`, `Running`, `HasErrors`, `CompletedAll`.
- **Eventos:** `onTaskCancelRequested(TaskId)`, `onTaskRetryRequested(TaskId)`, `onClearCompleted()`.
- **Propriedades:** `show_completed` (`bool = true`), `max_visible_tasks` (`size_t = 6`), `sync_os_taskbar_progress` (`bool = true`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `color.border.subtle`, `color.accent.primary`, `color.status.*`, `color.text.primary`, `secondary`, `muted`, `radius.md`, `spacing.sm`, `typography.size_sm`, `typography.tabular_nums`.

---

### 29. `CodeEditor` `[P0 — Decent Sampler]`
- **Herança:** `VirtualScrollView -> ScrollView -> Widget` (construído sobre `TextDocument` em [11-text-input-focus-shortcuts-a11y.md](11-text-input-focus-shortcuts-a11y.md))
- **Renderização SDF:** Editor de código ultraleve voltado para arquivos XML `.dspreset`, JSON de temas e scripts: virtualização por linha (`O(linhas visíveis)`), calha de números de linha (`tabular_nums`), realce de sintaxe plugável (`ISyntaxHighlighter`, com **XML/JSON embutidos**), dobramento de blocos (*code folding*), sublinhado ondulado SDF de diagnósticos/erros de schema, busca e substituição inline (`Ctrl+F`/`Ctrl+H`) e seleção de múltiplas linhas.
- **Estados:** `Normal`, `Focused`, `ReadOnly`, `Dirty`, `FindBarOpen`, `HasDiagnostics`.
- **Eventos:** `onValueChanged(std::string_view text)`, `onValueCommitted()`, `onCursorChanged(LineCol pos)`, `onDiagnosticHover(const CodeDiagnostic&)`.
- **Propriedades:** `text`, `highlighter` (`std::shared_ptr<ISyntaxHighlighter>`), `diagnostics` (`std::vector<CodeDiagnostic>`), `show_line_numbers` (`bool = true`), `code_folding` (`bool = true`), `tab_size` (`int = 2`), `insert_spaces` (`bool = true`), `word_wrap` (`bool = false`), `highlight_current_line` (`bool = true`), `read_only` (`bool = false`).
- **Tokens:** `color.bg.input`, `surface_subtle`, `color.border.default`, `subtle`, `focus`, `color.accent.primary_subtle`, `color.status.danger`, `warning`, `color.text.primary`, `muted`, `color.audio.curve_band_palette` (sintaxe), `typography.font_mono`, `size_sm`, `tabular_nums`, `radius.sm`.

---

### 30. `DesignerCanvas` `[P0 — Decent Sampler]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Canvas WYSIWYG para desenhar interfaces de instrumentos `.dspreset` (posicionar knobs, sliders, imagens, botões sobre uma pele de instrumento): réguas X/Y opcionais, grade configurável, seleção única/múltipla (*marquee*), **8 alças de redimensionamento** (*resize handles*), **guias inteligentes de alinhamento e espaçamento (*smart snap guides*)** desenhadas em SDF em tempo real, z-order e integração direta com `UndoStack`.
- **Estados:** `Idle`, `HoveringNode`, `MovingSelection`, `ResizingNode`, `BoxSelecting`, `SnappingGuidesActive`, `Panning`.
- **Eventos:** `onSelectionChanged(std::span<const DesignNodeId>)`, `onNodesTransformed(std::span<const NodeTransform>)`, `onTransformCommitted(std::span<const NodeTransform>)`, `onDropAsset(std::string_view asset_type, Vec2F canvas_pos)`.
- **Propriedades:** `artboard_size` (`Vec2F`, ex.: `812×375`), `nodes` (`std::vector<DesignNode>`), `snap_to_grid` / `grid_size` (`bool = true` / `8.0f`), `smart_guides` (`bool = true`), `show_rulers` (`bool = true`), `zoom` (`0.25f..8.0f`), `lock_aspect_with_shift` (`bool = true`).
- **Tokens:** `color.bg.canvas`, `surface`, `color.border.default`, `subtle`, `color.accent.primary`, `primary_subtle`, `accent.secondary` (smart guides), `color.text.muted`, `typography.font_mono`, `size_xs`, `elevation.md`.
