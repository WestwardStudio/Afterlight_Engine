// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_internal.h"

#include "editor.h"
#include "editor_host.h"
#include "plugin_host_context.h"
#include "plugin_services_editor.h"
#include "prism/EngineView.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AE::PluginServices {

namespace {

/// One view a plugin made: the widget, its studio world and what to draw in it.
struct ViewRec final {
    std::weak_ptr<prism::EngineView> widget;
    Editor::Editor::StudioPreviewSession session;
    std::vector<Editor::Editor::ViewportBone> bones;
    std::vector<Editor::Editor::ViewportPreviewLine> lines;
    Alive alive;
};

std::vector<std::shared_ptr<ViewRec>>& Views() {
    static std::vector<std::shared_ptr<ViewRec>> views;
    return views;
}

std::shared_ptr<ViewRec> RecOf(const prism::Ref<prism::Widget>& widget) {
    for (const auto& view : Views()) {
        if (view->widget.lock() == widget) {
            return view;
        }
    }
    return nullptr;
}

AeWidget CreateView(const AeHost* host) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || context->IsShuttingDown() || !context->HasCapability(AE_CAPABILITY_EDITOR_VIEWPORT) ||
        BoundEditor() == nullptr) {
        return 0U;
    }
    auto widget = std::make_shared<prism::EngineView>();
    // The editor draws its render target into the view's hole.
    widget->mode = prism::EngineView::Mode::Hole;
    widget->onInput = [](const prism::EngineInput&) {};
    const AeWidget handle = AdoptWidget(host, widget, kExternalWidgetKind);
    if (handle == 0U) {
        return 0U;
    }
    auto rec = std::make_shared<ViewRec>();
    rec->widget = widget;
    rec->alive = PluginAlive(host);
    Views().push_back(rec);
    return handle;
}

std::shared_ptr<ViewRec> ViewOf(const AeHost* host, const AeWidget handle) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || !context->HasCapability(AE_CAPABILITY_EDITOR_VIEWPORT)) {
        return nullptr;
    }
    return RecOf(WidgetOfHandle(handle));
}

AeResult SetBones(const AeHost* host, const AeWidget handle, const AeViewBone* bones, const std::uint32_t count) {
    const auto view = ViewOf(host, handle);
    if (!view) {
        return AE_ERR_NOT_FOUND;
    }
    if (bones == nullptr && count > 0U) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    view->bones.clear();
    view->bones.reserve(count);
    for (std::uint32_t i = 0U; i < count; ++i) {
        Editor::Editor::ViewportBone bone;
        bone.head = {bones[i].head[0], bones[i].head[1], bones[i].head[2]};
        bone.tail = {bones[i].tail[0], bones[i].tail[1], bones[i].tail[2]};
        bone.hasColour = bones[i].hasColor != 0;
        bone.colour = {bones[i].color[0], bones[i].color[1], bones[i].color[2]};
        view->bones.push_back(bone);
    }
    return AE_OK;
}

AeResult Frame(const AeHost* host, const AeWidget handle, const float* focus, const float radius) {
    const auto view = ViewOf(host, handle);
    if (!view) {
        return AE_ERR_NOT_FOUND;
    }
    if (focus == nullptr || !std::isfinite(radius) || radius <= 0.0F) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    view->session.focus = {focus[0], focus[1], focus[2]};
    view->session.radius = radius;
    view->session.frameRequested = true;
    return AE_OK;
}

AeResult SetLines(const AeHost* host, const AeWidget handle, const AeViewLine* lines, const std::uint32_t count) {
    const auto view = ViewOf(host, handle);
    if (!view) {
        return AE_ERR_NOT_FOUND;
    }
    if ((lines == nullptr && count != 0U) || count > 16384U) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const auto finite = [](const float (&v)[3]) {
        return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
    };
    std::vector<Editor::Editor::ViewportPreviewLine> next;
    next.reserve(count);
    for (std::uint32_t i = 0U; i < count; ++i) {
        const auto& l = lines[i];
        if (!finite(l.from) || !finite(l.to) || !finite(l.color) || !std::isfinite(l.width) || l.width <= 0.0F) {
            return AE_ERR_INVALID_ARGUMENT;
        }
        next.push_back({{l.from[0], l.from[1], l.from[2]}, {l.to[0], l.to[1], l.to[2]},
                        {std::clamp(l.color[0], 0.0F, 1.0F), std::clamp(l.color[1], 0.0F, 1.0F),
                         std::clamp(l.color[2], 0.0F, 1.0F)}, std::clamp(l.width, 1.0F, 12.0F)});
    }
    view->lines = std::move(next);
    return AE_OK;
}

const AeViewportService kTable{
    {static_cast<std::uint32_t>(sizeof(AeViewportService)), 2U},
    &CreateView,
    &SetBones,
    &Frame,
    &SetLines,
};

} // namespace

const AeViewportService* ViewportServiceTable() noexcept {
    return &kTable;
}

void CollectPluginViews(Editor::Editor& editor, Editor::EditorHost& host, const int window, const prism::Widget* root,
                        std::vector<Editor::EditorHost::ViewImage>& views) {
    // Views whose widget is gone, or whose plugin unloaded, close their world first.
    std::erase_if(Views(), [&editor](const std::shared_ptr<ViewRec>& view) {
        if (view->widget.expired() || !view->alive->load()) {
            editor.EndStudioPreview(view->session);
            return true;
        }
        return false;
    });
    for (const auto& view : Views()) {
        const auto widget = view->widget.lock();
        if (!widget || !widget->visible() || (root != nullptr && !widget->isDescendantOf(root))) {
            continue;
        }
        const prism::Rect rect = widget->rect();
        if (rect.w < 1.0F || rect.h < 1.0F) {
            continue;
        }
        const Editor::EditorViewportInput input = host.CaptureViewInput(window, rect);
        const float scale =
            std::isfinite(input.dpiScale) && input.dpiScale > 0.0F ? std::clamp(input.dpiScale, 0.25F, 8.0F) : 1.0F;
        Math::Vector2 used{0.0F, 0.0F};
        const std::uint64_t texture = editor.RenderStudioPreview(
            view->session, Math::Vector2{std::max(1.0F, std::floor(rect.w * scale)), std::max(1.0F, std::floor(rect.h * scale))},
            used, input, view->bones, view->lines);
        host.ApplyViewCursor(window, input);
        if (texture != 0U && used.x > 0.0F && used.y > 0.0F) {
            Editor::EditorHost::ViewImage image{};
            image.rect = prism::Rect{std::floor(rect.x), std::floor(rect.y), used.x / scale, used.y / scale};
            image.texture = static_cast<std::uint32_t>(texture);
            image.usedWidth = used.x;
            image.usedHeight = used.y;
            image.textureWidth = used.x;
            image.textureHeight = used.y;
            views.push_back(image);
        }
    }
}

} // namespace AE::PluginServices
