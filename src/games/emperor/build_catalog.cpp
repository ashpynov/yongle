#include "games/emperor/build_catalog.h"

namespace emperor::build_catalog {
namespace {
void Visit(const Reader &r, int menu, unsigned long long path, int depth, std::vector<Entry> &out)
{
    if (menu < 0 || menu >= 48 || depth >= 8 || out.size() >= 512 || (path & (1ull << menu))) return;
    path |= 1ull << menu;
    for (int slot = 1; slot <= 32 && out.size() < 512; ++slot) {
        const int tool = r.tool(menu, slot);
        if (tool <= 0 || !r.available(menu, slot)) continue;
        const int child = r.child(menu, tool);
        if (child >= 0) Visit(r, child, path, depth + 1, out);
        else out.push_back(Entry{menu, slot, tool});
    }
}
} // namespace
std::vector<Entry> Read(const Reader &reader)
{
    std::vector<Entry> out;
    Visit(reader, 0, 0, 0, out);
    return out;
}
int Find(const std::vector<Entry> &entries, const Entry &entry)
{
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) if (entries[i] == entry) return i;
    return -1;
}
int BaseTool(int type)
{
    if (type >= 3 && type <= 10) return 2;
    if (type >= 12 && type <= 17) return 11;
    if (type == 55) return 54;
    if (type == 57) return 56;
    return type;
}
int FindTool(const std::vector<Entry> &entries, int buildingType)
{
    const int tool = BaseTool(buildingType);
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        // Trade menus contain partner IDs, not building types. Never mistake partner 2 for housing tool 2.
        if (entries[i].menu != 7 && entries[i].menu != 19 && entries[i].tool == tool) return i;
    }
    return -1;
}
} // namespace emperor::build_catalog
