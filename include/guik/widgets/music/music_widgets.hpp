#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/primitives/widget.hpp"
#include "guik/realtime_sync/atomic_meter_data.hpp"
#include "guik/realtime_sync/latest_frame_mailbox.hpp"
#include "guik/realtime_sync/param_sync_store.hpp"
#include "guik/realtime_sync/spsc_queue.hpp"
#include "guik/realtime_sync/transport_snapshot.hpp"
#include "guik/realtime_sync/waveform_peak_data.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"

// ============================================================================
// guik_widgets_music — 24 Music UI & Visual Metering Widgets (100% UI, ZERO DSP!)
// Zero audio I/O, zero FFT/LUFS/filter calculation inside guik; consumes pre-computed
// display data via guik_realtime_sync and emits UI interaction signals/commands.
// ============================================================================
namespace gauderio::ui {

// 77. VirtualKeyboard (Sober Studio Architectural Matte + Physical Scancodes + Velocity Strip)
struct KeyRangeHighlight {
    uint8_t lo_note{0};
    uint8_t hi_note{0};
    std::optional<Color> color;
    bool is_keyswitch{false};
};

class VirtualKeyboard : public Control {
public:
    explicit VirtualKeyboard(uint8_t low_note = 48, uint8_t high_note = 72,
                             ApplicationContext* ctx = nullptr);
    void setNoteRange(uint8_t lo, uint8_t hi);
    [[nodiscard]] uint8_t lowNote() const noexcept { return lowest_note_; }
    [[nodiscard]] uint8_t highNote() const noexcept { return highest_note_; }
    void setNoteActive(uint8_t midi_note, float velocity, bool emit_signal = false);
    void setScaleHighlights(const std::bitset<128>& scale_notes, const std::bitset<128>& roots);
    void setKeyHighlights(std::vector<KeyRangeHighlight> highlights) { key_highlights_ = std::move(highlights); markVisualDirty(); }
    void setExternalActivity(std::shared_ptr<const AtomicNoteActivity> act) { ext_activity_ = std::move(act); }
    void setCommandSink(std::shared_ptr<UiCommandSink> sink) { sink_ = std::move(sink); }

    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onFocusChanged(bool focused, bool focus_visible) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<uint8_t, float> onNoteOn;
    Signal<uint8_t> onNoteOff;

private:
    int hitNoteAt(Vec2F pos) const noexcept;
    static bool isBlackKey(uint8_t note) noexcept;
    [[nodiscard]] std::optional<Color> highlightColorForNote(uint8_t note, const ThemeTokens& theme) const noexcept;

    uint8_t lowest_note_{48};
    uint8_t highest_note_{72};
    std::array<float, 128> active_vel_{};
    std::bitset<128> scale_notes_;
    std::bitset<128> root_notes_;
    std::vector<KeyRangeHighlight> key_highlights_;
    int dragging_note_{-1};
    int hovered_note_{-1};
    std::shared_ptr<const AtomicNoteActivity> ext_activity_;
    std::shared_ptr<UiCommandSink> sink_;
};

// 78. ChannelFader (Flat Architectural Rail + Active Level Fill + 28x16 Flat Cap + 0 dB Detent!)
class ChannelFader : public RangeControl {
public:
    explicit ChannelFader(ApplicationContext* ctx = nullptr);
    void setAccentOverride(std::optional<Color> c) { accent_override_ = c; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::optional<Color> accent_override_;
};

// 79. PanControl (Bipolar L/C/R Balance Bar)
class PanControl : public RangeControl {
public:
    explicit PanControl(ApplicationContext* ctx = nullptr);
    void setAccentOverride(std::optional<Color> c) { accent_override_ = c; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::optional<Color> accent_override_;
};

// 80. DrumPadGrid (Sober Flat Hardware Pads — Zero Excessive Glow!)
struct DrumPadItem {
    std::string name;
    std::string note_label;
    float velocity{0.0f};
    bool playing{false};
    bool queued{false};
    bool recording{false};
    bool selected{false};
    bool empty{false};
};

class DrumPadGrid : public Control {
public:
    explicit DrumPadGrid(size_t rows = 2, size_t cols = 4, ApplicationContext* ctx = nullptr);
    void setPads(std::vector<DrumPadItem> pads) { pads_ = std::move(pads); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, float> onPadTrigger;
    Signal<size_t> onSelectionChanged;

private:
    size_t rows_{2};
    size_t cols_{4};
    int32_t hovered_idx_{-1};
    std::vector<DrumPadItem> pads_;
};

// 81. XYPad (2D Modulation Surface with Clean Trail)
class XYPad : public InteractivePlotCanvas {
public:
    explicit XYPad(ApplicationContext* ctx = nullptr);
    void setXY(double x_norm, double y_norm, bool emit_signal = true);
    [[nodiscard]] Vec2D xy() const noexcept { return xy_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<double, double> onValueChanged;

private:
    Vec2D xy_{0.68, 0.67};
    std::vector<Vec2D> trail_;
    bool dragging_{false};
};

// 82. ChannelStateControls (M / S / R with WCAG on_* Pairs + Diagonal Hatch MuteImplicit!)
class ChannelStateControls : public Control {
public:
    explicit ChannelStateControls(ApplicationContext* ctx = nullptr);
    void setStates(bool muted, bool implicit_muted, bool soloed, bool rec_armed);
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<bool> onMuteChanged;
    Signal<bool> onSoloChanged;
    Signal<bool> onRecArmChanged;

private:
    bool muted_{false};
    bool implicit_muted_{false};
    bool soloed_{false};
    bool rec_armed_{false};
    int hovered_idx_{-1};
};

// 83. MixerStrip (Composite Channel: Header + FX Insert Rack + Pan + M/S/R + Flat ChannelFader + LevelMeter!)
class LevelMeter;

struct FxSlotInfo {
    uint64_t id{0};
    std::string name;
    bool bypassed{false};
    bool is_vst3{false};
};

class MixerStrip : public Container {
public:
    explicit MixerStrip(std::string channel_name = "CH 1",
                        std::optional<Color> strip_color = std::nullopt,
                        ApplicationContext* ctx = nullptr);
    void setChannelName(std::string name) { name_ = std::move(name); markVisualDirty(); }
    [[nodiscard]] const std::string& channelName() const noexcept { return name_; }
    void setStripColor(std::optional<Color> col);
    void setSelected(bool sel) noexcept { selected_ = sel; markVisualDirty(); }
    [[nodiscard]] bool selected() const noexcept { return selected_; }
    void setFxSlots(std::vector<FxSlotInfo> slots);
    [[nodiscard]] const std::vector<FxSlotInfo>& fxSlots() const noexcept { return fx_slots_; }

    [[nodiscard]] PanControl* panControl() const noexcept { return pan_; }
    [[nodiscard]] ChannelStateControls* stateControls() const noexcept { return msr_; }
    [[nodiscard]] ChannelFader* fader() const noexcept { return fader_; }
    [[nodiscard]] LevelMeter* meter() const noexcept { return meter_; }

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<> onSelected;
    Signal<uint64_t> onFxSlotClicked;
    Signal<uint64_t, bool> onFxSlotBypassToggled;
    Signal<size_t, size_t> onFxSlotReordered;
    Signal<> onAddFxRequested;

private:
    [[nodiscard]] RectF fxRackRect() const noexcept;
    [[nodiscard]] RectF fxSlotRect(size_t vis_idx) const noexcept;
    [[nodiscard]] RectF addFxButtonRect() const noexcept;
    void onWheelEvent(WheelEvent& ev) override;

    std::string name_;
    std::optional<Color> strip_color_;
    bool selected_{false};
    std::vector<FxSlotInfo> fx_slots_;
    int32_t fx_scroll_offset_{0};
    int32_t hovered_fx_idx_{-1};
    int32_t dragging_fx_idx_{-1};
    bool add_fx_hovered_{false};

    PanControl* pan_{nullptr};
    ChannelStateControls* msr_{nullptr};
    ChannelFader* fader_{nullptr};
    LevelMeter* meter_{nullptr};
};

// 84. KeyZoneEditor (Interactive MIDI Note x Velocity Matrix + Drag/Resize + Round-Robin + File Drop!)
struct SampleZone {
    uint64_t id{0};
    std::string sample_name;
    uint8_t lo_note{48};
    uint8_t hi_note{60};
    uint8_t root_note{54};
    uint8_t lo_vel{1};
    uint8_t hi_vel{127};
    uint8_t rr_group{1};
    bool selected{false};
    bool is_keyswitch{false};
};

class KeyZoneEditor : public InteractivePlotCanvas {
public:
    explicit KeyZoneEditor(ApplicationContext* ctx = nullptr);
    void setZones(std::vector<SampleZone> zones) { zones_ = std::move(zones); markVisualDirty(); }
    [[nodiscard]] const std::vector<SampleZone>& zones() const noexcept { return zones_; }
    void setNoteViewRange(uint8_t lo, uint8_t hi);
    [[nodiscard]] uint8_t loViewNote() const noexcept { return lo_view_note_; }
    [[nodiscard]] uint8_t hiViewNote() const noexcept { return hi_view_note_; }
    void setTooltipFormatter(std::function<std::string(const SampleZone&)> fn) { tooltip_formatter_ = std::move(fn); }
    [[nodiscard]] std::string tooltipForPoint(Vec2F pos) const override;

    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onFileDrop(FileDropEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<uint64_t> onSelectionChanged;
    Signal<const SampleZone&> onZoneChanged;
    Signal<const SampleZone&, const SampleZone&> onZoneCommitted; // (old_zone, new_zone)
    Signal<uint8_t, uint8_t> onViewRangeChanged;
    Signal<const std::vector<std::string>&, uint8_t, uint8_t> onFilesDroppedAt; // (paths, note, velocity)
    Signal<uint64_t, Vec2F> onContextMenuRequested;

private:
    enum class ZoneDragMode : uint8_t { None = 0, Move, ResizeLeft, ResizeRight, ResizeTop, ResizeBottom };

    [[nodiscard]] RectF zoneRect(const SampleZone& z) const noexcept;
    [[nodiscard]] uint8_t screenXToNote(float x) const noexcept;
    [[nodiscard]] uint8_t screenYToVel(float y) const noexcept;

    std::vector<SampleZone> zones_;
    uint8_t lo_view_note_{24};
    uint8_t hi_view_note_{96};
    int32_t hovered_zone_idx_{-1};
    int32_t dragging_zone_idx_{-1};
    ZoneDragMode drag_mode_{ZoneDragMode::None};
    SampleZone drag_orig_zone_{};
    int drag_start_note_{0};
    int drag_start_vel_{0};
    std::function<std::string(const SampleZone&)> tooltip_formatter_;
};

// 85. TransportDisplay (Space Mono Tabular LCD Display driven by TransportSnapshot!)
class TransportDisplay : public Control {
public:
    explicit TransportDisplay(ApplicationContext* ctx = nullptr);
    void setTransportSource(std::shared_ptr<const TransportSnapshot> src) { source_ = std::move(src); }
    void setMeterMap(std::shared_ptr<const MeterMap> mm) { meter_map_ = std::move(mm); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::shared_ptr<const TransportSnapshot> source_;
    std::shared_ptr<const MeterMap> meter_map_;
};

// 86. TransportControls (100% Flat Shadowless Studio Buttons!)
class TransportControls : public Control {
public:
    explicit TransportControls(ApplicationContext* ctx = nullptr);
    void setPlaying(bool p) noexcept { playing_ = p; markVisualDirty(); }
    void setRecording(bool r) noexcept { recording_ = r; markVisualDirty(); }
    void setLooping(bool l) noexcept { looping_ = l; markVisualDirty(); }
    void setMetronome(bool m) noexcept { metro_ = m; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<> onRewind;
    Signal<> onStop;
    Signal<> onPlay;
    Signal<bool> onRecordChanged;
    Signal<bool> onLoopChanged;
    Signal<bool> onMetronomeChanged;

private:
    bool playing_{false};
    bool recording_{false};
    bool looping_{true};
    bool metro_{false};
    int hovered_idx_{-1};
};

// 87. TimelinePlayhead & 88. TimelineRuler (Exact Integer PPQ + Smooth Timestamp Extrapolation!)
class TimelinePlayhead : public Widget {
public:
    explicit TimelinePlayhead(ApplicationContext* ctx = nullptr);
    void setTransportSource(std::shared_ptr<const TransportSnapshot> src) { source_ = std::move(src); }
    void setVisibleTickRange(int64_t start_ppq, int64_t end_ppq) { start_ppq_ = start_ppq; end_ppq_ = std::max(start_ppq + 1, end_ppq); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::shared_ptr<const TransportSnapshot> source_;
    int64_t start_ppq_{0};
    int64_t end_ppq_{kDefaultPpq * 16};
};

class TimelineRuler : public Control {
public:
    explicit TimelineRuler(ApplicationContext* ctx = nullptr);
    void setVisibleTickRange(int64_t start_ppq, int64_t end_ppq) { start_ppq_ = start_ppq; end_ppq_ = std::max(start_ppq + 1, end_ppq); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    int64_t start_ppq_{0};
    int64_t end_ppq_{kDefaultPpq * 16};
};

// 89. WaveformDisplay (O(width) WaveformPeakData + Interactive Trim/Loop/Crossfade + Playhead + Pan/Zoom!)
class WaveformDisplay : public InteractivePlotCanvas {
public:
    explicit WaveformDisplay(ApplicationContext* ctx = nullptr);
    void setPeakData(std::shared_ptr<const WaveformPeakData> data);
    void setSampleRange(size_t start_sample, size_t end_sample);
    void setLoopRegion(size_t start_sample, size_t end_sample, size_t crossfade_samples = 0, bool enabled = true);
    void setLoopEnabled(bool enabled) noexcept { loop_enabled_ = enabled; markVisualDirty(); }
    void setPlayheadSample(std::optional<size_t> sample) noexcept { playhead_sample_ = sample; markVisualDirty(); }
    void setSlices(std::vector<size_t> slice_samples) { slices_ = std::move(slice_samples); markVisualDirty(); }
    void setViewSamples(size_t start_s, size_t end_s);

    [[nodiscard]] size_t sampleStart() const noexcept { return sample_start_; }
    [[nodiscard]] size_t sampleEnd() const noexcept { return sample_end_; }
    [[nodiscard]] size_t loopStart() const noexcept { return loop_start_; }
    [[nodiscard]] size_t loopEnd() const noexcept { return loop_end_; }

    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<size_t, size_t> onSampleRangeChanged;
    Signal<size_t, size_t, size_t> onLoopRegionChanged; // (loop_start, loop_end, crossfade)

private:
    enum class MarkerDrag : uint8_t { None = 0, SampleStart, SampleEnd, LoopStart, LoopEnd, Pan };

    [[nodiscard]] float sampleToScreenX(size_t s) const noexcept;
    [[nodiscard]] size_t screenXToSample(float x) const noexcept;

    std::shared_ptr<const WaveformPeakData> peaks_;
    size_t view_start_{0};
    size_t view_end_{0};
    size_t sample_start_{0};
    size_t sample_end_{0};
    size_t loop_start_{0};
    size_t loop_end_{0};
    size_t loop_xfade_{0};
    bool loop_enabled_{false};
    std::optional<size_t> playhead_sample_;
    std::vector<size_t> slices_;
    MarkerDrag drag_mode_{MarkerDrag::None};
    float pan_drag_start_x_{0.0f};
    size_t pan_orig_start_{0};
    size_t pan_orig_end_{0};
};

// 90. PianoRoll, 91. StepSequencer, 92. AutomationLane
struct MidiNoteRect {
    uint64_t id{0};
    uint8_t note{60};
    int64_t start_ppq{0};
    int64_t length_ppq{480};
    float velocity{0.8f};
    bool selected{false};
};

class PianoRoll : public InteractivePlotCanvas {
public:
    explicit PianoRoll(ApplicationContext* ctx = nullptr);
    void setNotes(std::vector<MidiNoteRect> notes) { notes_ = std::move(notes); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<MidiNoteRect> notes_;
};

struct StepCellState {
    float velocity{0.0f};    // 0.0 = off, (0..1] = active velocity
    float gate{0.85f};       // 0.1..1.0
    float probability{1.0f}; // 0.0..1.0
};

class StepSequencer : public Control {
public:
    explicit StepSequencer(size_t lanes = 4, size_t steps = 16, ApplicationContext* ctx = nullptr);
    void setDimensions(size_t lanes, size_t steps);
    void setStep(size_t lane, size_t step, float velocity);
    void setStepData(size_t lane, size_t step, float velocity, float gate, float probability);
    [[nodiscard]] StepCellState stepData(size_t lane, size_t step) const noexcept;
    void setLaneNote(size_t lane, uint8_t midi_note) {
        if (lane < lane_notes_.size()) { lane_notes_[lane] = midi_note; markVisualDirty(); }
    }
    void setActiveStep(int step_idx) noexcept { active_step_ = step_idx; markVisualDirty(); }
    [[nodiscard]] std::string tooltipForPoint(Vec2F pos) const override;
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, size_t, float> onStepChanged;
    Signal<size_t, size_t, float, float, float> onStepDataChanged; // (lane, step, vel, gate, prob)

private:
    size_t lanes_{4};
    size_t steps_{16};
    std::vector<StepCellState> grid_;
    std::vector<uint8_t> lane_notes_;
    int active_step_{0};
    int32_t drag_lane_{-1};
    int32_t drag_step_{-1};
    float drag_start_y_{0.0f};
    StepCellState drag_start_state_{};
    bool drag_moved_{false};
};

class AutomationLane : public CurveEditor {
public:
    explicit AutomationLane(std::string param_name = "Cutoff", ApplicationContext* ctx = nullptr);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string param_name_;
};

// 93. EqualizerGraph (Pure UI: renders curve from app-provided curve_evaluator — ZERO DSP inside guik!)
struct EqBandVisual {
    float freq_hz{1000.0f};
    float gain_db{0.0f};
    float q{1.0f};
    int slope_db_oct{12};
    bool enabled{true};
};

class EqualizerGraph : public InteractivePlotCanvas {
public:
    explicit EqualizerGraph(ApplicationContext* ctx = nullptr);
    void setBands(std::vector<EqBandVisual> bands) { bands_ = std::move(bands); markVisualDirty(); }
    /// App supplies visual frequency-response evaluator (freq_hz -> db); guik renders the curve cleanly.
    void setCurveEvaluator(std::function<float(float)> eval) { evaluator_ = std::move(eval); markVisualDirty(); }
    void setSpectrumBackdrop(std::shared_ptr<LatestFrameMailbox<SpectrumFrame<>>> mb) { spectrum_ = std::move(mb); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, float, float> onBandChanged;

private:
    std::vector<EqBandVisual> bands_;
    std::function<float(float)> evaluator_;
    std::shared_ptr<LatestFrameMailbox<SpectrumFrame<>>> spectrum_;
    int32_t dragging_band_{-1};
    int32_t hovered_band_{-1};
};

// 94. ADSREnvelopeEditor (Full Interactive A/D/S/R + Segment Curve Tension!)
class ADSREnvelopeEditor : public InteractivePlotCanvas {
public:
    explicit ADSREnvelopeEditor(ApplicationContext* ctx = nullptr);
    void setParams(float a, float d, float s, float r,
                   float attack_curve = 0.0f, float decay_curve = 0.0f, float release_curve = 0.0f) noexcept {
        attack_ = std::clamp(a, 0.001f, 0.45f);
        decay_ = std::clamp(d, 0.001f, 0.45f);
        sustain_ = std::clamp(s, 0.0f, 1.0f);
        release_ = std::clamp(r, 0.001f, 0.45f);
        attack_curve_ = std::clamp(attack_curve, -100.0f, 100.0f);
        decay_curve_ = std::clamp(decay_curve, -100.0f, 100.0f);
        release_curve_ = std::clamp(release_curve, -100.0f, 100.0f);
        markVisualDirty();
    }
    [[nodiscard]] float attack() const noexcept { return attack_; }
    [[nodiscard]] float decay() const noexcept { return decay_; }
    [[nodiscard]] float sustain() const noexcept { return sustain_; }
    [[nodiscard]] float release() const noexcept { return release_; }

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<float, float, float, float> onEnvelopeChanged;
    Signal<float, float, float, float> onEnvelopeCommitted;

private:
    float attack_{0.18f};
    float decay_{0.24f};
    float sustain_{0.62f};
    float release_{0.28f};
    float attack_curve_{0.0f};
    float decay_curve_{0.0f};
    float release_curve_{0.0f};
    int32_t dragging_handle_{-1}; // 0=attack, 1=decay/sustain, 2=release
    int32_t hovered_handle_{-1};
};

// 95. LfoEditor (Visual LFO Shape Preview & Controls)
enum class LfoVisualShape : uint8_t { Sine = 0, Triangle, Saw, Square };

class LfoEditor : public InteractivePlotCanvas {
public:
    explicit LfoEditor(ApplicationContext* ctx = nullptr);
    void setShape(LfoVisualShape s) noexcept { shape_ = s; markVisualDirty(); }
    void setPhaseOffset(float p) noexcept { phase_ = p; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    LfoVisualShape shape_{LfoVisualShape::Sine};
    float phase_{0.0f};
};

// 96. RoutingMatrix (Crosspoint Matrix + Bezier Patch Cables)
class RoutingMatrix : public Control {
public:
    explicit RoutingMatrix(size_t sources = 4, size_t dests = 4, ApplicationContext* ctx = nullptr);
    void setConnection(size_t src, size_t dst, float amount);
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, size_t, float> onConnectionChanged;

private:
    size_t sources_{4};
    size_t dests_{4};
    std::vector<float> matrix_;
};

// 97. LevelMeter (Display-Only Fall/Peak-Hold Ballistics over Pre-Computed AtomicMeterData!)
enum class MeterDisplayBallistics : uint8_t { IecPpm = 0, Vu300ms, TruePeak, LufsBar };

class LevelMeter : public Control {
public:
    explicit LevelMeter(ApplicationContext* ctx = nullptr);
    void setSources(std::shared_ptr<const AtomicMeterData> left,
                    std::shared_ptr<const AtomicMeterData> right = nullptr);
    void setBallistics(MeterDisplayBallistics b) noexcept { ballistics_ = b; }
    void tickDisplay(float dt_sec);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::shared_ptr<const AtomicMeterData> left_src_;
    std::shared_ptr<const AtomicMeterData> right_src_;
    MeterDisplayBallistics ballistics_{MeterDisplayBallistics::IecPpm};
    float disp_l_db_{-96.0f}, disp_r_db_{-96.0f};
    float hold_l_db_{-96.0f}, hold_r_db_{-96.0f};
    float hold_timer_l_{0.0f}, hold_timer_r_{0.0f};
    bool clipped_{false};
};

// 98. SpectrumAnalyzer (Consumes Pre-Computed Bins via LatestFrameMailbox — ZERO FFT!)
class SpectrumAnalyzer : public InteractivePlotCanvas {
public:
    explicit SpectrumAnalyzer(ApplicationContext* ctx = nullptr);
    void setMailbox(std::shared_ptr<LatestFrameMailbox<SpectrumFrame<>>> mb) { mailbox_ = std::move(mb); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::shared_ptr<LatestFrameMailbox<SpectrumFrame<>>> mailbox_;
};

// 99. Spectrogram (Waterfall Slice Display via SpscQueue — ZERO FFT!)
class Spectrogram : public InteractivePlotCanvas {
public:
    explicit Spectrogram(ApplicationContext* ctx = nullptr);
    void pushVisualSlice(std::vector<float> normalized_bins);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<std::vector<float>> history_;
    size_t max_slices_{64};
};

// 100. OscilloscopePhaseMeter (Lissajous / Waveform + Phase Correlation via LatestFrameMailbox!)
class OscilloscopePhaseMeter : public InteractivePlotCanvas {
public:
    explicit OscilloscopePhaseMeter(ApplicationContext* ctx = nullptr);
    void setMailbox(std::shared_ptr<LatestFrameMailbox<ScopeFrame<>>> mb) { mailbox_ = std::move(mb); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::shared_ptr<LatestFrameMailbox<ScopeFrame<>>> mailbox_;
};

// 101. WaveformPlot (Pure UI visual preview for Oscillator shapes / wavetable frames — ZERO DSP!)
enum class OscVisualWave : uint8_t {
    Sine = 0, Saw, Square, Triangle, Noise, Pluck, Wavetable, Harmonic, Fm6Op
};

class WaveformPlot : public InteractivePlotCanvas {
public:
    explicit WaveformPlot(ApplicationContext* ctx = nullptr);
    void setWaveform(OscVisualWave w) noexcept { wave_ = w; custom_samples_.clear(); markVisualDirty(); }
    [[nodiscard]] OscVisualWave waveform() const noexcept { return wave_; }
    void setCustomSamples(std::vector<float> samples) { custom_samples_ = std::move(samples); markVisualDirty(); }
    void setAccentOverride(std::optional<Color> c) { accent_override_ = c; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    OscVisualWave wave_{OscVisualWave::Saw};
    std::vector<float> custom_samples_;
    std::optional<Color> accent_override_;
};

// 102. FilterResponsePlot (Pure UI visual magnitude curve 20 Hz - 20 kHz — ZERO DSP!)
class FilterResponsePlot : public InteractivePlotCanvas {
public:
    explicit FilterResponsePlot(ApplicationContext* ctx = nullptr);
    void setCutoffHz(float hz) noexcept { cutoff_hz_ = std::clamp(hz, 20.0f, 20000.0f); markVisualDirty(); }
    void setCurveEvaluator(std::function<float(float)> eval) { evaluator_ = std::move(eval); markVisualDirty(); }
    void setAccentOverride(std::optional<Color> c) { accent_override_ = c; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    float cutoff_hz_{1000.0f};
    std::function<float(float)> evaluator_;
    std::optional<Color> accent_override_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
