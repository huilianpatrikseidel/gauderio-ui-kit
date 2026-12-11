#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/primitives/widget.hpp"
#include "guik/core/signal.hpp"

namespace gauderio::ui {

enum class GraphPortKind : uint8_t { Audio = 0, Modulation, Midi, Control };

struct GraphPortDesc {
    std::string id;
    std::string label;
    bool is_output{false};
    GraphPortKind kind{GraphPortKind::Audio};
    bool allow_multi_input{false};
};

struct GraphNodeDesc {
    uint64_t id{0};
    std::string title;
    std::string subtitle;
    uint32_t category_index{0}; // indexes theme.color.music.curve_band_palette
    Vec2F pos{0.0f, 0.0f};
    Vec2F size{196.0f, 108.0f};
    std::vector<GraphPortDesc> inputs;
    std::vector<GraphPortDesc> outputs;
    bool selected{false};
    bool bypassed{false};
    std::optional<Color> accent_override;

    std::string icon_name;
    std::string summary;
    bool is_group_node{false};
    uint32_t child_count{0};
    bool muted{false};
    bool soloed{false};
    bool deletable{true};
};

struct GraphEdgeDesc {
    uint64_t id{0};
    uint64_t src_node{0};
    std::string src_port;
    uint64_t dst_node{0};
    std::string dst_port;
    bool selected{false};
    GraphPortKind kind{GraphPortKind::Audio};
    std::string label;
};

/// Interactive GPU SDF node-graph editor (pan/zoom grid, draggable/multi-selectable nodes,
/// typed input/output ports, live Bezier cable patching, subgraph drill-down, deletion, and context menu).
/// Zero hardcoded colors: node & port accents derive automatically from ThemeTokens.
class NodeGraphCanvas : public Control {
public:
    explicit NodeGraphCanvas(ApplicationContext* ctx = nullptr);

    void setNodes(std::vector<GraphNodeDesc> nodes);
    void setEdges(std::vector<GraphEdgeDesc> edges);
    [[nodiscard]] const std::vector<GraphNodeDesc>& nodes() const noexcept { return nodes_; }
    [[nodiscard]] const std::vector<GraphEdgeDesc>& edges() const noexcept { return edges_; }

    void setSelectedNode(uint64_t node_id, bool emit_signal = false);
    [[nodiscard]] uint64_t selectedNodeId() const noexcept;
    [[nodiscard]] std::vector<uint64_t> selectedNodeIds() const;
    [[nodiscard]] uint64_t selectedEdgeId() const noexcept;

    void setPan(Vec2F pan) noexcept { pan_ = pan; markVisualDirty(); }
    [[nodiscard]] Vec2F pan() const noexcept { return pan_; }
    void setZoom(float zoom) noexcept { zoom_ = std::clamp(zoom, 0.35f, 2.5f); markVisualDirty(); }
    [[nodiscard]] float zoom() const noexcept { return zoom_; }
    void resetView() noexcept { pan_ = {40.0f, 40.0f}; zoom_ = 1.0f; markVisualDirty(); }
    void fitToContent();

    [[nodiscard]] Vec2F worldToScreen(Vec2F w) const noexcept;
    [[nodiscard]] Vec2F screenToWorld(Vec2F s) const noexcept;

    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<uint64_t> onNodeSelected;
    Signal<uint64_t> onNodeDoubleClicked;
    Signal<uint64_t> onEdgeSelected;
    Signal<uint64_t, Vec2F> onNodeMoved;
    Signal<uint64_t, Vec2F, Vec2F> onNodeMoveCommitted; // (id, old_pos, new_pos)
    Signal<uint64_t, std::string, uint64_t, std::string> onConnectionRequested; // (srcNode, srcPort, dstNode, dstPort)
    Signal<uint64_t, uint64_t> onDeleteRequested; // (selected_node_id, selected_edge_id)
    Signal<uint64_t, Vec2F> onContextMenuRequested; // (hit_node_id_or_0, world_pos)

private:
    struct PortHit {
        uint64_t node_id{0};
        std::string port_id;
        bool is_output{false};
        GraphPortKind kind{GraphPortKind::Audio};
        Vec2F screen_pos{};
    };

    [[nodiscard]] RectF nodeScreenRect(const GraphNodeDesc& n) const noexcept;
    [[nodiscard]] Vec2F portScreenPos(const GraphNodeDesc& n, size_t idx, bool is_output) const noexcept;
    [[nodiscard]] std::optional<Vec2F> findPortScreenPos(uint64_t node_id, std::string_view port_id, bool is_output) const noexcept;
    [[nodiscard]] std::optional<PortHit> hitPort(Vec2F screen_pos) const noexcept;
    [[nodiscard]] uint64_t hitEdge(Vec2F screen_pos) const noexcept;
    [[nodiscard]] static Color portColor(GraphPortKind kind, const ThemeTokens& theme) noexcept;

    std::vector<GraphNodeDesc> nodes_;
    std::vector<GraphEdgeDesc> edges_;

    Vec2F pan_{40.0f, 40.0f};
    float zoom_{1.0f};

    bool panning_{false};
    Vec2F pan_drag_start_{};
    Vec2F pan_origin_{};

    bool marquee_selecting_{false};
    Vec2F marquee_start_{};
    Vec2F marquee_end_{};

    uint64_t dragging_node_id_{0};
    Vec2F node_drag_offset_world_{};
    std::vector<std::pair<uint64_t, Vec2F>> multi_drag_starts_;

    std::optional<PortHit> cable_src_;
    Vec2F cable_pointer_screen_{};
    uint64_t hovered_node_id_{0};

    uint64_t last_click_node_id_{0};
    double last_click_time_s_{0.0};
    Vec2F last_click_pos_{};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
