#pragma once
#include <climits>
#include <string>
#include <vector>

// The battle map (docs/battle-map.md): a square grid of 5-foot squares
// (PHB ch. 9, Variant: Playing on a Grid), distances, and walking paths.
// Pure rules: the Encounter decides who stands where.

namespace dnd {

constexpr int kSquareFeet = 5;

struct Square {
    int x = 0;  // column, from 0 at the left
    int y = 0;  // row, from 0 at the top
    bool operator==(const Square& other) const { return x == other.x && y == other.y; }
    bool operator!=(const Square& other) const { return !(*this == other); }
};

// "A1" is the top-left square: columns are letters, rows are numbers.
std::string square_name(Square square);

enum class Terrain { Open, Difficult, Wall };

enum class CreatureSize { Tiny, Small, Medium, Large, Huge, Gargantuan };

// Squares a side: Tiny to Medium take one, Large 2x2, Huge 3x3, Gargantuan 4x4.
int size_in_squares(CreatureSize size);
CreatureSize creature_size_from_name(const std::string& name);  // "Large"; anything else is Medium
std::string creature_size_name(CreatureSize size);

class BattleMap {
public:
    // An open room of width x height squares.
    BattleMap(int width = 16, int height = 12);

    int width() const { return width_; }
    int height() const { return height_; }
    bool in_bounds(Square square) const;
    Terrain terrain(Square square) const;  // Wall outside the map
    void set_terrain(Square square, Terrain terrain);

private:
    int width_;
    int height_;
    std::vector<Terrain> terrain_;
};

// A creature's space: its top-left square and how many squares a side.
struct Footprint {
    Square at;
    int size = 1;
    bool covers(Square square) const;
};

bool overlaps(const Footprint& a, const Footprint& b);

// Feet between two spaces: every square counts as 5 feet, diagonals included
// (DMG ch. 8), measured between their closest squares. Creatures in adjacent
// squares are 5 feet apart.
int distance_ft(const Footprint& a, const Footprint& b);

// Another creature's space, for a creature that's moving. It can move through
// a passable space (an ally's, or a hostile creature's two or more sizes
// apart; PHB ch. 9) but never end its move in one. A space that isn't
// passable blocks it.
struct Obstacle {
    Footprint space;
    bool passable = false;
};

// Every place a creature of `size` squares could reach from `from`, walking
// one square at a time (diagonals allowed). A step costs 5 feet, or 10 when
// any square it enters is difficult terrain. Walls, the map's edge, and
// impassable creatures block it.
class MoveField {
public:
    // Explores up to `budget_ft` feet (INT_MAX: everywhere reachable).
    MoveField(const BattleMap& map, int size, Square from, const std::vector<Obstacle>& obstacles,
              int budget_ft = INT_MAX);

    // Feet to walk to `to`, or -1 if it can't be reached within the budget.
    int cost(Square to) const;
    // The creature may stop at `to`: reached, and not in anyone's space.
    bool can_end(Square to) const;
    // The squares walked through after `from`, ending at `to`; empty if `to`
    // can't be reached (or is `from`).
    std::vector<Square> path_to(Square to) const;
    // Every square the creature could end its move on, `from` included.
    std::vector<Square> destinations() const;

private:
    int index(Square square) const { return square.y * width_ + square.x; }
    int width_;
    int height_;
    int size_;
    Square from_;
    std::vector<int> cost_;
    std::vector<int> previous_;
    std::vector<bool> endable_;
};

// A spell's range in feet, from its range text: "60 feet" is 60, "Touch" 5,
// "Self" 0, and "Self (15-foot cone)" or "Self (thrown 30 feet)" the number
// inside. Anything unreadable counts as unlimited (INT_MAX).
int spell_range_ft(const std::string& range_text);

}  // namespace dnd
