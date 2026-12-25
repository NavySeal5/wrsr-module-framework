#include "connection_orders.hpp"
#include "native_canvas.hpp"
#include "native_transformer.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace mbf::native {
namespace {
void popup(Canvas& c, WindowState& state, const Controls& ui, const grid::View& model, const grid::Cell& cell,
           float x, float middle) {
    const float s = c.scale;
    const auto act = [&](std::string_view id) {
        state.error = !module_change(model, cell.index, id);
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
    const bool test = model.power;
    // A long name goes on a second line, to stay in the panel.
    if (kept && cell.keep.size() > 22) {
        c.text(x + 102 * s, y + 30 * s, L"Required by");
        c.text(x + 102 * s, y + 49 * s, cell.keep);
    } else {
        // A placeholder has no waste recipe.
        c.text(x + 102 * s, y + 40 * s,
               kept                          ? L"Required by " + cell.keep
               : test                        ? cell.installed->reason
               : cell.installed->placeholder ? L"No refund. It cannot return."
                                             : removal_label(*cell.installed));
    }
    c.icon(x + 14 * s, y + 51 * s, *cell.installed, 5 * s);
    // Approximate label widths in unscaled native font units.
    const std::wstring last = kept ? L"Close" : L"Cancel";
    const float lastWidth = kept ? 52.F : 62.F;
    const bool removable = !kept && !ordered && (!test || cell.installed->available);
    if (!swappable) {
        if (removable && c.button(x + 102 * s, y + 70 * s, 148, L"Remove", 74))
            act({});
        if (c.button(x + 268 * s, y + 70 * s, 156, last, lastWidth))
            state.selected = -1;
        return;
    }
    // Three buttons of 108 units.
    if (c.button(x + 90 * s, y + 70 * s, 108, L"Replace", 76)) {
        state.error = !open_installer(ui.host, model, cell.index);
        state.selected = -1;
    }
    if (removable && c.button(x + 204 * s, y + 70 * s, 108, L"Remove", 74))
        act({});
    if (c.button(x + 318 * s, y + 70 * s, 108, last, lastWidth))
        state.selected = -1;
}
void cancel_popup(Canvas& c, WindowState& state, const Controls& ui, const grid::Queued& order, float x,
                  float middle) {
    const float s = c.scale;
    const auto y = middle - 63 * s;
    c.panel(x, y, 440, 126);
    c.text(x + 14 * s, y + 10 * s, L"Cancel the order for " + order.name + L"?", 0xff990000);
    c.text(x + 102 * s, y + 40 * s, L"Nothing is paid.");
    grid::Part part{};
    part.pixels = order.pixels;
    if (part.pixels.size() == 120)
        c.icon(x + 14 * s, y + 51 * s, part, 5 * s);
    // Approximate label widths in unscaled native font units.
    if (c.button(x + 102 * s, y + 70 * s, 148, L"Cancel order", 112)) {
        if (connections::cancel(ui.gridView->site, order.generation, order.connection)) {
            if (ui.host)
                ui.host->log("MBF installation cancelled place=%u module=%ls%ls%ls", order.place,
                             order.name.c_str(), order.previous.empty() ? L"" : L" replaces=",
                             order.previous.c_str());
        } else
            state.error = true;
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
} // namespace

void draw_grid(const Controls& ui, void* context, Byte* window, WindowState& state, float x, float& y,
               float s) {
    const auto& model = *ui.gridView;
    Canvas c{ui, static_cast<Byte*>(context), window, s, window[0x20] && ui.base[0xa9ef51] != 0};
    if (model.reason == grid::Block::waiting) {
        c.text(x, y, L"Waiting for building IDs.", 0xff990000);
        y += 54 * s;
        return;
    }
    if (model.blocked) {
        const auto message =
            model.power ? (model.reason == grid::Block::unavailable ? L"Connections unavailable."
                                                                    : L"Cannot verify the connections.")
            : model.reason == grid::Block::snapshot ? L"Inventory does not match this save."
            : model.reason == grid::Block::building ? L"Building or equipment check failed."
            : model.reason == grid::Block::file     ? L"Cannot verify the inventory files."
                                                    : L"Inventory unavailable.";
        c.text(x, y, message, 0xff990000);
        c.text(x, y + 26 * s,
               model.reason == grid::Block::snapshot ? L"Load a matching save or start a new republic."
                                                     : L"Check the loader log for details.");
        y += 54 * s;
        return;
    }
    if (state.revision != model.revision || (window[0x20] && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) {
        state.selected = -1;
        state.cancel = 0;
        state.revision = model.revision;
        state.error = false;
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
    if (state.error || model.pending) {
        c.text(x, y,
               model.pending ? L"Waiting for the simulation" : L"Change failed. Check bin space and log.",
               0xff990000);
        y += 26 * s;
    }
    if (!model.queue.empty()) {
        c.text(x, y, queue_text(model), 0xff990000);
        y += 26 * s;
        if (ui.status) {
            c.text(x, y, ui.status, 0xff990000);
            y += 26 * s;
        }
    }
    const auto top = y;
    const bool modal = (selection || cancelled) && !model.pending;
    const bool interactive = !modal && !model.pending && !installer_open();
    // The overlay of the started order has a separate flag.
    const bool orderClick =
        ui.building && !modal && !installer_open() && can_open_order_window(c.context, window, ui.building);
    // Overlay labels. They come after the loop, because a card can cover them.
    struct Label {
        float x, y;
        std::wstring text;
        float width;
    };
    std::vector<Label> labels;
    const grid::Part* tip = nullptr;
    float tipY{};
    for (const auto& g : model.groups) {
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
                if (!model.power && clickable)
                    open = c.click(over) || open;
                if (over) {
                    tip = cell.installed.get();
                    tipY = y;
                    hover_spot(ui.host, model, cell.index);
                }
            } else if (order) {
                if (order->pixels.size() == 120) {
                    grid::Part ordered{};
                    ordered.pixels = order->pixels;
                    c.icon(left + 34 * s, y + 8 * s, ordered, 5 * s);
                }
                c.texture(0xb078);
                c.rect(left, y, 132 * s, 66 * s, {0.1F, 0.08F, 0.06F, over && started ? 0.3F : 0.55F});
                c.panel(left + 4 * s, y + 40 * s, 124, 24);
                // Approximate label widths in unscaled native font units.
                labels.push_back({left, y + 41 * s,
                                  started ? L"In progress" : L"Queued " + std::to_wstring(order->place),
                                  started ? 112.F : 90.F});
                if (started) {
                    if (over)
                        order_window_tooltip(c.context);
                    if (c.click(over))
                        open_order_window(c.context, window, ui.building);
                } else {
                    c.texture(0xb508);
                    if (c.click(c.rect(left + 104 * s, y, 28 * s, 28 * s, {1, 1, 1, 0.9F}, interactive))) {
                        state.cancel = order->generation;
                        state.cancelConnection = order->connection;
                        state.error = false;
                    }
                }
            } else if (!model.power || !cell.choices.empty()) {
                // All connection types of this building can be disabled. Then there is no add button.
                c.texture(0xb500);
                open =
                    c.click(c.rect(left + 49 * s, y + 16 * s, 34 * s, 34 * s, {1, 1, 1, 0.85F}, interactive));
            }
            if (open) {
                if (cell.installed) {
                    state.selected = static_cast<int>(cell.index);
                    state.error = false;
                } else {
                    state.error = !open_installer(ui.host, model, cell.index);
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
    // Reserve the same bounds on all frames so the scrollbar cannot move the click target.
    const float statusTop = model.spotStatus.empty() ? y : y + 8 * s;
    y = (std::max)(statusTop + static_cast<float>(model.spotStatus.size()) * 26 * s, top + 196 * s);
    if (modal) {
        if (cancelled) {
            cancel_popup(c, state, ui, *cancelled, x + 54 * s, (top + y) / 2);
        } else if (selection->installed) {
            hover_spot(ui.host, model, selection->index);
            popup(c, state, ui, model, *selection, x + 54 * s, (top + y) / 2);
        }
        return;
    }
    const bool showTip = tip && state.selected < 0 && !state.cancel;
    if (!showTip)
        for (size_t row = 0; row < model.spotStatus.size(); ++row)
            c.text(x, statusTop + static_cast<float>(row) * 26 * s, L"Spots    " + model.spotStatus[row]);
    const auto card = tipY - top >= 86 * s ? tipY - 86 * s : tipY + 70 * s;
    // The game can flush text after sprites. Never submit labels under a card.
    for (const auto& label : labels) {
        if (showTip && label.y + 26 * s > card && label.y < card + 82 * s)
            continue;
        c.text(label.x + (132 - label.width) * s / 2, label.y, label.text, 0xff990000);
    }
    float heading = top;
    for (const auto& g : model.groups) {
        if (!showTip || heading + 26 * s <= card || heading >= card + 82 * s) {
            const auto free =
                std::count_if(g.cells.begin(), g.cells.end(), [](const auto& cell) { return !cell.serial; });
            c.text(x, heading,
                   g.name + L"    " + std::to_wstring(free) + L" of " + std::to_wstring(g.cells.size()) +
                       L" slots free",
                   0xff990000);
        }
        heading += (26 + 72 * std::ceil(static_cast<float>(g.cells.size()) / 4.F)) * s;
    }
    if (showTip) {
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
