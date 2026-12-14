#include "dnd/battle_map.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <queue>

namespace dnd {

std::string square_name(Square square) {
    std::string name;
    int column = square.x;
    do {  // A..Z, then AA, AB, ...
        name.insert(name.begin(), static_cast<char>('A' + column % 26));
        column = column / 26 - 1;
    } while (column >= 0);
    return name + std::to_string(square.y + 1);
}

int size_in_squares(CreatureSize size) {
    switch (size) {
        case CreatureSize::Large: return 2;
        case CreatureSize::Huge: return 3;
        case CreatureSize::Gargantuan: return 4;
        default: return 1;
    }
}

CreatureSize creature_size_from_name(const std::string& name) {
    if (name == "Tiny") return CreatureSize::Tiny;
    if (name == "Small") return CreatureSize::Small;
    if (name == "Large") return CreatureSize::Large;
    if (name == "Huge") return CreatureSize::Huge;
    if (name == "Gargantuan") return CreatureSize::Gargantuan;
    return CreatureSize::Medium;
}

std::string creature_size_name(CreatureSize size) {
    switch (size) {
        case CreatureSize::Tiny: return "Tiny";
        case CreatureSize::Small: return "Small";
        case CreatureSize::Medium: return "Medium";
        case CreatureSize::Large: return "Large";
        case CreatureSize::Huge: return "Huge";
        case CreatureSize::Gargantuan: return "Gargantuan";
    }
    return "Medium";
}

BattleMap::BattleMap(int width, int height)
    : width_(std::max(1, width)),
      height_(std::max(1, height)),
      terrain_(static_cast<size_t>(width_ * height_), Terrain::Open) {}

bool BattleMap::in_bounds(Square square) const {
    return square.x >= 0 && square.y >= 0 && square.x < width_ && square.y < height_;
}

Terrain BattleMap::terrain(Square square) const {
    if (!in_bounds(square)) return Terrain::Wall;
    return terrain_[static_cast<size_t>(square.y * width_ + square.x)];
}

void BattleMap::set_terrain(Square square, Terrain terrain) {
    if (in_bounds(square)) terrain_[static_cast<size_t>(square.y * width_ + square.x)] = terrain;
}

bool Footprint::covers(Square square) const {
    return square.x >= at.x && square.x < at.x + size && square.y >= at.y && square.y < at.y + size;
}

bool overlaps(const Footprint& a, const Footprint& b) {
    return a.at.x < b.at.x + b.size && b.at.x < a.at.x + a.size && a.at.y < b.at.y + b.size &&
           b.at.y < a.at.y + a.size;
}

int distance_ft(const Footprint& a, const Footprint& b) {
    // The gap in squares along each axis between the closest edges; 0 when
    // the spaces share columns (or rows).
    int dx = std::max({0, a.at.x - (b.at.x + b.size - 1), b.at.x - (a.at.x + a.size - 1)});
    int dy = std::max({0, a.at.y - (b.at.y + b.size - 1), b.at.y - (a.at.y + a.size - 1)});
    return std::max(dx, dy) * kSquareFeet;
}

MoveField::MoveField(const BattleMap& map, int size, Square from, const std::vector<Obstacle>& obstacles,
                     int budget_ft)
    : width_(map.width()),
      height_(map.height()),
      size_(std::max(1, size)),
      from_(from),
      cost_(static_cast<size_t>(width_ * height_), -1),
      previous_(static_cast<size_t>(width_ * height_), -1),
      endable_(static_cast<size_t>(width_ * height_), false) {
    // What standing with the top-left at `at` means: off the map or in a wall
    // (-1), blocked by a creature (-1), or the step's cost (5 or 10).
    auto standable = [&](Square at, bool& in_someone) {
        in_someone = false;
        Footprint space{at, size_};
        bool difficult = false;
        for (int dy = 0; dy < size_; ++dy) {
            for (int dx = 0; dx < size_; ++dx) {
                Terrain t = map.terrain({at.x + dx, at.y + dy});
                if (t == Terrain::Wall) return -1;
                if (t == Terrain::Difficult) difficult = true;
            }
        }
        for (const auto& obstacle : obstacles) {
            if (!overlaps(space, obstacle.space)) continue;
            if (!obstacle.passable) return -1;
            in_someone = true;
        }
        return difficult ? 2 * kSquareFeet : kSquareFeet;
    };

    if (!map.in_bounds(from)) return;
    using Entry = std::pair<int, int>;  // cost, square index
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    cost_[static_cast<size_t>(index(from))] = 0;
    endable_[static_cast<size_t>(index(from))] = true;  // staying put is always allowed
    open.push({0, index(from)});
    while (!open.empty()) {
        auto [cost, at] = open.top();
        open.pop();
        if (cost != cost_[static_cast<size_t>(at)]) continue;
        Square here{at % width_, at / width_};
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                Square next{here.x + dx, here.y + dy};
                if (!map.in_bounds(next)) continue;
                bool in_someone = false;
                int step = standable(next, in_someone);
                if (step < 0 || cost + step > budget_ft) continue;
                size_t n = static_cast<size_t>(index(next));
                if (cost_[n] >= 0 && cost_[n] <= cost + step) continue;
                cost_[n] = cost + step;
                previous_[n] = at;
                endable_[n] = !in_someone;
                open.push({cost + step, index(next)});
            }
        }
    }
}

int MoveField::cost(Square to) const {
    if (to.x < 0 || to.y < 0 || to.x >= width_ || to.y >= height_) return -1;
    return cost_[static_cast<size_t>(index(to))];
}

bool MoveField::can_end(Square to) const {
    return cost(to) >= 0 && endable_[static_cast<size_t>(index(to))];
}

std::vector<Square> MoveField::path_to(Square to) const {
    std::vector<Square> path;
    if (cost(to) <= 0) return path;
    for (int at = index(to); at != index(from_); at = previous_[static_cast<size_t>(at)]) {
        path.push_back({at % width_, at / width_});
    }
    std::reverse(path.begin(), path.end());
    return path;
}

std::vector<Square> MoveField::destinations() const {
    std::vector<Square> squares;
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            if (can_end({x, y})) squares.push_back({x, y});
        }
    }
    return squares;
}

int spell_range_ft(const std::string& range_text) {
    std::string text = range_text;
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (text.rfind("touch", 0) == 0) return kSquareFeet;
    size_t digit = text.find_first_of("0123456789");
    if (digit != std::string::npos) return std::atoi(text.c_str() + digit);
    if (text.rfind("self", 0) == 0) return 0;
    return INT_MAX;
}

}  // namespace dnd
