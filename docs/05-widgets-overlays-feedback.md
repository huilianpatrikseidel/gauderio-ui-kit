# 05 — Widgets de Overlays, Menus Flutuantes e Feedback (21 Widgets)

Todos os overlays são empilhados pelo `OverlayManager` global usando `z_layer` (mapeado para `z_index.*`), `WeakRef<Widget>` para âncoras (zero ponteiros crus), *Dual Kawase Backdrop Blur* com `blur_snapshot_mode = CaptureOnOpen` em modais (0 ms/frame sobre UIs de áudio ativas), *focus trap* e *auto-flip* nas bordas da janela.

---

## 1. `Overlay` `[P0]`
- **Herança:** `OverlayBase -> Widget`
- **Renderização SDF:** Scrim modal opcional (`color.bg.backdrop`), Dual Kawase Blur (`CaptureOnOpen` padrão em modais) e `SdfRoundedBox` + `SdfShadow`.
- **Estados:** `Closed`, `Opening`, `Expanded` (Open), `Closing`.
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`.
- **Propriedades:** `open`, `modal` (`true`), `backdrop_dim` (`true`), `backdrop_blur` (`false`), `blur_snapshot_mode` (`CaptureOnOpen`), `close_on_backdrop` (`true`), `close_on_escape` (`true`), `z_layer` (`ZLayer::Dialog`), `alignment` (`Center | Top | Bottom | Left | Right | Anchored | CustomPosition`), `content` (`WidgetPtr`).
- **Tokens:** `color.bg.backdrop`, `surface_elevated`, `glass_tint`, `glass_fallback`, `color.border.default`, `radius.md`, `elevation.lg`, `effect.blur_quality`, `backdrop_blur_md`, `opacity_backdrop`, `z_index.dialog`, `motion.duration_normal`, `ease_decelerate`, `ease_accelerate`.

---

## 2. `Dialog` `[P0]`
- **Herança:** `Overlay -> OverlayBase -> Widget`
- **Renderização SDF & Animação:** Cartão centralizado com abertura suave em fade (`155 ms`, `EaseOutCubic`) e fechamento animado em fade + deslize sutil (`125 ms`, `EaseInOutCubic`, liberando `hitTestSelf` imediatamente no início do fechamento para nunca bloquear cliques), retornando a `Sleeping` (`0%` CPU) ao concluir.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`, `Loading`, `ShakeReject`.
- **Eventos:** `onConfirmed(bool ok)`, `onBeforeClose(bool& allow)`, `onOpenChanged(bool open)`.
- **Propriedades:** `title`, `body_text`, `bodyHost()` (`Widget*` com layout Flexbox Yoga automático sem sobreposição), `dialog_size`, `confirm_label` / `cancel_label`, `animProgress()`, `close_on_backdrop` (`true`), `close_on_escape` (`true`).
- **Tokens:** `color.bg.surface_elevated`, `scrim`, `color.border.accent_subtle`, `color.accent.primary`, `accent.on_primary`, `color.text.primary`, `secondary`, `radius.lg`, `elevation.lg`, `effect.backdrop_blur_md`, `motion.duration_fast`.

---

## 2b. `AboutDialog` `[P0 — Modal "Sobre" em Abas com Licenças e Terceiros]`
- **Herança:** `Overlay -> OverlayBase -> Widget` (instanciado e conectado automaticamente pelo `guik::AppWindowShell` ao clicar no título da marca na `TitleBar`, cujo texto passa suavemente da cor de acento (`accent.text_on_surface`) em repouso para `text.primary` no hover sem retângulo de fundo)
- **Renderização SDF, Abas & Shader GPU:** Diferencia-se da `SplashWindow` combinando uma **faixa hero superior compacta** (`92 dp` sem subtítulo / `114 dp` com subtítulo) com o shader procedural animado (`drawSplashBackdrop`, `30 FPS`), versão em texto tipográfico limpo (sem pílula), seguida por uma **barra de abas compartilhada (`slot_strip`: `About · Third-Party · Licenses`)**, área de conteúdo rolável (badges de licença dimensionados dinamicamente pela largura real do texto com quebra de linha automática se necessário) e rodapé elevado com o botão `Close`. O `AboutDialog` injeta automaticamente os créditos das bibliotecas internas do `GUIK` (`Gauderio UI Kit` v1.0.0 — `GNU LGPL v3`, Copyright `Huilian Patrik Seidel`, além de `SDL3`, `Yoga Layout`, `FreeType`, `HarfBuzz`, `nlohmann/json` e fontes `Jost` & `Space Mono`) e os combina com os extras específicos do aplicativo (`desc_.third_party`, `app_license_body`, `third_party_notices`).
- **Animação & Energia:** Abertura suave (`185 ms`, `EaseOutCubic`), fechamento suave (`145 ms`, `EaseInOutCubic`) cancelando imediatamente a animação decorativa do shader para retornar o loop híbrido a **`Sleeping` (`0%` CPU)**.
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(bool& allow)`.
- **Propriedades (`AboutDialogDesc`):** `app_name`, `subtitle`, `version_text`, `engine_tag`, `copyright_text`, `license_text`, `app_summary`, `app_license_body`, `third_party`, `third_party_notices`, `tab_about_label`, `tab_third_party_label`, `tab_licenses_label`, `close_label`, `backdrop_pattern`, `backdrop_motion_speed`.
- **Tokens:** `color.accent.primary`, `text_on_surface`, `color.bg.surface`, `surface_subtle`, `surface_elevated`, `color.bg.scrim`, `color.border.subtle`, `border.accent_subtle`, `color.text.primary`, `secondary`, `muted`, `radius.card`, `radius.sm`, `elevation.lg`, `typography.font_ui`, `font_mono`.

---

## 3. `Lightbox` `[P1]`
- **Herança:** `Overlay -> OverlayBase -> Widget`
- **Renderização SDF:** Moldura multimídia centralizada não-fullscreen com `effect.backdrop_blur_lg` (`CaptureOnOpen`), barra inferior translúcida de controles e integração direta com `ImageViewport`.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`, `ControlsVisible` / `ControlsAutoHidden`, `Playing` / `Paused`.
- **Eventos:** `onNavigateItem(int delta)`, `onValueChanged(bool playing)`, `onSeek(double normalized_pos)`, `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`.
- **Propriedades:** `media_widget` (`WidgetPtr`), `caption`, `gallery_count` / `gallery_index`, `max_viewport_fraction` (`0.85f`), `show_media_controls` (`true`).
- **Tokens:** `color.bg.backdrop`, `surface_elevated`, `glass_tint`, `glass_fallback`, `color.border.default`, `color.accent.primary`, `color.text.primary`, `radius.md`, `elevation.lg`, `effect.blur_quality`, `backdrop_blur_lg`, `z_index.dialog`, `motion.duration_slow`.

---

## 4. `Popup` (Popover) `[P0]`
- **Herança:** `OverlayBase -> Widget`
- **Renderização SDF:** Painel flutuante ancorado via `WeakRef<Widget>` com seta triangular SDF opcional e *auto-flip* nas bordas da janela.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`.
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`.
- **Propriedades:** `anchor` (`WeakRef<Widget>`), `placement` (`BottomStart`), `offset_px` (`6.0f`), `show_arrow` (`true`), `show_close_button` (`false`), `auto_flip` (`true`), `z_layer` (`ZLayer::Popover`), `content` (`WidgetPtr`).
- **Tokens:** `color.bg.surface_elevated`, `glass_tint`, `glass_fallback`, `color.border.default`, `color.text.primary`, `radius.md`, `spacing.md`, `elevation.md`, `effect.blur_quality`, `backdrop_blur_md`, `z_index.popover`, `motion.duration_fast`.

---

## 5. `PopupTip` `[P1]`
- **Herança:** `Popup -> OverlayBase -> Widget` (acoplado a gatilho `?` / `i`)
- **Renderização SDF:** Botão circular compacto que abre `Popup` explicativo ao clique/toque ou teclado (independente de hover).
- **Estados:** `Normal`, `Hovered`, `Expanded` (aberto), `FocusVisible`.
- **Eventos:** `onOpenChanged(bool open)`.
- **Propriedades:** `trigger_icon` (`Question | Info | CustomSvg`), `title`, `body_text`, `max_width` (`260.0f`), `placement` (`RightCenter`).
- **Tokens:** `color.bg.surface_elevated`, `color.border.default`, `color.accent.primary`, `color.text.primary`, `secondary`, `muted`, `radius.sm`, `spacing.sm`, `sizing.icon_sm`, `typography.size_sm`, `elevation.md`, `z_index.popover`, `motion.duration_fast`.

---

## 6. `Tooltip` `[P0]`
- **Herança:** `OverlayBase -> Widget`
- **Renderização SDF:** Balão não-focável de alto contraste (`color.bg.tooltip` + `color.text.inverse`, contraste `> 11:1`), com *warm-up* para tooltips vizinhos e atalho formatado via `ShortcutManager`.
- **Estados:** `Closed`, `DelayPending`, `Expanded` (visível).
- **Eventos:** `onOpenChanged(bool visible)`.
- **Propriedades:** `text`, `shortcut_hint`, `show_delay_ms` (`450.0f`), `hide_delay_ms` (`80.0f`), `placement` (`TopCenter`), `follow_cursor` (`false`), `z_layer` (`ZLayer::Tooltip`).
- **Tokens:** `color.bg.tooltip`, `color.text.inverse`, `muted`, `radius.xs`, `spacing.xs`, `sm`, `typography.size_sm`, `font_mono`, `elevation.sm`, `z_index.tooltip`, `motion.duration_fast`.

---

## 7. `ExpandableMenu` `[P0 — Base de Menus]`
- **Herança:** `MenuBase -> OverlayBase -> Widget`
- **Renderização SDF & Animação:** Popover ancorado em coordenadas lógicas (`openAt(anchor_pos, min_width, cross_switch)`) com **animação bidirecional de abertura (`145 ms`, `EaseOutCubic`, `95 ms` em troca lateral `cross_switch`) e fechamento (`120 ms`, `EaseInOutCubic`)** — desenrolando a altura com recorte limpo (`pushClip`), deslize vertical sutil (`-4 dp → 0 dp`) e fade de sombra/opacidade. Implementado **antes** de `DropdownMenu`, `ContextualMenu` e `Submenu`.
- **Troca Automática por Hover na Barra de Título:** Emite `onOutsideMove(Vec2F pos)` ao mover o ponteiro fora do cartão do menu enquanto aberto, permitindo que o `guik::AppWindowShell` alterne automaticamente entre menus adjacentes da `TitleBar` (`File ↔ Edit ↔ View`) sem cliques extras.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`, por item: `Hovered`, `Checked`, `Disabled`.
- **Eventos:** `onOpenChanged(bool open)`, `onItemTriggered(std::string_view item_id)`, `onOutsideClick(Vec2F pos)`, `onOutsideMove(Vec2F pos)`.
- **Propriedades:** `items`, `anchor_pos`, `min_width` (`224.0f`), `animProgress()`.
- **Tokens:** `color.bg.surface_elevated`, `surface_hover`, `color.accent.primary`, `color.border.default`, `subtle`, `color.text.primary`, `muted`, `disabled`, `radius.md`, `radius.xs`, `elevation.md`, `motion.duration_fast`.

---

## 8. `DropdownMenu` (Pulldown / Linear Menu) `[P0]`
- **Herança:** `ExpandableMenu -> MenuBase -> Control -> Widget`
- **Renderização SDF:** Lista vertical ancorada sob o *handle* com ícones alinhados, atalhos formatados à direita, separadores e suporte a scroll virtual se `max_height` for excedido.
- **Estados:** `Closed`, `Expanded`, por item: `Hovered`, `Focused`, `Checked`, `Disabled`.
- **Eventos:** `onItemTriggered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `items`, `min_width` (`180.0f`), `max_width` (`320.0f`), `match_handle_width` (`false`), `placement` (`BottomStart`).
- **Tokens:** `color.bg.surface_elevated`, `surface_hover`, `surface_selected`, `glass_tint`, `glass_fallback`, `color.border.default`, `subtle`, `color.text.primary`, `muted`, `disabled`, `color.status.danger`, `radius.md`, `spacing.xs`, `sm`, `sizing.icon_sm`, `elevation.md`, `effect.backdrop_blur_sm`, `z_index.dropdown`, `motion.duration_fast`.

---

## 9. `ContextualMenu` `[P0]`
- **Herança:** `DropdownMenu -> ExpandableMenu -> MenuBase`
- **Renderização SDF:** Menu linear aberto na coordenada `(x, y)` do clique direito ou `Shift+F10` com *auto-flip* nos 4 quadrantes.
- **Estados:** Herda `DropdownMenu`.
- **Eventos:** `onBeforeOpen(Vec2F pos, std::vector<MenuItem>& items)`, `onItemTriggered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `items`, `cursor_offset` (`{2.f, 2.f}`).
- **Tokens:** Idênticos a `DropdownMenu`.

---

## 10. `Submenu` `[P0]`
- **Herança:** `DropdownMenu -> ExpandableMenu -> MenuBase`
- **Renderização SDF:** Cascata lateral com **triângulo de mira segura (*safe-aim triangle*)** para atravessar diagonalmente sem fechar o submenu.
- **Estados:** `Closed`, `HoverDelay`, `Expanded`.
- **Eventos:** `onOpenChanged(bool open)`, `onItemTriggered(const MenuItemId&)`.
- **Propriedades:** `open_delay_ms` (`150.0f`), `close_delay_ms` (`250.0f`), `overlap_px` (`-4.0f`), `enable_safe_triangle` (`true`).
- **Tokens:** Idênticos a `DropdownMenu` (`z_index` incrementado em `+1` por nível).

---

## 11. `Megamenu` (Rectangular / Square Menu) `[P2]`
- **Herança:** `ExpandableMenu -> MenuBase -> Control -> Widget`
- **Renderização SDF:** Painel multi-coluna retangular sob o gatilho com navegação 2D de teclado.
- **Estados:** Herda `ExpandableMenu`.
- **Eventos:** `onItemTriggered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `columns` (`4`), `sections`, `column_min_width` (`160.0f`), `featured_slot` (`WidgetPtr`).
- **Tokens:** `color.bg.surface_elevated`, `surface_hover`, `surface_selected`, `color.border.default`, `subtle`, `color.text.primary`, `secondary`, `muted`, `radius.lg`, `spacing.md`, `lg`, `elevation.lg`, `effect.backdrop_blur_md`, `z_index.dropdown`, `motion.duration_normal`.

---

## 12. `PieMenu` (Radial Menu) `[P2]`
- **Herança:** `ExpandableMenu -> MenuBase -> Control -> Widget`
- **Renderização SDF:** Opções equidistantes em circunferência (`SdfArc` ou satélites circulares), expansão via `motion.spring_expressive` (opt-in) e seleção gestual *flick-and-release*.
- **Estados:** `Closed`, `Opening`, `Expanded`, `SectorHovered`.
- **Eventos:** `onSelectionChanged(std::optional<size_t> hovered_sector)`, `onItemTriggered(const MenuItemId&)`, `onOpenChanged(bool open)`.
- **Propriedades:** `items` (3–8), `inner_deadzone_radius` (`24.0f`), `outer_radius` (`88.0f`), `start_angle_deg` (`-90.0f`), `visual_style` (`FloatingSatellites | SegmentedRing`), `release_to_select` (`true`).
- **Tokens:** `color.bg.surface_elevated`, `surface_hover`, `color.accent.primary`, `accent.on_primary`, `color.text.primary`, `color.border.default`, `radius.pill`, `sizing.icon_md`, `elevation.md`, `z_index.popover`, `motion.spring_expressive`.

---

## 13. `SideSheet` (Drawer / Flyout) `[P1]`
- **Herança:** `Overlay -> OverlayBase -> Widget`
- **Renderização SDF:** Folha lateral deslizante animada com **`motion.spring_gentle` ($\zeta = 1.0$, ZERO overshoot na borda da janela!)**; suporta modo modal ou painel inspetor não-modal redimensionável.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`, `Dragging` (redimensionamento da borda).
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`, `onValueChanged(float width_dp)`.
- **Propriedades:** `side` (`Left | Right`), `width` (`320.0f`), `min_width` (`220.0f`), `max_width` (`640.0f`), `modal` (`true`), `push_content` (`false`), `resizable` (`false`), `title`, `content`, `footer`.
- **Tokens:** `color.bg.surface_elevated`, `backdrop`, `glass_tint`, `glass_fallback`, `color.border.subtle`, `color.text.primary`, `spacing.md`, `lg`, `elevation.lg`, `effect.blur_quality`, `backdrop_blur_md`, `z_index.drawer`, `motion.duration_slow`, `spring_gentle`.

---

## 14. `BottomSheet` `[P2]`
- **Herança:** `Overlay -> OverlayBase -> Widget`
- **Renderização SDF:** Folha ancorada à base com alça arrastável e *snap points*, animada com **`motion.spring_gentle` ($\zeta = 1.0$, ZERO overshoot na borda inferior!)**.
- **Estados:** `Closed`, `Opening`, `Expanded`, `Closing`, `Dragging`.
- **Eventos:** `onOpenChanged(bool open)`, `onBeforeClose(CloseReason, bool& allow)`, `onSelectionChanged(size_t snap_index)`.
- **Propriedades:** `snap_heights`, `draggable_dismiss` (`true`), `show_drag_handle` (`true`), `modal` (`true`).
- **Tokens:** `color.bg.surface_elevated`, `backdrop`, `glass_tint`, `glass_fallback`, `color.border.default`, `radius.xl`, `pill`, `spacing.md`, `lg`, `elevation.lg`, `effect.backdrop_blur_md`, `z_index.drawer`, `motion.duration_slow`, `spring_gentle`.

---

## 15. `Snackbar` (Toast) `[P0]`
- **Herança:** `OverlayBase -> Widget` (gerenciado por `SnackbarQueue` com *live region* no AccessKit)
- **Renderização SDF:** Notificação não-modal transitória com pausa automática do temporizador em hover e botão de ação (ex.: `"Desfazer"` ligado ao `UndoStack`).
- **Estados:** `Opening`, `Expanded` (visível), `TimerPaused` (hover), `Closing`.
- **Eventos:** `onActionClick()`, `onOpenChanged(bool visible)`, `onDismissed(SnackbarDismissReason)`.
- **Propriedades:** `message`, `action_label`, `severity` (`Default | Info | Success | Warning | Danger`), `duration_ms` (`4000.0f`, `0` = persistente), `position` (`BottomCenter | BottomRight | BottomLeft | TopRight`), `max_visible_stack` (`3`), `show_close_button` (`false`).
- **Tokens:** `color.bg.snackbar`, `color.text.inverse`, `color.accent.primary`, `color.status.*`, `radius.md`, `spacing.sm`, `md`, `typography.size_sm`, `elevation.md`, `z_index.snackbar`, `motion.duration_normal`, `spring_snappy`.

---

## 16. `Badge` `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** Pílula ou ponto (`SdfRoundedBox`, `radius.pill`) usando obrigatoriamente o par `on_*` correspondente ao `tone` (contraste `>= 5.0:1`).
- **Estados:** `Hidden`, `Visible`, `Pulsing` (teto de 30 FPS).
- **Eventos:** Nenhum.
- **Propriedades:** `count`, `max_count` (`99`), `text`, `dot_only` (`false`), `show_zero` (`false`), `tone` (`Primary | Neutral | Info | Success | Warning | Danger`), `anchor_corner` (`TopRight`).
- **Tokens:** `color.accent.primary`, `accent.on_primary`, `color.status.*`, `color.bg.surface`, `radius.pill`, `typography.size_xs`, `weight_bold`, `tabular_nums`, `spacing.xxs`, `border.width_thick`.

---

## 17. `Icon` (SVG / Lottie via ThorVG) `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** `SdfTexturedQuad` via `SvgAssetCache` rasterizado em `ceil(size * effective_scale)`. Modo `MonochromeMask` aplica cor no shader sem re-rasterizar na troca de tema.
- **Estados:** `Normal`, `Disabled`, `Animated` (Lottie/rotação — teto de 30 FPS quando decorativo).
- **Eventos:** Nenhum (usar `Button` variante `IconOnly` para cliques).
- **Propriedades:** `name`, `svg_source`, `size` (`sizing.icon_md`), `color_mode` (`MonochromeMask | FullColor`), `tint`, `rotation_deg`, `flip_h` / `flip_v` (espelhamento automático em RTL quando `mirror_in_rtl == true`).
- **Tokens:** `color.text.primary`, `secondary`, `disabled`, `color.accent.primary`, `sizing.icon_*`, `effect.opacity_disabled`.

---

## 18. `ProgressIndicator` (Base + Variante Circular Ring) `[P0 — Base de Progresso]`
- **Herança:** `Widget` *(classe base de progresso — **não** delega para filhos; implementa a máquina de estados, o modelo de valor `[0..1]` e a renderização padrão em anel circular `SdfArc`)*
- **Renderização SDF:** 2 comandos `SdfArc` (trilho + arco preenchido) + percentual centralizado em `tabular_nums`; animação indeterminada com **teto de 30 FPS**.
- **Estados:** `Determinate`, `Indeterminate`, `Paused`, `Completed`, `Error`.
- **Eventos:** `onValueChanged(float progress)`, `onCompleted()`.
- **Propriedades:** `progress` (`0.0f..1.0f`), `indeterminate` (`false`), `diameter` (`48.0f`), `stroke_width` (`4.0f`), `show_percentage` (`true`), `status_label`.
- **Tokens:** `color.bg.surface_subtle`, `color.accent.primary`, `color.status.success`, `warning`, `danger`, `color.text.primary`, `secondary`, `typography.font_mono`, `size_xs`, `tabular_nums`, `motion.duration_fast`.

---

## 19. `ProgressBar` `[P0]`
- **Herança:** `ProgressIndicator -> Widget` *(especialização linear horizontal)*
- **Renderização SDF:** 2 comandos `SdfRoundedBox` (`radius.pill`); modo indeterminado ou listrado com **teto de 30 FPS**.
- **Estados / Eventos:** Herda `ProgressIndicator` (`Determinate`, `Indeterminate`, `Paused`, `Completed`, `Error`; `onValueChanged`, `onCompleted`).
- **Propriedades:** Herda `ProgressIndicator` + `thickness` (`6.0f`), `label_placement` (`None | Right | Top | Inside`), `striped_animated` (`false`).
- **Tokens:** `color.bg.surface_subtle`, `color.accent.primary`, `accent.on_primary`, `color.status.*`, `color.text.primary`, `secondary`, `radius.pill`, `spacing.sm`, `typography.font_mono`, `size_sm`, `tabular_nums`, `motion.duration_fast`.

---

## 20. `Spinner` (Wait Animation / Activity Indicator) `[P0]`
- **Herança:** `Widget`
- **Renderização SDF:** 100% procedural na GPU (`RingArc`, `RadialTicks`, `PulsingDots`), com **teto de 30 FPS** para economia de energia e pausa automática quando `!visible || !spinning`.
- **Estados:** `Spinning`, `Stopped`.
- **Eventos:** Nenhum.
- **Propriedades:** `variant` (`RingArc | RadialTicks | PulsingDots`), `size` (`24.0f`), `stroke_width` (`3.0f`), `speed_rpm` (`60.0f`), `label`.
- **Tokens:** `color.accent.primary`, `color.bg.surface_subtle`, `color.text.secondary`, `typography.size_sm`, `spacing.xs`.

---

## 21. `SkeletonScreen` `[P1]`
- **Herança:** `Widget`
- **Renderização SDF:** Blocos wireframe em 1 batch `SdfRoundedBox` com onda de brilho diagonal no fragment shader (**teto de 30 FPS**).
- **Estados:** `Loading`, `Loaded`.
- **Eventos:** Nenhum.
- **Propriedades:** `active` (`true`), `shape` (`Rectangle | Circle | TextBlock | CustomLayout`), `line_count` (`3`), `animate_shimmer` (`true`), `shimmer_period_ms` (`1400.0f`).
- **Tokens:** `color.bg.skeleton_base`, `skeleton_shimmer`, `radius.sm`, `md`, `pill`, `spacing.xs`, `sm`, `motion.duration_normal`.
