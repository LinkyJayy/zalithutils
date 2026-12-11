#include "ZalithUtils.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace zu {

namespace {

std::vector<std::string> split(std::string const& str, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t end = str.find(sep, start);
        out.push_back(str.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

std::string join(std::vector<std::string> const& parts, char sep) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

std::string formatNumber(double value) {
    auto str = fmt::format("{:.3f}", value);
    while (!str.empty() && str.back() == '0') str.pop_back();
    if (!str.empty() && str.back() == '.') str.pop_back();
    if (str == "-0") str = "0";
    return str;
}

double toDouble(std::string const& str) {
    return std::strtod(str.c_str(), nullptr);
}

// The on-grid size of an object, used as the spacing between filled copies.
CCSize footprint(GameObject* obj, float grid) {
    auto size = obj->getContentSize();
    float w = size.width * std::fabs(obj->getScaleX());
    float h = size.height * std::fabs(obj->getScaleY());
    float rot = std::fmod(std::fabs(obj->getRotation()), 180.f);
    if (std::fabs(rot - 90.f) < 1.f) std::swap(w, h);
    auto snap = [&](float v) { return std::max(grid, std::round(v / grid) * grid); };
    return {snap(w), snap(h)};
}

using PosKey = std::pair<long long, long long>;

PosKey keyOf(CCPoint p) {
    return {std::llround(p.x * 2.0), std::llround(p.y * 2.0)};
}

}

void floodFill(EditorUI* ui) {
    if (!ui || !ui->m_editorLayer) return;
    auto editor = ui->m_editorLayer;
    if (editor->m_playbackMode != PlaybackMode::Not) return;

    auto selected = ui->getSelectedObjects();
    if (!selected || selected->count() != 2) {
        notify("Flood Fill: select exactly 2 of the same object", NotificationIcon::Warning);
        return;
    }
    auto a = static_cast<GameObject*>(selected->objectAtIndex(0));
    auto b = static_cast<GameObject*>(selected->objectAtIndex(1));
    if (!a || !b || a->m_objectID != b->m_objectID) {
        notify("Flood Fill: both objects must be the same object", NotificationIcon::Warning);
        return;
    }

    CCPoint pa = a->getPosition();
    CCPoint pb = b->getPosition();
    float grid = ui->m_gridSize > 0.f ? ui->m_gridSize : 30.f;
    auto step = footprint(a, grid);

    float dx = pb.x - pa.x;
    float dy = pb.y - pa.y;
    int nx = static_cast<int>(std::round(std::fabs(dx) / step.width));
    int ny = static_cast<int>(std::round(std::fabs(dy) / step.height));
    if (nx == 0 && ny == 0) {
        notify("Flood Fill: the objects are on top of each other", NotificationIcon::Warning);
        return;
    }
    // Spread evenly so the copies line up exactly with both corners.
    float spX = nx > 0 ? dx / nx : 0.f;
    float spY = ny > 0 ? dy / ny : 0.f;

    long long total = static_cast<long long>(nx + 1) * (ny + 1);
    auto limit = Mod::get()->getSettingValue<int64_t>("flood-fill-limit");
    if (total - 2 > limit) {
        notify(fmt::format("Flood Fill: area too big ({} objects, limit is {})", total - 2, limit), NotificationIcon::Error);
        return;
    }

    // Don't stack copies on spots that already have this object.
    std::set<PosKey> occupied;
    for (auto obj : CCArrayExt<GameObject*>(editor->m_objects)) {
        if (obj && obj->m_objectID == a->m_objectID) occupied.insert(keyOf(obj->getPosition()));
    }

    // Use the first object as a template (keeps colors, groups, rotation, scale...).
    auto single = CCArray::create();
    single->addObject(a);
    auto copied = ui->copyObjects(single, false, false);
    auto objString = copied.substr(0, copied.find(';'));
    auto parts = split(objString, ',');
    int xIndex = -1, yIndex = -1;
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        if (parts[i] == "2") xIndex = static_cast<int>(i + 1);
        else if (parts[i] == "3") yIndex = static_cast<int>(i + 1);
    }
    if (xIndex < 0 || yIndex < 0) {
        notify("Flood Fill: couldn't copy this object", NotificationIcon::Error);
        return;
    }
    double baseX = toDouble(parts[xIndex]);
    double baseY = toDouble(parts[yIndex]);

    std::string all;
    int placed = 0;
    for (int i = 0; i <= nx; i++) {
        for (int j = 0; j <= ny; j++) {
            float ox = i * spX, oy = j * spY;
            if (occupied.contains(keyOf(pa + CCPoint{ox, oy}))) continue;
            parts[xIndex] = formatNumber(baseX + ox);
            parts[yIndex] = formatNumber(baseY + oy);
            all += join(parts, ',');
            all += ';';
            placed++;
        }
    }
    if (placed == 0) {
        notify("Flood Fill: the area is already filled", NotificationIcon::Info);
        return;
    }

    // pasteObjects adds a single undo step for the whole fill.
    auto created = ui->pasteObjects(all, false, false);

    auto toSelect = CCArray::create();
    if (created) toSelect->addObjectsFromArray(created);
    toSelect->addObject(a);
    toSelect->addObject(b);
    ui->deselectAll();
    ui->selectObjects(toSelect, true);
    ui->updateButtons();
    ui->updateObjectInfoLabel();

    notify(fmt::format("Flood Fill: placed {} object{}", placed, placed == 1 ? "" : "s"), NotificationIcon::Success);
}

}
