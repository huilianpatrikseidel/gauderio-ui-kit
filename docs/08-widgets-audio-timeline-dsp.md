# 08 — Widgets de Interface Musical: Timeline, Sequenciamento, Curvas e Medição Visual (14 Widgets)

Módulo `guik_widgets_music` (Parte 2) — **100% exclusivo para apresentação e interação de interface (UI)**. Nenhum widget deste documento executa DSP, filtragem de áudio, cálculo de FFT, cálculo de True-Peak/LUFS ou decodificação de arquivos de som. Todos consomem **dados prontos para exibição** fornecidos pela aplicação consumidora (via propriedades diretas ou contratos *lock-free* de `guik_realtime_sync` em [12-threading-audio-bridge-and-platform.md](12-threading-audio-bridge-and-platform.md)) e devolvem eventos de edição/interação do usuário.

---

## 1. `TimelinePlayhead` (Ponteiro de Timeline) `[P0 — Timeline]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Linha vertical (`1.5 dp`, pixel-snapped) + alça superior desenhada sobre a camada estática em cache. Consome `TransportSnapshot` com interpolação visual por timestamp (`steady_time_ns`), mantendo deslocamento suave a 60 FPS mesmo quando a aplicação atualiza a posição em intervalos maiores.
- **Estados:** `Idle`, `Playing`, `Recording`, `Hovered`, `Dragging` (Scrubbing), `Snapped`.
- **Eventos:** `onDragStart(int64_t ppq_or_sample)`, `onValueChanged(int64_t ppq_or_sample, bool snapped)`, `onValueCommitted(int64_t ppq_or_sample)`, `onDragEnd(int64_t ppq_or_sample)`.
- **Propriedades:** `transport_source` (`std::shared_ptr<const TransportSnapshot>`), `tempo_map` (`std::shared_ptr<const TempoMap>`), `position_ppq` (`int64_t = 0`), `snap_to_grid` (`true`), `follow_mode` (`None | PageScroll | ContinuousCenter`), `show_time_tooltip` (`true`).
- **Tokens:** `color.audio.playhead`, `color.bg.tooltip`, `color.text.inverse`, `typography.font_mono`, `size_xs`, `tabular_nums`, `z_index.floating`.

---

## 2. `TimelineRuler` (Régua de Tempo, `TempoMap` e Região de Loop) `[P0 — Timeline]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Ticks adaptativos derivados do modelo puramente matemático **`TempoMap` / `MeterMap`** (ticks inteiros `int64_t` PPQ), marcadores de seção e faixa de loop (`Loop Brace`) com alças arrastáveis.
- **Estados:** `Normal`, `LoopEnabled` / `LoopDisabled`, `DraggingLoopStart` / `DraggingLoopEnd` / `DraggingLoopBody`, `DraggingMarker`, `ZoomDragging`.
- **Eventos:** `onLoopRangeChanged(int64_t start_ppq, int64_t end_ppq)`, `onLoopChanged(bool enabled)`, `onSeekClick(int64_t position_ppq)`, `onMarkerMoved(std::string_view id, int64_t pos_ppq)`.
- **Propriedades:** `scale_mode` (`MusicalBarsBeats | AbsoluteTime | Samples`), `tempo_map` (`std::shared_ptr<const TempoMap>`), `ppq_resolution` (`int32_t = 960`), `loop_enabled`, `loop_start_ppq`, `loop_end_ppq`, `markers`, `enable_vertical_zoom_drag` (`true`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `color.border.subtle`, `color.audio.grid_bar`, `grid_beat`, `grid_sub`, `loop_brace`, `color.accent.secondary`, `color.text.primary`, `secondary`, `muted`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.xs`.

---

## 3. `WaveformDisplay` (Visualizador de Forma de Onda) `[P0 — Sampler]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Consome `std::shared_ptr<const WaveformPeakData>` (pirâmide visual de picos min/max/RMS construída a partir de amostras já decodificadas pela aplicação; o `guik` **não decodifica WAV/FLAC/OGG**) em 1 draw call GPU.
- **Interações Visuais para Editores de Samples:**
  - **Snap a Zero-Crossing (opcional):** se a aplicação fornecer o array de amostras ou um callback `nearest_zero_crossing(int64_t sample)`, as alças de *trim*, *loop* e *slices* encaixam visualmente no cruzamento de zero mais próximo;
  - **Crossfade de Loop:** sobreposição visual hachurada e curva dupla interativa (`loop_crossfade_samples`);
  - **Marcadores de Slices:** linhas verticais interativas (adicionar, arrastar, deletar e emitir evento de preview para a aplicação).
- **Estados:** `Empty`, `Loading`, `Idle`, `SelectingRange`, `DraggingTrimStart` / `TrimEnd`, `DraggingLoopStart` / `LoopEnd` / `LoopCrossfade`, `DraggingFadeIn` / `FadeOut`, `DraggingSlice`, `Zooming` / `Panning`.
- **Eventos:** `onSelectionChanged(SampleRange)`, `onTrimChanged(int64_t start, int64_t end)`, `onLoopChanged(SampleLoopSpec)`, `onFadeChanged(FadeConfig in, FadeConfig out)`, `onSlicesChanged(std::span<const SliceMarker>)`, `onFileDrop(std::span<const std::string> paths)`.
- **Propriedades:** `peak_data` (`std::shared_ptr<const WaveformPeakData>`), `zero_crossing_resolver` (`std::function<int64_t(int64_t)>`), `channel_layout` (`MonoSum | SplitStereo | OverlayStereo`), `vertical_gain` (`1.0f`), `show_rms` (`true`), `snap_to_zero_crossing` (`true`), `trim_enabled` (`true`), `fades_enabled` (`true`), `show_loop_markers` (`true`), `loop_spec`, `slices`.
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.waveform_fill`, `waveform_rms`, `waveform_selection`, `playhead`, `loop_brace`, `grid_beat`, `curve_primary`, `color.accent.secondary`, `color.text.muted`, `radius.sm`, `typography.font_mono`, `size_xs`.

---

## 4. `PianoRoll` (MIDI Note Grid) `[P1 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget` (acopla `VirtualKeyboard` vertical + `TimelineRuler` + faixa inferior redimensionável de barras de Velocity/CC)
- **Renderização SDF:** Grade procedural em 1 shader + blocos de nota em 1 batch `SdfRoundedBox` + barras de velocity em 1 batch; tempos em **ticks inteiros PPQ (`int64_t`)**.
- **Estados:** `Idle`, `DrawingNote`, `MovingNotes`, `ResizingNoteLeft` / `ResizingNoteRight`, `BoxSelecting`, `EditingVelocity`, `NoteMuted`.
- **Eventos:** `onNoteAdded(const MidiNote&)`, `onNoteDeleted(NoteId)`, `onNotesModified(std::span<const MidiNote>)`, `onValueCommitted()`, `onSelectionChanged(std::span<const NoteId>)`, `onNoteAudition(uint8_t pitch, float vel, bool note_on)` *(apenas notifica o app)*.
- **Propriedades:** `notes` (`id`, `pitch`, `start_ppq`, `duration_ppq`, `velocity`, `channel`, `muted`), `tempo_map`, `snap_division`, `active_tool` (`SelectAndDraw | Pencil | Eraser | Slice`), `show_velocity_lane` (`true`), `scale_highlight`, `show_note_names` (`true`), `audition_on_edit` (`true`).
- **Tokens:** `color.bg.canvas`, `surface`, `surface_subtle`, `color.audio.grid_bar`, `grid_beat`, `grid_sub`, `midi_note`, `midi_note_selected`, `midi_note_muted`, `playhead`, `key_scale_highlight`, `color.accent.primary_subtle`, `accent.on_primary`, `color.border.subtle`, `radius.xs`, `typography.font_mono`, `size_xs`.

---

## 5. `StepSequencer` (Sequenciador de Passos) `[P1 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Grade `rows × step_count` agrupada por batida, *paint-drag* contínuo, barras internas de velocity e LED de passo ativo sincronizado via `std::shared_ptr<const TransportSnapshot>`.
- **Estados:** `StepOff`, `StepOn`, `StepAccented`, `StepPlayingNow`, `Hovered`, `Dragging`.
- **Eventos:** `onStepChanged(size_t row, size_t step, bool active)`, `onStepVelocityChanged(size_t row, size_t step, float velocity)`, `onValueCommitted()`.
- **Propriedades:** `rows` (`1`), `step_count` (`16`), `steps_per_beat` (`4`), `transport_source`, `allow_paint_drag` (`true`), `show_velocity_bars` (`true`), `row_labels`, `row_colors`.
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `color.accent.primary`, `color.audio.curve_band_palette`, `playhead`, `color.border.default`, `color.text.primary`, `muted`, `neu.inset_depth`, `radius.xs`, `spacing.xxs`, `xs`, `typography.size_xs`.

---

## 6. `AutomationLane` (Trilha de Automação) `[P1 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Camada vetorial transparente com nós em ticks PPQ (`int64_t`) e alças de curvatura (`Linear`, `Exp`, `Log`, `Bezier`, `Step`).
- **Estados:** `Idle`, `Hovered`, `Dragging`, `FineAdjusting`, `Bypassed`.
- **Eventos:** `onValueChanged(std::span<const AutomationPoint>)`, `onValueCommitted(std::span<const AutomationPoint>)`, `onSelectionChanged(std::span<const size_t>)`.
- **Propriedades:** `parameter_name`, `unit`, `points`, `tempo_map`, `transparent_overlay` (`true`), `snap_time_to_grid` (`true`), `bypassed` (`false`).
- **Tokens:** `color.audio.curve_primary`, `curve_fill`, `color.accent.primary`, `color.border.focus`, `color.bg.tooltip`, `color.text.inverse`, `effect.opacity_disabled`, `typography.font_mono`, `size_xs`.

---

## 7. `EqualizerGraph` (Gráfico Visual de Equalizador: Paramétrico & Gráfico) `[P0 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF (Puramente Visual — Zero Processamento de Áudio):**
  - **Paramétrico:** eixo X logarítmico (`20 Hz – 20 kHz`) × Y em dB, nós numerados arrastáveis (`freq_hz`, `gain_db`, scroll para `Q`, `slope_db_per_oct` para `LowCut`/`HighCut`), sobreposição opcional com `WeakRef<SpectrumAnalyzer>`. A curva desenhada na tela é obtida via callback **`curve_evaluator(float freq_hz) -> float db`** fornecido pelo aplicativo (para refletir exatamente a curva matemática do equalizador do app) **ou** por uma função puramente geométrica de pré-visualização padrão quando nenhum callback for fornecido.
  - **Gráfico:** faders verticais fixos por banda conectados por spline visual.
- **Estados:** `Idle`, `BandHovered`, `BandSelected`, `DraggingBand`, `AdjustingQ`, `BandSoloAudition`, `BandBypassed`.
- **Eventos:** `onValueChanged(size_t band_idx, const EqBandVisualParams&)`, `onValueCommitted(size_t band_idx, const EqBandVisualParams&)`, `onSelectionChanged(std::optional<size_t>)`, `onBandAdded(size_t)`, `onBandRemoved(size_t)`, `onBandSoloChanged(std::optional<size_t>)`.
- **Propriedades:** `mode` (`Parametric | Graphic`), `bands` (`freq_hz`, `gain_db`, `q`, `type`, `slope_db_per_oct`, `enabled`), `curve_evaluator` (`std::function<float(float freq_hz)>`), `band_curve_evaluator` (opcional por banda), `freq_range_hz`, `gain_range_db`, `spectrum_backdrop` (`WeakRef<SpectrumAnalyzer>`), `allow_dynamic_bands` (`true`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.grid_bar`, `grid_beat`, `curve_primary`, `curve_fill`, `curve_band_palette`, `spectrum_fill`, `spectrum_peak`, `color.text.primary`, `muted`, `typography.font_mono`, `size_xs`, `radius.sm`, `pill`.

---

## 8. `ADSREnvelopeEditor` (Editor Visual de Envelope ADSR / DAHDSR) `[P0 — Sampler]`
- **Herança:** `CurveEditor -> InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Vértices arrastáveis e curvaturas visuais por estágio (`Attack`, `Decay`, `Sustain`, `Release`, mais `Delay`/`Hold` opcionais) + ponto luminoso de posição de fase opcional fornecido pelo app via `LatestFrameMailbox<EnvelopeVisualPhase>`.
- **Estados:** `Idle`, `Hovered`, `Dragging`, `FineAdjusting`, `PhaseActive`, `Disabled`.
- **Eventos:** `onValueChanged(const AdsrParams&)`, `onValueCommitted(const AdsrParams&)`.
- **Propriedades:** `params` (`delay_ms`, `attack_ms`, `hold_ms`, `decay_ms`, `sustain_level`, `release_ms`, curvas), `max_stage_ms` (`5000.0f`), `include_delay_hold` (`false`), `live_phase_source` (`std::shared_ptr<const LatestFrameMailbox<EnvelopeVisualPhase>>`), `show_stage_labels` (`true`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.curve_primary`, `curve_fill`, `color.accent.primary`, `accent.secondary`, `color.audio.grid_beat`, `color.text.primary`, `muted`, `typography.font_mono`, `size_xs`, `radius.sm`.

---

## 9. `LfoEditor` (Editor Visual de Forma de LFO) `[P1 — Sampler]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Apenas desenho vetorial da forma escolhida (`Sine`, `Triangle`, `SawUp`, `SawDown`, `Square`, `StepRandom`, `CustomCurve`), fase horizontal arrastável, rampa visual de fade-in e ponto de fase fornecido externamente via `LatestFrameMailbox<float>`.
- **Estados:** `Idle`, `DraggingPhase`, `EditingCustomCurve`, `ActiveRunning`, `Bypassed`.
- **Eventos:** `onValueChanged(const LfoVisualParams&)`, `onValueCommitted(const LfoVisualParams&)`.
- **Propriedades:** `waveform`, `rate_label` / `sync_division`, `phase_deg` (`0..360`), `fade_in_ms`, `bipolar` (`true`), `custom_points`, `live_phase_source`.
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.curve_primary`, `curve_fill`, `color.accent.secondary`, `color.audio.grid_beat`, `color.text.muted`, `typography.font_mono`, `size_xs`, `radius.sm`.

---

## 10. `RoutingMatrix` (Matriz de Roteamento / Patchbay Visual) `[P1 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF:** Modos **`CompactGrid`** (grade clicável com peso opcional) e **`CablePatchbay`** (portas + cabos cúbicos `SdfBezier` com *sag* e rótulos numéricos acessíveis). Mantém apenas a topologia visual e emite eventos para a aplicação conectar/desconectar seus barramentos.
- **Estados:** `Disconnected`, `Connected`, `Hovered`, `DraggingCable`, `Error` (`CycleDetected`), `Disabled`.
- **Eventos:** `onConnectionAdded(PortId src, PortId dst, float amount)`, `onConnectionRemoved(PortId src, PortId dst)`, `onValueChanged(PortId src, PortId dst, float amount)`, `onValueCommitted()`.
- **Propriedades:** `mode` (`CompactGrid | CablePatchbay`), `sources`, `destinations`, `connections`, `weighted_connections` (`false`), `allow_feedback_cycles` (`false`), `cable_sag` (`0.35f`), `cable_opacity` (`0.88f`).
- **Tokens:** `color.bg.surface`, `surface_subtle`, `surface_hover`, `color.border.subtle`, `default`, `color.accent.primary`, `color.status.danger`, `color.audio.curve_band_palette`, `color.text.primary`, `secondary`, `radius.xs`, `pill`, `elevation.sm`, `typography.size_xs`, `font_mono`.

---

## 11. `LevelMeter` (Medidor Visual de Nível: Peak / PPM / VU / True Peak / LUFS) `[P0 — Interface Musical]`
- **Herança:** `Control -> Widget`
- **Renderização SDF (Somente Apresentação e Balística Visual):** Recebe **leituras numéricas já calculadas pela aplicação** via `std::vector<std::shared_ptr<const AtomicMeterData>>` (ou setter direto `setLevelDb()`) e desenha a barra LED/contínua em 1 draw call GPU, com escala numérica em dB, linhas de limiar, badge textual `"CLIP"` e *Armed-Poll*.
- **Presets de Animação/Escala Visual (`DisplayBallistics`):** controlam apenas a velocidade de queda visual da barra e o layout da régua na tela:
  - `DigitalPeak`: queda visual configurável (`13.3 dB/s` padrão);
  - `PpmIecType1` / `PpmIecType2`: queda visual fiel às curvas IEC 60268-10 (`~11.8 dB/s` / `~8.6 dB/s`);
  - `VuVisual`: suavização visual de `300 ms` e régua `-20` a `+3 VU`;
  - `TruePeakDisplay` / `LufsDisplay`: layout de escala e leitura numérica para os valores de True Peak ou LUFS (M/S/I) **calculados e fornecidos pelo aplicativo**.
- **Estados:** `ArmedSilent` (`0` frames/s), `ActiveNominal`, `ActiveWarning`, `Clipped`, `PeakHoldActive`.
- **Eventos:** `onClipDetected(uint8_t channel, float peak_db)`, `onClipReset()`.
- **Propriedades:** `channel_sources`, `orientation` (`Vertical | Horizontal`), `style` (`SegmentedLed | ContinuousGradient | DualPeakAndRms`), `display_ballistics`, `min_db` (`-60.0f`), `max_db` (`+6.0f`), `warning_db` (`-12.0f`), `clip_db` (`0.0f`), `segment_count` (`28`), `peak_hold_ms` (`1500.0f`), `show_scale_ticks` (`true`), `show_clip_badge` (`true`).
- **Tokens:** `color.bg.surface_subtle`, `color.audio.meter_nominal`, `meter_warning`, `meter_clip`, `meter_peak_hold`, `meter_inactive`, `color.status.on_danger`, `color.border.subtle`, `color.text.muted`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.xs`.

---

## 12. `SpectrumAnalyzer` (Gráfico Visual de Espectro) `[P0 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Apenas **plota os bins de magnitude (em dB) já calculados pela aplicação** e entregues via `LatestFrameMailbox<SpectrumFrame>` (ou setter direto `setSpectrumBins()`), aplicando suavização visual entre frames na UI, escala logarítmica Hz e modo translúcido sob `EqualizerGraph`.
- **Estados:** `ArmedSilent`, `ActiveRealtime`, `Frozen`, `InspectingFrequency`.
- **Eventos:** `onFrequencyHover(float freq_hz, float db, std::string_view nearest_note)`, `onValueChanged(bool frozen)`.
- **Propriedades:** `spectrum_source` (`std::shared_ptr<const LatestFrameMailbox<SpectrumFrame>>`), `display_mode` (`FilledCurve | LineOnly | OctaveBars`), `freq_range_hz`, `db_range`, `tilt_db_per_octave` (`3.0f`), `visual_smoothing` (`0.85f`), `show_peak_hold` (`true`), `overlay_transparent` (`false`), `freeze` (`false`).
- **Tokens:** `color.bg.surface_subtle`, `color.audio.spectrum_fill`, `spectrum_peak`, `grid_bar`, `grid_beat`, `color.border.subtle`, `color.text.muted`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.sm`.

---

## 13. `Spectrogram` (Espectrograma Waterfall Visual) `[P1 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Recebe fatias de bins prontos da aplicação via `SpscQueue<SpectrumFrame>`, grava 1 linha por frame em uma textura ring 2D na GPU e aplica mapa de cores (`StudioBlue`, `Magma`, `Viridis`, `Grayscale`) via LUT 1D no shader — **zero FFT dentro do framework**.
- **Estados:** `ArmedSilent`, `ActiveScrolling`, `Frozen`, `InspectingPixel`.
- **Eventos:** `onInspectHover(float time_offset_s, float freq_hz, float db)`, `onValueChanged(bool frozen)`.
- **Propriedades:** `spectrum_stream` (`std::shared_ptr<SpscQueue<SpectrumFrame>>`), `scroll_direction` (`RightToLeft | BottomToTop`), `freq_scale` (`Logarithmic | Mel | Linear`), `db_range`, `color_map`, `freeze` (`false`).
- **Tokens:** `color.bg.canvas`, `color.border.default`, `color.audio.grid_bar`, `color.text.muted`, `typography.font_mono`, `size_xs`, `radius.sm`.

---

## 14. `OscilloscopePhaseMeter` (Visualizador de Osciloscópio, Fase e Goniômetro) `[P1 — Interface Musical]`
- **Herança:** `InteractivePlotCanvas -> Control -> Widget`
- **Renderização SDF:** Apenas **desenha** arrays de pontos L/R (`ScopeFrame`) e o valor escalar de correlação (`-1..+1`) fornecidos pela aplicação via `LatestFrameMailbox<ScopeFrame>` (com opção de alinhamento visual de exibição por cruzamento de zero no buffer recebido), exibindo traço SDF anti-aliased, barra de correlação com alerta textual `"PHASE"` e projeção Lissajous 45°.
- **Estados:** `ArmedSilent`, `ActiveRunning`, `PhaseWarning`, `Frozen`.
- **Eventos:** `onValueChanged(bool frozen)`, `onPhaseAlert(float correlation)`.
- **Propriedades:** `scope_source` (`std::shared_ptr<const LatestFrameMailbox<ScopeFrame>>`), `view_mode` (`OscilloscopeOnly | PhaseBarOnly | GoniometerOnly | ScopeAndCorrelation | FullTriple`), `visual_zero_crossing_align` (`true`), `show_stereo_overlay` (`false`), `phosphor_persistence` (`0.25f`), `freeze` (`false`).
- **Tokens:** `color.bg.surface_subtle`, `color.border.default`, `color.audio.scope_trace`, `phase_positive`, `phase_negative`, `grid_bar`, `grid_beat`, `curve_band_palette`, `color.text.muted`, `typography.font_mono`, `size_xs`, `tabular_nums`, `radius.sm`.
