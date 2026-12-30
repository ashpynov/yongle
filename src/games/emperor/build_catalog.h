// Bounded traversal of Emperor's build menus. The reader supplies live, prepared game tables.
#pragma once
#include <vector>

namespace emperor::build_catalog {
struct Entry {
    int menu = 0, slot = 0, tool = 0;
    bool operator==(const Entry &) const = default;
};
struct Reader {
    int (*tool)(int menu, int slot);
    bool (*available)(int menu, int slot);
    int (*child)(int menu, int tool); // -1 for a leaf, including special monument menus
};
std::vector<Entry> Read(const Reader &reader);
// Stable choice across availability changes; -1 when the entry disappeared.
int Find(const std::vector<Entry> &entries, const Entry &entry);
int BaseTool(int buildingType); // evolved housing and filled storage use their initial construction type
int FindTool(const std::vector<Entry> &entries, int buildingType);
} // namespace emperor::build_catalog
