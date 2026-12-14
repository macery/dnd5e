#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <climits>

#include "dnd/battle_map.hpp"

using dnd::BattleMap;
using dnd::Footprint;
using dnd::MoveField;
using dnd::Obstacle;
using dnd::Square;
using dnd::Terrain;

TEST_CASE("squares are named by column letter and row number", "[battle_map]") {
    REQUIRE(dnd::square_name({0, 0}) == "A1");
    REQUIRE(dnd::square_name({15, 11}) == "P12");
    REQUIRE(dnd::square_name({26, 0}) == "AA1");
}

TEST_CASE("creature sizes take squares", "[battle_map]") {
    REQUIRE(dnd::size_in_squares(dnd::CreatureSize::Small) == 1);
    REQUIRE(dnd::size_in_squares(dnd::CreatureSize::Medium) == 1);
    REQUIRE(dnd::size_in_squares(dnd::CreatureSize::Large) == 2);
    REQUIRE(dnd::size_in_squares(dnd::CreatureSize::Huge) == 3);
    REQUIRE(dnd::creature_size_from_name("Huge") == dnd::CreatureSize::Huge);
    REQUIRE(dnd::creature_size_from_name("") == dnd::CreatureSize::Medium);
}

TEST_CASE("distance counts every square as 5 feet, diagonals included", "[battle_map]") {
    REQUIRE(dnd::distance_ft({{2, 2}, 1}, {{2, 2}, 1}) == 0);
    REQUIRE(dnd::distance_ft({{2, 2}, 1}, {{3, 2}, 1}) == 5);
    REQUIRE(dnd::distance_ft({{2, 2}, 1}, {{3, 3}, 1}) == 5);   // diagonal neighbours
    REQUIRE(dnd::distance_ft({{0, 0}, 1}, {{3, 2}, 1}) == 15);  // the longer axis counts
    SECTION("between the closest squares of big creatures") {
        Footprint ogre{{2, 2}, 2};  // covers C3:D4
        REQUIRE(dnd::distance_ft(ogre, {{4, 3}, 1}) == 5);
        REQUIRE(dnd::distance_ft(ogre, {{5, 5}, 1}) == 10);
        REQUIRE(dnd::distance_ft(ogre, {{0, 0}, 1}) == 10);
        REQUIRE(dnd::overlaps(ogre, {{3, 3}, 1}));
        REQUIRE_FALSE(dnd::overlaps(ogre, {{4, 3}, 1}));
    }
}

TEST_CASE("walking costs 5 feet a square, around walls and creatures", "[battle_map]") {
    BattleMap map(8, 6);

    SECTION("open ground, straight or diagonal") {
        MoveField field(map, 1, {0, 0}, {});
        REQUIRE(field.cost({3, 0}) == 15);
        REQUIRE(field.cost({3, 3}) == 15);
        REQUIRE(field.path_to({3, 3}).size() == 3);
        REQUIRE(field.path_to({3, 3}).back() == Square{3, 3});
        REQUIRE(field.path_to({0, 0}).empty());
    }
    SECTION("difficult terrain costs double") {
        map.set_terrain({1, 0}, Terrain::Difficult);
        map.set_terrain({1, 1}, Terrain::Difficult);
        MoveField field(map, 1, {0, 0}, {});
        REQUIRE(field.cost({1, 0}) == 10);
        REQUIRE(field.cost({2, 0}) == 15);  // both squares on the way are difficult; around them is 20
    }
    SECTION("a wall is walked around, and blocks completely when closed") {
        for (int y = 0; y < 5; ++y) map.set_terrain({3, y}, Terrain::Wall);  // a gap at the bottom row
        MoveField field(map, 1, {2, 0}, {});
        REQUIRE(field.cost({3, 0}) == -1);
        REQUIRE(field.cost({4, 0}) == 50);  // down to the gap in the bottom row and back up: 10 squares
        map.set_terrain({3, 5}, Terrain::Wall);
        MoveField closed(map, 1, {2, 0}, {});
        REQUIRE(closed.cost({4, 0}) == -1);
    }
    SECTION("allies can be passed through but not stopped on; enemies block") {
        std::vector<Obstacle> corridor;
        BattleMap hall(5, 1);
        corridor.push_back({{{2, 0}, 1}, true});
        MoveField past_ally(hall, 1, {0, 0}, corridor);
        REQUIRE(past_ally.cost({4, 0}) == 20);
        REQUIRE(past_ally.cost({2, 0}) == 10);
        REQUIRE_FALSE(past_ally.can_end({2, 0}));
        REQUIRE(past_ally.can_end({3, 0}));
        corridor.front().passable = false;
        MoveField blocked(hall, 1, {0, 0}, corridor);
        REQUIRE(blocked.cost({4, 0}) == -1);
    }
    SECTION("a budget limits how far the field reaches") {
        MoveField field(map, 1, {0, 0}, {}, 10);
        REQUIRE(field.cost({2, 2}) == 10);
        REQUIRE(field.cost({3, 0}) == -1);
        auto spots = field.destinations();
        REQUIRE(spots.size() == 9);  // a 3x3 block from the corner
    }
    SECTION("a large creature needs room for its whole space") {
        for (int y = 0; y < 6; ++y) {
            if (y != 2) map.set_terrain({4, y}, Terrain::Wall);  // a one-square gap
        }
        MoveField medium(map, 1, {0, 2}, {});
        MoveField large(map, 2, {0, 2}, {});
        REQUIRE(medium.cost({6, 2}) == 30);
        REQUIRE(large.cost({6, 2}) == -1);
        REQUIRE(large.cost({2, 4}) == 10);
        REQUIRE(large.cost({7, 0}) == -1);  // its space would hang off the map
    }
}

TEST_CASE("spell ranges come from their range text", "[battle_map]") {
    REQUIRE(dnd::spell_range_ft("60 feet") == 60);
    REQUIRE(dnd::spell_range_ft("Touch") == 5);
    REQUIRE(dnd::spell_range_ft("Self") == 0);
    REQUIRE(dnd::spell_range_ft("Self (15-foot cone)") == 15);
    REQUIRE(dnd::spell_range_ft("Self (thrown 30 feet)") == 30);
    REQUIRE(dnd::spell_range_ft("Special") == INT_MAX);
}
