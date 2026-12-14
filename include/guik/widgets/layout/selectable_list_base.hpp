#pragma once

#include <cstdint>
#include <unordered_set>
#include <vector>

#include "guik/core/primitives/widget.hpp"

namespace gauderio::ui {

/// Shared virtualized row-list base providing unified hover, hit-testing,
/// keyboard navigation (Up/Down/PageUp/PageDown/Home/End/Primary+A), and
/// single or multi-selection (Shift+Click, Primary+Click) for DataTable,
/// Listbox, and TreeView.
class SelectableListBase : public VirtualScrollView {
public:
    explicit SelectableListBase(ApplicationContext* ctx = nullptr);

    void setMultiSelectEnabled(bool enabled) noexcept { multi_select_ = enabled; markVisualDirty(); }
    [[nodiscard]] bool multiSelectEnabled() const noexcept { return multi_select_; }

    void setSelectedIds(std::vector<RowId> ids, RowId primary_id = 0, bool emit_signal = false);
    void selectAll(bool emit_signal = true);
    void clearSelection(bool emit_signal = true);

    [[nodiscard]] RowId selectedId() const noexcept { return selected_id_; }
    [[nodiscard]] const std::vector<RowId>& selectedIds() const noexcept { return selected_ids_; }
    [[nodiscard]] bool isRowSelected(RowId id) const noexcept {
        return id != 0 && selected_id_set_.contains(id);
    }

    [[nodiscard]] bool isFocusable() const noexcept override { return true; }
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;

    Signal<const std::vector<RowId>&> onMultiSelectionChanged;

protected:
    void configureListMetrics(float top_inset, float row_height, size_t count);
    [[nodiscard]] int64_t rowIndexAtPoint(Vec2F pos) const noexcept;
    void ensureRowVisible(size_t idx);
    void pruneSelectionToCurrentItems();
    void applyRowSelection(std::vector<RowId> ids, RowId primary_id, bool emit_signal);

    static void drawRowHighlight(DrawList& dl, const ThemeTokens& theme, RectF rect,
                                 bool selected, bool primary, bool hovered, bool odd_stripe,
                                 bool rounded_bar = false);

    [[nodiscard]] virtual RowId rowIdAtIndex(size_t idx) const { return static_cast<RowId>(idx + 1); }
    [[nodiscard]] virtual int64_t indexOfRowId(RowId id) const;
    virtual void onPrimaryRowChanged(RowId /*id*/, int64_t /*idx*/) {}

    float list_top_inset_{0.0f};
    float list_row_height_{28.0f};
    bool multi_select_{false};
    RowId selected_id_{0};
    RowId anchor_id_{0};
    std::vector<RowId> selected_ids_;
    std::unordered_set<RowId> selected_id_set_;
    int64_t hovered_row_idx_{-1};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
