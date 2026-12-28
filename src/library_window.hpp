#pragma once
#include "overlay_panel.hpp"

namespace mbf::native {
struct LibrarySummary {
    size_t buildingCount{};
    std::wstring buildings;
    std::vector<std::wstring> effects, costs, requirements;
    bool effectsVary{}, requirementsVary{};
};
LibrarySummary summarize(const grid::LibraryModule& module);

class LibraryWindow {
  public:
    explicit LibraryWindow(grid::Library modules, bool hideEmpty = false);
    bool draw();
    bool hides_empty() const {
        return hideEmpty;
    }
    void filter(size_t index);
    bool editing() const {
        return focused;
    }
    bool covers_pointer() const {
        return placement.coversPointer;
    }
    const auto& matches() const {
        return visible;
    }

  private:
    void rebuild();
    void search();
    const grid::Part* picture(const std::string& id) const;
    std::map<std::string, grid::Part> unassigned;
    ui::Placement placement;
    std::array<char, 128> query{};
    bool focused{};
    int openedFrame{};
    grid::Library modules;
    std::map<std::string, LibrarySummary> summaries;
    struct Category {
        std::wstring name;
        std::vector<std::string> ids;
    };
    std::vector<Category> categories;
    std::map<std::string, size_t> groupIndex;
    std::vector<std::string> visible;
    size_t category{}, selection{};
    bool hideEmpty{};
    bool resetCategories{true}, resetModules{true}, resetDetails{true};
};
} // namespace mbf::native
