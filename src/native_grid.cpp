#include "connection_orders.hpp"
#include "native_canvas.hpp"
#include "native_transformer.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace mbf::native {
namespace {
constexpr wchar_t changeFailed[] = L"Change failed. Check the loader log.";
void popup(Canvas& c, WindowState& state, const Controls& ui, const grid::View& model, const grid::Cell& cell,
           float x, float middle) {
    const float s = c.scale;
    const auto remove = [&] {
        // The native popup cannot scroll. Show the complete summary before removal.
        const bool ok = !model.connection && !cell.installed->effectSummary.empty()
                            ? open_installer(ui.host, model, cell.index, true)
                            : module_change(model, cell.index, {});
        state.error = ok ? nullptr : changeFailed;
        state.selected = -1;
    };
    const auto y = middle - 63 * s;
    c.panel(x, y, 440, 126);
    const bool kept = !cell.keep.empty();
    const bool swappable = !cell.choices.empty();
    // While the building has an order, the removal waits.
    const bool ordered = !model.queue.empty();
    const auto& name = cell.installed->name;
    c.text(x + 14 * s, y + 10 * s,
           swappable ? name
           : kept    ? L"Cannot remove " + name
                     : L"Remove " + name + L"?",
           0xff990000);
    // A long name goes on a second line, to stay in the panel.
    if (kept && cell.keep.size() > 22) {
        c.text(x + 102 * s, y + 30 * s, L"Required by");
        c.text(x + 102 * s, y + 49 * s, cell.keep);
    } else {
        // A placeholder has no waste recipe.
        c.text(x + 102 * s, y + 40 * s,
               kept                          ? L"Required by " + cell.keep
               : model.connection            ? cell.installed->reason
               : cell.installed->placeholder ? L"No refund. It cannot return."
                                             : removal_label(*cell.installed));
    }
    c.icon(x + 14 * s, y + 51 * s, *cell.installed, 5 * s);
    // Approximate label widths in unscaled native font units.
    const std::wstring last = kept ? L"Close" : L"Cancel";
    const float lastWidth = kept ? 52.F : 62.F;
    const bool removable = !kept && !ordered && (!model.connection || cell.installed->available);
    if (!swappable) {
        if (removable && c.button(x + 102 * s, y + 70 * s, 148, L"Remove", 74))
            remove();
        if (c.button(x + 268 * s, y + 70 * s, 156, last, lastWidth))
            state.selected = -1;
        return;
    }
    // Three buttons of 108 units.
    if (c.button(x + 90 * s, y + 70 * s, 108, L"Replace", 76)) {
        state.error = open_installer(ui.host, model, cell.index) ? nullptr : changeFailed;
        state.selected = -1;
    }
    if (removable && c.button(x + 204 * s, y + 70 * s, 108, L"Remove", 74))
        remove();
    if (c.button(x + 318 * s, y + 70 * s, 108, last, lastWidth))
        state.selected = -1;
}
void cancel_popup(Canvas& c, WindowState& state, const Controls& ui, const grid::Site& site,
                  const grid::Queued& order, float x, float middle) {
    const float s = c.scale;
    const auto y = middle - 63 * s;
    c.panel(x, y, 440, 126);
    c.text(x + 14 * s, y + 10 * s, L"Cancel the order for " + order.name + L"?", 0xff990000);
    c.text(x + 102 * s, y + 40 * s, L"Nothing is paid.");
    grid::Part part{};
    part.id = order.module;
    part.pixels = order.pixels;
    if (part.pixels.size() == 120)
        c.icon(x + 14 * s, y + 51 * s, part, 5 * s);
    // Approximate label widths in unscaled native font units.
    if (c.button(x + 102 * s, y + 70 * s, 148, L"Cancel order", 112)) {
        if (connections::cancel(site, order.generation, order.connection)) {
            if (ui.host)
                ui.host->log("MBF installation cancelled place=%u module=%ls%ls%ls", order.place,
                             order.name.c_str(), order.previous.empty() ? L"" : L" replaces=",
                             order.previous.c_str());
        } else
            state.error = changeFailed;
        state.cancel = 0;
    }
    if (c.button(x + 268 * s, y + 70 * s, 156, L"Keep", 44))
        state.cancel = 0;
}
// The queue entry of this view that covers a cell, or null.
const grid::Queued* order_at(const grid::View& model, unsigned cell) {
    for (const auto& order : model.queue)
        if (order.slot >= 0 && cell >= static_cast<unsigned>(order.slot) &&
            cell - static_cast<unsigned>(order.slot) < order.slots)
            return &order;
    return nullptr;
}
std::wstring queue_text(const grid::View& model) {
    std::wstring head;
    size_t waiting{};
    const grid::Queued* started = nullptr;
    for (const auto& order : model.queue)
        if (order.queued)
            ++waiting;
        else
            started = &order;
    std::wstring tail;
    if (waiting)
        tail = std::to_wstring(waiting) + L" waiting.";
    if (started) {
        head = L"Installing " + started->name + L".";
        // The line holds about 56 characters at the width of the grid.
        const auto swap = L"Replacing " + started->previous + L" with " + started->name + L".";
        if (!started->previous.empty() && swap.size() + (tail.empty() ? 0 : tail.size() + 1) <= 56)
            head = swap;
    }
    if (!tail.empty())
        head += (head.empty() ? L"" : L" ") + tail;
    return head;
}

struct Label {
    float x, y;
    std::wstring text;
    unsigned color = 0xff990000;
};
struct Layout {
    std::vector<Label> labels;
    const grid::Part* tip{};
    float tipY{};
    const GridPane* modal{};
    const grid::Cell* selection{};
    const grid::Queued* cancelled{};
};

void draw_cells(Canvas& c, Layout& layout, const GridPane& pane, float x, float& y) {
    const auto& ui = c.ui;
    const auto& model = *pane.model;
    auto& state = pane.state;
    const auto s = c.scale;
    const bool modal = layout.modal != nullptr;
    const bool interactive = !model.blocked && !modal && !model.pending && !installer_open();
    const auto cancel_icon = [&](const grid::Queued& order, float left, float top) {
        c.texture(0xb508);
        if (c.click(c.rect(left, top, 28 * s, 28 * s, {1, 1, 1, 0.9F}, interactive))) {
            state.cancel = order.generation;
            state.cancelConnection = order.connection;
            state.error = nullptr;
        }
    };
    std::vector<const grid::Queued*> visible;
    // The overlay of the started order has a separate flag.
    const bool orderClick =
        ui.building && !modal && !installer_open() && can_open_order_window(c.context, c.window, ui.building);
    for (const auto& g : model.groups) {
        const auto free =
            std::count_if(g.cells.begin(), g.cells.end(), [](const auto& cell) { return !cell.serial; });
        layout.labels.push_back({x, y,
                                 g.name + L"    " + std::to_wstring(free) + L" of " +
                                     std::to_wstring(g.cells.size()) + L" slots free"});
        y += 26 * s;
        unsigned col = 0;
        for (const auto& cell : g.cells) {
            const auto left = x + static_cast<float>(col) * 140 * s;
            // An installed module shows an order only for its replacement.
            const auto* found = order_at(model, cell.index);
            const auto* order = !cell.installed || (found && !found->previous.empty()) ? found : nullptr;
            const bool started = order && !order->queued;
            c.texture(0xb058);
            const auto over = c.rect(left, y, 132 * s, 66 * s, {1, 1, 1, 0.85F},
                                     order ? started && orderClick : interactive);
            bool open = false;
            if (cell.installed && !order) {
                c.icon(left + 34 * s, y + 8 * s, *cell.installed, 5 * s);
                c.texture(0xb508);
                // Removal waits for the queue. A replacement can join it.
                const bool clickable = interactive && (model.queue.empty() || !cell.choices.empty());
                open = c.click(c.rect(left + 104 * s, y, 28 * s, 28 * s, {1, 1, 1, 0.9F}, clickable));
                // The card of a module opens the same popup. The connection view has only the icon.
                if (!model.connection && clickable)
                    open = c.click(over) || open;
                if (over) {
                    layout.tip = cell.installed.get();
                    layout.tipY = y;
                    hover_spot(ui.host, model, cell.index);
                }
            } else if (order) {
                if (order->pixels.size() == 120) {
                    grid::Part ordered{};
                    ordered.id = order->module;
                    ordered.pixels = order->pixels;
                    c.icon(left + 34 * s, y + 8 * s, ordered, 5 * s);
                }
                c.texture(0xb078);
                c.rect(left, y, 132 * s, 66 * s, {0.1F, 0.08F, 0.06F, over && started ? 0.3F : 0.55F});
                c.panel(left + 4 * s, y + 40 * s, 124, 24);
                // Approximate label widths in unscaled native font units.
                const float width = started ? 112.F : 90.F;
                layout.labels.push_back(
                    {left + (132 - width) * s / 2, y + 41 * s,
                     started ? L"In progress" : L"Queued " + std::to_wstring(order->place)});
                if (started) {
                    if (over)
                        order_window_tooltip(c.context);
                    if (c.click(over))
                        open_order_window(c.context, c.window, ui.building);
                } else {
                    visible.push_back(order);
                    cancel_icon(*order, left + 104 * s, y);
                }
            } else if (!model.connection || !cell.choices.empty()) {
                c.texture(0xb500);
                open =
                    c.click(c.rect(left + 49 * s, y + 16 * s, 34 * s, 34 * s, {1, 1, 1, 0.85F}, interactive));
            }
            if (open) {
                if (cell.installed) {
                    state.selected = static_cast<int>(cell.index);
                    state.error = nullptr;
                } else {
                    state.error = open_installer(ui.host, model, cell.index) ? nullptr : changeFailed;
                }
            }
            if (++col == 4) {
                col = 0;
                y += 72 * s;
            }
        }
        if (col)
            y += 72 * s;
    }
    // A provider can hide every cell. Each pane draws only its own waiting orders.
    for (const auto& order : model.queue) {
        if (!order.queued || order.connection != model.connection ||
            std::find(visible.begin(), visible.end(), &order) != visible.end())
            continue;
        const auto slot = order.slot < 0 ? L"Slot" : L"Slot " + std::to_wstring(order.slot + 1);
        layout.labels.push_back({x, y + 3 * s,
                                 L"Queued " + std::to_wstring(order.place) + L"    " + order.name + L"    " +
                                     slot + L" unavailable"});
        cancel_icon(order, x + 524 * s, y);
        y += 34 * s;
    }
    if (state.selected >= 0 || state.cancel)
        layout.tip = nullptr;
    if (!model.spotStatus.empty()) {
        y += 8 * s;
        for (const auto& line : model.spotStatus) {
            layout.labels.push_back({x, y, L"Spots    " + line, 0xff25201c});
            y += 26 * s;
        }
    }
}

void prepare(Canvas& c, Layout& layout, const GridPane& pane, float x, float& y) {
    const auto& model = *pane.model;
    auto& state = pane.state;
    const auto s = c.scale;
    if (model.reason == grid::Block::waiting) {
        c.text(x, y, L"Waiting for building IDs.", 0xff990000);
        y += 54 * s;
        return;
    }
    if (model.reason == grid::Block::timeout) {
        const auto session = retry_session();
        c.text(x, y, L"Building IDs are unavailable.", 0xff990000);
        if (session && c.button(x + 352 * s, y, 150, L"Retry load", 110))
            request_inventory_retry(session);
        y += 54 * s;
        return;
    }
    if (model.reason == grid::Block::recovery) {
        state.selected = -1;
        state.cancel = 0;
        c.text(x, y, L"Read-only recovery. Work and saves stopped.", 0xff990000);
        c.text(x, y + 26 * s, L"Restore the complete save and check the loader log.");
        y += 54 * s;
        return;
    }
    if (model.blocked) {
        if (const auto session = unmarked_session()) {
            const bool confirm = state.confirmSession == session;
            c.text(x, y, L"No inventory files. Restore a backup if you used modules.", 0xff990000);
            if (confirm) {
                c.text(x, y + 26 * s, L"Use defaults for all buildings?");
                c.text(x, y + 52 * s, L"Previous modules, wear and orders will be unavailable.");
                c.text(x, y + 78 * s, L"The next folder save will write the new module data.");
                if (c.button(x + 316 * s, y + 26 * s, 112, L"Confirm", 76)) {
                    state.confirmSession = 0;
                    initialize_unmarked(session);
                }
                if (c.button(x + 440 * s, y + 26 * s, 98, L"Cancel", 62))
                    state.confirmSession = 0;
            } else if (c.button(x, y + 26 * s, 248, L"First use in this republic", 210))
                state.confirmSession = session;
            y += (confirm ? 112.F : 68.F) * s;
            return;
        }
        const auto message =
            model.connection ? (model.reason == grid::Block::unavailable ? L"Connections unavailable."
                                                                         : L"Cannot verify the connections.")
            : model.reason == grid::Block::snapshot    ? L"Inventory does not match this save."
            : model.reason == grid::Block::building    ? L"Building or equipment check failed."
            : model.reason == grid::Block::format      ? L"Incompatible save format. Use the matching DLL."
            : model.reason == grid::Block::interrupted ? L"Save interrupted. Restore a complete folder."
            : model.reason == grid::Block::file        ? L"Inventory files damaged or unavailable."
                                                       : L"Inventory unavailable.";
        c.text(x, y, message, 0xff990000);
        if (const auto rejected = rejected_session()) {
            if (c.button(x, y + 24 * s, 248, L"Review module data", 210))
                show_recovery(rejected);
        } else
            c.text(x, y + 26 * s,
                   model.reason == grid::Block::snapshot ? L"Load a matching save or start a new republic."
                                                         : L"Check the loader log for details.");
        y += 54 * s;
        return;
    }
    if (state.revision != model.revision || (c.window[0x20] && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) {
        state.selected = -1;
        state.cancel = 0;
        state.revision = model.revision;
        state.error = nullptr;
    }
    const grid::Cell* selection = nullptr;
    for (const auto& g : model.groups)
        for (const auto& cell : g.cells)
            if (static_cast<int>(cell.index) == state.selected)
                selection = &cell;
    // The popup stays on the same order. It closes if the order is gone or has started.
    const grid::Queued* cancelled = nullptr;
    for (const auto& order : model.queue)
        if (order.queued && order.generation == state.cancel && order.connection == state.cancelConnection)
            cancelled = &order;
    if (!cancelled)
        state.cancel = 0;
    if ((selection || cancelled) && !model.pending) {
        layout.modal = &pane;
        layout.selection = selection;
        layout.cancelled = cancelled;
    }
    const auto* message = model.pending ? L"Waiting for the simulation" : state.error;
    if (message) {
        c.text(x, y, message, 0xff990000);
        y += 26 * s;
    }
}
} // namespace

void draw_grid(const Controls& ui, void* context, Byte* window, std::initializer_list<GridPane> panes,
               float x, float& y, float s) {
    Canvas c{ui, static_cast<Byte*>(context), window, s, window[0x20] && ui.base[0xa9ef51] != 0};
    Layout layout;
    const auto ready = [](const GridPane& pane) {
        return pane.model && !pane.model->blocked && pane.model->reason != grid::Block::waiting;
    };
    // Module and connection slots have separate indices but share one building queue.
    const grid::View* queued = nullptr;
    for (const auto& pane : panes) {
        if (pane.model)
            prepare(c, layout, pane, x, y);
        if (ready(pane) && !pane.model->queue.empty())
            queued = pane.model;
    }
    if (queued) {
        c.text(x, y, queue_text(*queued), 0xff990000);
        y += 26 * s;
        if (ui.status) {
            c.text(x, y, ui.status, 0xff990000);
            y += 26 * s;
        }
    }
    // Reserve room for a tooltip once, across all rows. Hover and clicks must not move the slots.
    const float top = y;
    for (const auto& pane : panes)
        if (ready(pane) || (pane.model && pane.model->reason == grid::Block::recovery))
            draw_cells(c, layout, pane, x, y);
    if (y == top)
        return;
    y = (std::max)(y, top + 196 * s);
    if (layout.modal) {
        const auto& model = *layout.modal->model;
        auto& state = layout.modal->state;
        if (layout.cancelled) {
            cancel_popup(c, state, ui, model.site, *layout.cancelled, x + 54 * s, (top + y) / 2);
        } else if (layout.selection->installed) {
            hover_spot(ui.host, model, layout.selection->index);
            popup(c, state, ui, model, *layout.selection, x + 54 * s, (top + y) / 2);
        }
        return;
    }
    const auto* tip = layout.tip;
    const auto card = layout.tipY - top >= 86 * s ? layout.tipY - 86 * s : layout.tipY + 70 * s;
    // The game can flush text after sprites. Never submit labels under a card.
    for (const auto& label : layout.labels) {
        if (tip && label.y + 26 * s > card && label.y < card + 82 * s)
            continue;
        c.text(label.x, label.y, label.text, label.color);
    }
    if (tip) {
        c.panel(x, card, 548, 82);
        c.text(x + 10 * s, card + 5 * s, tip->name, 0xff990000);
        auto split = tip->details.size();
        if (split > 42) {
            split = tip->details.rfind(L' ', 42);
            if (split == std::wstring::npos || split < 18)
                split = 42;
            c.text(x + 10 * s, card + 53 * s, tip->details.substr(split));
        }
        c.text(x + 10 * s, card + 29 * s, tip->details.substr(0, split));
    }
}
} // namespace mbf::native
