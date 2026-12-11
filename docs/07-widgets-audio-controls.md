# 07 — Widgets de Interface Musical: Controles, Canal, Zonas e Transporte (10 Widgets)

Módulo `guik_widgets_music` (Parte 1) — **100% exclusivo para interface (UI)**. Nenhum widget deste arquivo gera áudio, processa MIDI internamente ou acessa drivers de som; todos apenas renderizam o estado visual, capturam interações precisas do usuário e comunicam valores/eventos à aplicação via `Signal` ou via contratos opcionais *lock-free* de `guik_realtime_sync` ([12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md)).

> **Nota sobre Knobs Neumórficos:** para evitar duplicação de responsabilidade, o antigo `NeumorphicKnob` foi **unificado no widget `Knob`** ([06-widgets-inputs-controls.md](06-widgets-inputs-controls.md#15-knob-virtual-knob-unificado--padrão--neumórfico-p0--áudio--controle-rotativo)) com `style = KnobStyle::Neumorphic`, incluindo relevo SDF analítico, anel LED/arco, arrasto fino, duplo clique para reset, unipolar/bipolar, arco de modulação visual e binding `ParamSyncStore`.

---

## 1. `VirtualKeyboard` (Teclado Virtual Neumórfico) `[P0 — Sampler]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** 2 draw calls instanciados (`SdfNeumorphicBox`) para teclas brancas e pretas; afundamento suave via `motion.spring_snappy` ($\zeta = 1.0$) transicionando extrusão → sombra interna (`neu.inset_depth`).
- **Segurança de Atalhos & Layouts de Teclado:** o mapeamento QWERTY usa **Scancodes físicos (`SDL_Scancode`)** (funcionando igualmente em ABNT2, US, AZERTY e QWERTZ) no escopo `Scope::ActiveWorkspace` — desativa automaticamente quando um `Textbox` ou `CodeEditor` está focado e não colide com atalhos de transporte.
- **Estados (por tecla):** `KeyIdle`, `KeyHovered`, `KeyPressed`, `KeyScaleHighlighted`, `KeyRangeMapped`, `KeyDisabled`.
- **Eventos:** `onNoteOn(uint8_t midi_note, float velocity, NoteSource)`, `onNoteOff(uint8_t midi_note, NoteSource)`, `onAftertouch(uint8_t midi_note, float value)`, `onOctaveRangeChanged(uint8_t low, uint8_t high)`.
- **Propriedades:** `lowest_note` (`36`), `highest_note` (`84`), `orientation` (`Horizontal | Vertical`), `enable_glissando` (`true`), `velocity_from_click_y` (`true`), `fixed_velocity` (`0.85f`), `computer_keyboard_map` (`true` — via scancodes), `show_note_labels` (`None | CNotesOnly | AllNotes`), `show_velocity_indicator` (`true`), `highlighted_notes` / `root_notes` (`std::bitset<128>`), `neumorphic_enabled` (`true`), `command_sink` (`std::shared_ptr<UiCommandSink>`).
- **Tokens:** `color.audio.key_white`, `key_white_pressed`, `key_black`, `key_black_pressed`, `key_scale_highlight`, `color.accent.primary`, `color.border.subtle`, `color.text.muted`, `neu.*`, `radius.xs`, `typography.font_mono`, `size_xs`, `motion.spring_snappy`.

---

## 2. `ChannelFader` (Fader de Canal) `[P0 — Interface Musical]`
- **Herança:** `RangeControl -> InputControl -> Control -> Widget`
- **Renderização SDF:** Trilho plano limpo (`4 dp`) com preenchimento ativo na cor do canal/acento + ticks logarítmicos em dB com marcação destacada `0 dB` + alça plana sóbria (`28×16 dp`, `radius.sm`, borda `1 dp`, linha central de precisão `2 dp`, zero gradiente 3D) com *detent* magnético sutil em `0 dB`.
- **Estados:** Herda `RangeControl` (`Normal`, `Hovered`, `Dragging`, `FineAdjusting`, `FocusVisible`, `Disabled`) + `AtUnityGain`, `MutedChannel`.
- **Eventos:** `onValueChanged(double db_value, double normalized)`, `onValueCommitted(double db_value)`, `onDragStart`, `onDragEnd`, `onResetToDefault`.
- **Propriedades:** `min_db` (`-72.0`), `max_db` (`+12.0`), `default_db` (`0.0`), `unity_snap_threshold_px` (`4.0f`), `scale_ticks_db`, `tick_placement` (`Left | Right | BothSides | None`), `show_track_fill` (`true`), `show_db_readout` (`true`), `cap_height` (`16.0f`), `cap_width` (`28.0f`), `bound_param` (`std::optional<ParamSyncBinding>`).
- **Tokens:** `color.audio.fader_track`, `fader_cap`, `fader_unity_mark`, `color.border.subtle`, `focus`, `color.text.primary`, `muted`, `neu.*`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.xs`, `elevation.sm`.

---

## 3. `PanControl` (Controle de Panorama & Largura Estéreo) `[P0 — Interface Musical]`
- **Herança:** `RangeControl -> InputControl -> Control -> Widget`
- **Renderização SDF:** Controle visual bipolar com 3 apresentações: **Balance (`-100L .. C .. 100R`)**, **Dual Stereo Pan** (duas alças independentes L e R) e **Stereo Width** (`0%` a `200%`), exibindo leitura tabular explícita (`"C"`, `"32L"`, `"18R"`). *(A lei de ganho L/R real é aplicada pela aplicação consumidora.)*
- **Estados:** Herda `RangeControl` (`Normal`, `Hovered`, `Dragging`, `FineAdjusting`, `FocusVisible`, `Disabled`) + `Centered`.
- **Eventos:** `onValueChanged(double pan_or_left, double right_or_width)`, `onValueCommitted(...)`, `onDragStart`, `onDragEnd`, `onResetToDefault`.
- **Propriedades:** `mode` (`Balance | DualStereoPan | StereoWidth`), `presentation` (`HorizontalBar | CompactArc`), `center_snap_threshold_px` (`3.0f`), `bound_param` (`std::optional<ParamSyncBinding>`).
- **Tokens:** `color.bg.surface_subtle`, `color.accent.primary`, `accent.secondary`, `color.border.default`, `focus`, `color.text.primary`, `muted`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.pill`.

---

## 4. `DrumPadGrid` (Matriz de Pads / Sample Grid) `[P1 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Grade `N×M` em 1 batch instanciado `SdfNeumorphicBox` com brilho proporcional à *velocity* informada, barra de progresso visual e indicadores textuais/ícones de estado (não depende apenas de cor).
- **Estados (por Pad):** `Inactive`, `Hovered`, `Playing`, `Recording`, `Queued`, `Selected`, `Empty`, `Disabled`.
- **Eventos:** `onPadTrigger(size_t pad_index, float velocity)`, `onPadRelease(size_t pad_index)`, `onSelectionChanged(size_t pad_index)`, `onPadFileDrop(size_t pad_index, std::string_view file_path)`, `onPadSwap(size_t from, size_t to)`.
- **Propriedades:** `rows` (`4`), `columns` (`4`), `pads`, `velocity_mode` (`Fixed | VerticalPosition | CenterDistance`), `show_velocity_flash` (`true`), `gap_px` (`spacing.sm`).
- **Tokens:** `color.audio.pad_inactive`, `pad_playing`, `pad_recording`, `pad_queued`, `curve_band_palette`, `color.border.default`, `focus`, `color.text.primary`, `muted`, `neu.*`, `radius.md`, `spacing.sm`, `typography.size_sm`, `font_mono`, `motion.spring_snappy`.

---

## 5. `XYPad` (Controlador XY) `[P1 — Interface Musical]`
- **Herança:** `Control -> Widget` (agrega 2 `RangeControl`)
- **Renderização SDF:** Grade 2D + rastro visual com decaimento suave (`SdfCapsuleSegment`) + cursor luminoso + retorno automático configurável via `motion.spring_expressive` (elástico) ou `motion.spring_gentle` (sem overshoot).
- **Estados:** `Normal`, `Hovered`, `Dragging`, `FineAdjusting`, `SpringingBack`, `AxisLocked` (`Ctrl`=X / `Alt`=Y), `Disabled`.
- **Eventos:** `onValueChanged(double x_val, double y_val, Vec2F normalized)`, `onValueCommitted(double x_val, double y_val)`, `onDragStart`, `onDragEnd`.
- **Propriedades:** `x_axis` / `y_axis` (`AxisConfig`), `value` (`Vec2D`), `spring_back` (`false`), `spring_style` (`Gentle | Expressive`), `rest_position` (`{0.5f, 0.5f}`), `show_trail` (`true`), `trail_duration_ms` (`450.0f`), `grid_divisions` (`4`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `focus`, `color.accent.primary`, `primary_subtle`, `color.audio.grid_beat`, `curve_primary`, `color.text.secondary`, `neu.inset_depth`, `radius.md`, `pill`, `typography.font_mono`, `size_xs`, `motion.spring_gentle`, `spring_expressive`.

---

## 6. `ChannelStateControls` (Mute / Solo / Record Arm) `[P0 — Interface Musical]`
- **Herança:** `Control -> Widget` (compõe 3 `StateSwitchControl` padronizados)
- **Renderização SDF & Acessibilidade:** usa pares validados WCAG (`mute_active / on_mute >= 6.0:1`, `solo_active / on_solo >= 9.7:1`, `rec_arm_active / on_rec_arm >= 5.0:1`) **mais redundância não-cromática** (letras explícitas `M`/`S`/`R`, ícone de cadeado em `SoloSafe` e **hachura diagonal SDF em `MuteImplicit`**).
- **Estados:** `Normal`, `MuteActive`, `MuteImplicit`, `SoloActive`, `SoloSafe`, `RecArmActive`, `Disabled`.
- **Eventos:** `onMuteChanged(bool muted)`, `onSoloChanged(bool soloed, bool exclusive)`, `onRecArmChanged(bool armed)`.
- **Propriedades:** `muted`, `implicitly_muted`, `soloed`, `solo_safe`, `rec_armed`, `is_recording`, `show_rec_arm` (`true`), `orientation` (`Horizontal | Vertical`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.mute_active`, `on_mute`, `mute_implicit`, `solo_active`, `on_solo`, `rec_arm_active`, `on_rec_arm`, `color.text.muted`, `radius.xs`, `spacing.xxs`, `typography.font_mono`, `size_xs`, `weight_bold`.

---

## 7. `MixerStrip` (Faixa de Mixer Composta) `[P1 — Interface Musical]`
- **Herança:** `Container -> Widget` (compõe Cabeçalho/Cor + Slots de Inserts/Sends + `PanControl` + `ChannelFader` + `LevelMeter` + `ChannelStateControls`)
- **Renderização SDF:** Canal vertical com `LayerCachePolicy::Auto` nas partes estáticas para que apenas o `LevelMeter` repinte a 60 FPS quando houver novos dados.
- **Estados:** `Normal`, `Selected`, `Muted`, `Soloed`, `RecArmed`, `Clipped`, `Compact` / `Expanded`.
- **Eventos:** Propaga sinais dos subcontroles + `onSelectionChanged(ChannelId)` + `onInsertSlotClick(size_t slot_idx)`.
- **Propriedades:** `channel_id`, `channel_name`, `strip_color`, `meter_sources` (`std::vector<std::shared_ptr<const AtomicMeterData>>`), `show_inserts` (`true`), `show_sends` (`false`), `compact_mode` (`false`).
- **Tokens:** Tokens de `Container`, `PanControl`, `ChannelFader`, `LevelMeter`, `ChannelStateControls` + `color.audio.curve_band_palette`.

---

## 8. `KeyZoneEditor` (Editor Matricial Tecla MIDI × Velocity + Round-Robin) `[P0 — Sampler]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget` (acopla `VirtualKeyboard` na base + régua vertical de Velocity `1..127` à esquerda)
- **Renderização SDF:** Retângulos interativos mapeando intervalo de notas (`loNote..hiNote`) no eixo X e faixa de *velocity* (`loVel..hiVel`) no eixo Y, marcador da nota raiz (`rootNote`), alças nos 4 lados, zonas de *crossfade* hachuradas e filtro de grupos de **Round-Robin**. Emite caminhos de arquivos soltos para a aplicação associar.
- **Estados:** `Idle`, `HoveringZone`, `SelectedZones`, `MovingZones`, `ResizingZoneEdge`, `DraggingRootNote`, `AuditioningNote` (realce visual de nota/velocity informada externamente).
- **Eventos:** `onSelectionChanged(std::span<const ZoneId>)`, `onValueChanged(std::span<const SampleZone>)`, `onValueCommitted(std::span<const SampleZone>)`, `onSamplesDropped(std::span<const std::string> paths, uint8_t target_note, uint8_t target_vel)`.
- **Propriedades:** `zones` (`std::vector<SampleZone>`), `active_rr_filter`, `show_root_markers` (`true`), `show_crossfades` (`true`), `snap_to_semitone` (`true`), `live_note_source` (`std::shared_ptr<const AtomicNoteActivity>`).
- **Tokens:** `color.bg.canvas`, `surface_subtle`, `color.border.default`, `focus`, `color.audio.grid_bar`, `grid_beat`, `curve_band_palette`, `midi_note_selected`, `key_scale_highlight`, `color.text.primary`, `muted`, `radius.xs`, `typography.font_mono`, `size_xs`.

---

## 9. `TransportDisplay` (LCD / Transport Display) `[P0 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Painel rebaixado de alto contraste (`color.audio.lcd_bg` + `lcd_fg`) com `typography.font_mono` + `tabular_nums` (zero trepidação numérica). Exibe dados prontos vindos de `std::shared_ptr<const TransportSnapshot>` (tempo, compassos, BPM, fórmula de compasso, taxa e carga opcional reportada pelo app).
- **Estados:** `Stopped` (`< 0.1%` CPU), `Playing`, `Recording`, `FieldHovered`, `FieldDragging`, `FieldEditingText`, `LoadWarning` (`app_load_pct >= 85%`).
- **Eventos:** `onBpmChanged(double bpm)`, `onTimeSignatureChanged(uint8_t num, uint8_t den)`, `onTimeDisplayModeChanged(TimeDisplayMode)`, `onSeekCommitted(int64_t ppq_or_sample)`.
- **Propriedades:** `transport_source` (`std::shared_ptr<const TransportSnapshot>`), `tempo_map` (`std::shared_ptr<const TempoMap>`), `time_mode` (`BarsBeats | AbsoluteTime | Samples | Dual`), `show_bpm`, `show_time_sig`, `show_load_meter`, `show_sample_rate_label`, `min_bpm` (`20.0`), `max_bpm` (`300.0`).
- **Tokens:** `color.audio.lcd_bg`, `lcd_fg`, `lcd_dim`, `lcd_border`, `meter_warning`, `meter_clip`, `color.border.focus`, `typography.font_mono`, `size_xs`, `size_md`, `size_2xl`, `tabular_nums`, `radius.sm`, `spacing.sm`, `md`, `neu.inset_depth`.

---

## 10. `TransportControls` (Barra de Transporte) `[P0 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Grupo sóbrio de botões vetoriais SVG **planos e sem sombra** (`Flat` / `Outlined`, `1 dp` de borda, sem sombras projetadas ou neumorfismo inflado), com feedback de estado ativo limpo em cor de acento (`Play`, `Record`, `Loop`, `Metronome`) e atalhos no `ShortcutManager` (escopo `Scope::ActiveWorkspace`, jamais interferindo quando `Textbox`/`CodeEditor` estiver focado).
- **Estados:** `Stopped`, `Playing`, `Paused`, `Recording`, `LoopEnabled`, `MetronomeEnabled`, estados individuais por botão.
- **Eventos:** `onPlay()`, `onPause()`, `onStop()`, `onRecordChanged(bool recording)`, `onRewind(bool held)`, `onFastForward(bool held)`, `onLoopChanged(bool enabled)`, `onMetronomeChanged(bool enabled)`.
- **Propriedades:** `visible_buttons` (`TransportButtonFlags`), `combine_play_pause` (`false`), `button_style` (`Flat | Outlined`, padrão `Flat` sem sombra), `bind_default_shortcuts` (`true`), `command_sink` (`std::shared_ptr<UiCommandSink>`).
- **Tokens:** `color.bg.surface`, `surface_hover`, `color.border.default`, `focus`, `color.audio.transport_play`, `transport_record`, `transport_loop`, `transport_metro`, `color.text.primary`, `accent.on_primary`, `radius.sm`, `sizing.control_md`, `icon_md`, `spacing.xs`.
