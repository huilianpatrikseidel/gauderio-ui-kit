#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/widgets/overlays/overlay_widgets.hpp"

#include <algorithm>
#include <cmath>

namespace gauderio::ui {

EmptyState::EmptyState(ApplicationContext* ctx) : Container(ctx) {
    setVariant(ContainerVariant::Transparent);
    style().flex_grow = 1.0f;
    style().direction = FlexDirection::Column;
    style().justify_content = JustifyContent::Center;
    style().align_items = AlignItems::Center;
    style().padding = Insets::all(24.0f);

    card_ = emplaceChild<Container>(ctx);
    card_->setVariant(ContainerVariant::Surface);
    card_->setShapeRadius(ShapeRadius::Card);
    card_->style().width = card_width_;
    card_->style().padding = {34.0f, 36.0f, 32.0f, 36.0f};
    card_->style().direction = FlexDirection::Column;
    card_->style().align_items = AlignItems::Center;
    card_->style().gap = 12.0f;

    icon_ = card_->emplaceChild<Icon>("folder", 42.0f, ctx);
    icon_->style().margin = {0.0f, 0.0f, 4.0f, 0.0f};
    syncAccentTint();

    title_lbl_ = card_->emplaceChild<Label>("", ctx);
    title_lbl_->setFontSize(18.0f);
    title_lbl_->setFontWeight(600);
    title_lbl_->setAlign(TextAlignH::Center);
    title_lbl_->style().width = innerContentWidth();
    title_lbl_->style().height = 28.0f;

    desc_lbl_ = card_->emplaceChild<Label>("", ctx);
    desc_lbl_->setFontSize(13.0f);
    desc_lbl_->setMuted(true);
    desc_lbl_->setWordWrap(true);
    desc_lbl_->setAlign(TextAlignH::Center);
    desc_lbl_->style().width = innerContentWidth();
    desc_lbl_->setVisible(false);

    actions_row_ = card_->emplaceChild<Widget>(ctx);
    actions_row_->style().direction = FlexDirection::Row;
    actions_row_->style().justify_content = JustifyContent::Center;
    actions_row_->style().align_items = AlignItems::Center;
    actions_row_->style().flex_wrap = FlexWrap::Wrap;
    actions_row_->style().gap = 10.0f;
    actions_row_->style().margin = {8.0f, 0.0f, 0.0f, 0.0f};
    actions_row_->setVisible(false);

    recent_host_ = card_->emplaceChild<Widget>(ctx);
    recent_host_->style().width = innerContentWidth();
    recent_host_->style().direction = FlexDirection::Column;
    recent_host_->style().align_items = AlignItems::Stretch;
    recent_host_->style().gap = 6.0f;
    recent_host_->style().margin = {10.0f, 0.0f, 0.0f, 0.0f};
    recent_host_->setVisible(false);

    if (ctx_) {
        auto weak = weakSelf();
        const auto cid = ctx_->theme().onThemeChanged.connect([weak](const ThemeTokens&) {
            if (auto* self = static_cast<EmptyState*>(weak.get())) {
                self->syncAccentTint();
                self->markVisualDirty();
            }
        });
        theme_conn_ = ScopedConnection([ctx = ctx_, cid]() {
            ctx->theme().onThemeChanged.disconnect(cid);
        });
    }
}

float EmptyState::innerContentWidth() const noexcept {
    return std::max(180.0f, card_width_ - 72.0f);
}

void EmptyState::syncWidths() {
    if (card_) card_->style().width = card_width_;
    const float iw = innerContentWidth();
    if (title_lbl_) title_lbl_->style().width = iw;
    if (desc_lbl_) desc_lbl_->style().width = iw;
    if (recent_host_) recent_host_->style().width = iw;
    markLayoutDirty();
    markVisualDirty();
}

void EmptyState::syncAccentTint() {
    if (!icon_) return;
    const Color accent = ctx_ ? ctx_->tokens().color.accent.primary : Color::fromHex("#2B64EB");
    icon_->setTint(accent);
}

void EmptyState::setIcon(std::string icon_name, float size_dp) {
    if (!icon_) return;
    const bool show = !icon_name.empty();
    icon_->setVisible(show);
    if (show) {
        const float sz = std::max(16.0f, size_dp);
        icon_->setIconName(std::move(icon_name));
        icon_->style().width = sz;
        icon_->style().height = sz;
        syncAccentTint();
    }
    markLayoutDirty();
    markVisualDirty();
}

void EmptyState::setTitle(std::string title) {
    if (!title_lbl_) return;
    title_lbl_->setVisible(!title.empty());
    title_lbl_->setText(std::move(title));
    markLayoutDirty();
    markVisualDirty();
}

const std::string& EmptyState::title() const noexcept {
    static const std::string kEmpty;
    return title_lbl_ ? title_lbl_->text() : kEmpty;
}

void EmptyState::setDescription(std::string description) {
    if (!desc_lbl_) return;
    const bool show = !description.empty();
    desc_lbl_->setVisible(show);
    desc_lbl_->setText(std::move(description));
    markLayoutDirty();
    markVisualDirty();
}

const std::string& EmptyState::description() const noexcept {
    static const std::string kEmpty;
    return desc_lbl_ ? desc_lbl_->text() : kEmpty;
}

void EmptyState::setCardWidth(float width_dp) {
    card_width_ = std::clamp(width_dp, 280.0f, 920.0f);
    syncWidths();
    if (has_recent_section_) rebuildRecent();
}

void EmptyState::setActions(std::vector<EmptyStateAction> actions) {
    actions_ = std::move(actions);
    rebuildActions();
}

Button* EmptyState::actionButton(size_t index) const noexcept {
    return (index < action_buttons_.size()) ? action_buttons_[index] : nullptr;
}

void EmptyState::rebuildActions() {
    if (!actions_row_) return;
    actions_row_->clearChildren();
    action_buttons_.clear();

    if (actions_.empty()) {
        actions_row_->setVisible(false);
        markLayoutDirty();
        markVisualDirty();
        return;
    }

    actions_row_->setVisible(true);
    const auto& typ = ctx_ ? ctx_->tokens().typography : TypographyTokens{};

    for (size_t i = 0; i < actions_.size(); ++i) {
        const auto& act = actions_[i];
        auto* btn = actions_row_->emplaceChild<Button>(act.label, act.variant, ctx_);
        if (!act.leading_icon.empty()) {
            btn->setLeadingIcon(act.leading_icon);
        }
        const int weight = (act.variant == ButtonVariant::Primary || act.variant == ButtonVariant::Danger)
                               ? typ.weight_semibold
                               : typ.weight_medium;
        const float text_w = measureLayoutTextWidth(ctx_, act.label, FontFamilyKind::UiSans, typ.size_sm, weight);
        const float icon_w = act.leading_icon.empty() ? 0.0f : 20.0f;
        const float desired_w = std::ceil(text_w + icon_w + 36.0f);
        btn->style().width = std::max({144.0f, act.min_width, desired_w});

        const std::string action_id = act.id;
        const auto cb = act.on_click;
        btn->onClick.connect([this, action_id, cb]() {
            const auto weak = weakSelf();
            if (cb) cb();
            if (weak.get()) {
                onActionTriggered.emit(action_id);
            }
        });
        action_buttons_.push_back(btn);
    }

    markLayoutDirty();
    markVisualDirty();
}

void EmptyState::setRecentSection(std::string heading,
                                  std::vector<EmptyStateRecentItem> items,
                                  std::string empty_placeholder) {
    has_recent_section_ = true;
    recent_heading_ = std::move(heading);
    recent_items_ = std::move(items);
    recent_empty_placeholder_ = std::move(empty_placeholder);
    rebuildRecent();
}

void EmptyState::clearRecentSection() {
    has_recent_section_ = false;
    recent_heading_.clear();
    recent_items_.clear();
    recent_empty_placeholder_.clear();
    if (recent_host_) {
        recent_host_->clearChildren();
        recent_host_->setVisible(false);
    }
    markLayoutDirty();
    markVisualDirty();
}

void EmptyState::rebuildRecent() {
    if (!recent_host_) return;
    recent_host_->clearChildren();

    if (!has_recent_section_ || (recent_items_.empty() && recent_empty_placeholder_.empty())) {
        recent_host_->setVisible(false);
        markLayoutDirty();
        markVisualDirty();
        return;
    }

    recent_host_->setVisible(true);
    const float iw = innerContentWidth();
    recent_host_->style().width = iw;

    auto* div = recent_host_->emplaceChild<Divider>(false, ctx_);
    div->style().margin = {0.0f, 0.0f, 4.0f, 0.0f};

    if (!recent_heading_.empty()) {
        auto* hdr = recent_host_->emplaceChild<Label>(recent_heading_, ctx_);
        hdr->setRole(TextRole::FieldLabel);
        hdr->setAlign(TextAlignH::Center);
        hdr->style().width = iw;
        hdr->style().margin = {0.0f, 0.0f, 2.0f, 0.0f};
    }

    if (recent_items_.empty()) {
        auto* empty_lbl = recent_host_->emplaceChild<Label>(recent_empty_placeholder_, ctx_);
        empty_lbl->setRole(TextRole::Caption);
        empty_lbl->setMuted(true);
        empty_lbl->setAlign(TextAlignH::Center);
        empty_lbl->style().width = iw;
    } else {
        const auto& typ = ctx_ ? ctx_->tokens().typography : TypographyTokens{};
        const size_t limit = std::min<size_t>(recent_items_.size(), 5);
        for (size_t i = 0; i < limit; ++i) {
            const auto& item = recent_items_[i];
            const std::string display = elideLayoutTextMiddle(
                ctx_, item.label, std::max(140.0f, iw - 48.0f), FontFamilyKind::UiSans, typ.size_sm, typ.weight_medium);
            auto* row_btn = recent_host_->emplaceChild<Button>(display, ButtonVariant::Ghost, ctx_);
            if (!item.leading_icon.empty()) {
                row_btn->setLeadingIcon(item.leading_icon);
            }
            row_btn->setTooltipText(item.tooltip.empty() ? item.label : item.tooltip);
            row_btn->style().width = iw;

            const std::string item_id = item.id.empty() ? item.label : item.id;
            const auto cb = item.on_click;
            row_btn->onClick.connect([this, i, item_id, cb]() {
                const auto weak = weakSelf();
                if (cb) cb();
                if (weak.get()) {
                    onRecentItemClicked.emit(i, item_id);
                }
            });
        }
    }

    markLayoutDirty();
    markVisualDirty();
}

} // namespace gauderio::ui
