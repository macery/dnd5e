#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <climits>
#include <random>
#include <string>
#include <vector>

#include "dnd/encounter.hpp"
#include "dnd/repository.hpp"

// Fights on a battle map (docs/battle-map.md, phase 1).

namespace {

class ScriptedRandomSource : public dnd::IRandomSource {
public:
    explicit ScriptedRandomSource(std::vector<int> values) : values_(std::move(values)) {}
    int roll_die(int sides) override {
        int value = index_ < values_.size() ? values_[index_++] : values_.back();
        return std::min(value, sides);
    }

private:
    std::vector<int> values_;
    size_t index_ = 0;
};

struct Lab {
    dnd::Repository repo{":memory:"};

    // A level-5 fighter with nothing equipped: AC 11, an unarmed strike, speed 30.
    dnd::Character fighter(int id = 1, const std::string& name = "Aria") {
        dnd::Character c;
        c.character_id = id;
        c.character_name = name;
        for (const auto& entry : repo.get_classes()) {
            if (entry.name == "Fighter") c.class_id = entry.id;
        }
        c.level = 5;
        c.strength = 16;
        c.dexterity = 12;
        c.constitution = 12;
        c.max_hp = 40;
        c.current_hp = 40;
        return c;
    }

    // A plain brute: AC 12, 60 HP, speed 30, one longsword (+4, 1d8+2).
    dnd::Monster brute(const std::string& name = "Brute") {
        dnd::Monster m;
        m.name = name;
        m.armor_class = 12;
        m.hit_points = 60;
        m.strength = 14;
        m.dexterity = 12;
        m.constitution = 14;
        m.intelligence = 3;  // a Simple mind: every target weighs the same
        m.challenge_rating = 1;
        m.creature_type = "Beast";
        dnd::MonsterAttack sword;
        sword.name = "Longsword";
        sword.attack_bonus = 4;
        sword.damage_dice_count = 1;
        sword.damage_dice_sides = 8;
        sword.damage_bonus = 2;
        sword.damage_type = "slashing";
        m.attacks = {sword};
        return m;
    }

    dnd::Encounter fight(dnd::Dice& dice) {
        dnd::Encounter encounter(dice, repo.get_classes(), repo.get_races());
        encounter.set_scroll_spells(repo.get_spells());
        encounter.set_map(dnd::BattleMap());
        return encounter;
    }
};

std::string text_of(const std::vector<dnd::EncounterEvent>& events) {
    std::string text;
    for (const auto& event : events) {
        if (event.kind == dnd::EncounterEvent::Kind::Log) text += event.text + "\n";
    }
    return text;
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

class SeededRandomSource : public dnd::IRandomSource {
public:
    explicit SeededRandomSource(unsigned seed) : engine_(seed) {}
    int roll_die(int sides) override { return std::uniform_int_distribution<int>(1, sides)(engine_); }

private:
    std::mt19937 engine_;
};

bool contains(const std::vector<int>& list, int value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

}  // namespace

TEST_CASE("the sides start 40 feet apart across the middle of the map", "[battle_map]") {
    Lab lab;
    ScriptedRandomSource rolls({20, 18, 1, 1});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(1, "Aria"), {}, {});
    encounter.add_character(lab.fighter(2, "Bram"), {}, {});
    auto ogre = lab.brute("Ogre");
    ogre.size = dnd::CreatureSize::Large;
    encounter.add_monsters(ogre, 1);
    encounter.add_monsters(lab.brute("Goblin"), 1);
    encounter.roll_initiative();

    const auto& all = encounter.combatants();
    REQUIRE(all[0].position == dnd::Square{4, 5});
    REQUIRE(all[1].position == dnd::Square{4, 4});
    REQUIRE(all[2].position == dnd::Square{12, 5});  // the ogre's 2x2 space: M6:N7
    REQUIRE(all[2].size_squares == 2);
    REQUIRE(all[3].position == dnd::Square{12, 4});  // beside it, wherever there's room in its column
    REQUIRE(encounter.distance_between(0, 2) == 40);
}

TEST_CASE("moving on your turn: speed, splitting, and Dash", "[battle_map]") {
    Lab lab;
    ScriptedRandomSource rolls({20, 1});  // Aria first
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(), {}, {});
    encounter.add_monsters(lab.brute(), 1);
    encounter.roll_initiative();
    encounter.take_events();

    REQUIRE(encounter.movement_left() == 30);
    REQUIRE(encounter.attack_targets().empty());  // 40 feet away: out of reach

    REQUIRE(encounter.move_to({6, 5}));
    REQUIRE(encounter.movement_left() == 20);
    REQUIRE(has(text_of(encounter.take_events()), "Aria moves 10 ft to G6."));
    REQUIRE_FALSE(encounter.move_to({11, 5}));  // 25 feet more is too far
    REQUIRE(encounter.combatants()[0].position == dnd::Square{6, 5});

    auto spots = encounter.move_destinations();
    REQUIRE(std::find(spots.begin(), spots.end(), dnd::Square{10, 5}) != spots.end());
    REQUIRE(std::find(spots.begin(), spots.end(), dnd::Square{11, 5}) == spots.end());

    REQUIRE(encounter.dash());
    REQUIRE(encounter.movement_left() == 50);
    REQUIRE(encounter.move_to({11, 5}));
    REQUIRE(encounter.attack_targets() == std::vector<int>{1});
    REQUIRE_FALSE(encounter.move_to({12, 5}));  // the brute's square
}

TEST_CASE("speed drops with conditions, exhaustion, and standing up", "[battle_map]") {
    Lab lab;
    ScriptedRandomSource rolls({20, 1});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    auto tired = lab.fighter();
    tired.exhaustion = 2;
    encounter.add_character(tired, {}, {});
    encounter.add_monsters(lab.brute(), 1);
    encounter.roll_initiative();
    REQUIRE(encounter.current_speed(0) == 15);
    REQUIRE(encounter.movement_left() == 15);

    dnd::ActiveEffect grab;
    grab.kind = dnd::EffectKind::Condition;
    grab.condition = dnd::Condition::Grappled;
    grab.target = 0;
    int id = encounter.add_effect(grab);
    REQUIRE(encounter.current_speed(0) == 0);
    encounter.remove_effect(id);

    dnd::ActiveEffect frost;
    frost.kind = dnd::EffectKind::SpeedReduction;
    frost.amount = 10;
    frost.target = 1;
    encounter.add_effect(frost);
    REQUIRE(encounter.current_speed(1) == 20);

    SECTION("standing up from prone costs half your speed") {
        ScriptedRandomSource again({20, 1});
        dnd::Dice dice2(again);
        auto fight = lab.fight(dice2);
        fight.add_character(lab.fighter(), {}, {});
        fight.add_monsters(lab.brute(), 1);
        dnd::ActiveEffect prone;
        prone.kind = dnd::EffectKind::Condition;
        prone.condition = dnd::Condition::Prone;
        prone.target = 0;
        fight.add_effect(prone);
        fight.roll_initiative();
        REQUIRE(has(text_of(fight.take_events()), "Aria stands up."));
        REQUIRE(fight.movement_left() == 15);
    }
}

TEST_CASE("leaving a monster's reach provokes an opportunity attack, unless you Disengage", "[battle_map]") {
    Lab lab;
    // Initiative: Aria 20, brute 1. The opportunity attack: d20 15 (hits AC 11), 1d8 = 4.
    ScriptedRandomSource rolls({20, 1, 15, 4});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(), {}, {});
    encounter.add_monsters(lab.brute(), 1);
    REQUIRE(encounter.set_position(0, {5, 5}));
    REQUIRE(encounter.set_position(1, {6, 5}));
    REQUIRE_FALSE(encounter.set_position(1, {5, 5}));  // taken

    SECTION("walking away") {
        encounter.roll_initiative();
        encounter.take_events();
        REQUIRE(encounter.move_to({4, 4}));  // E5: 10 feet from the brute on G6
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE(has(text, "Brute makes an opportunity attack as Aria moves away."));
        REQUIRE(encounter.combatants()[0].current_hp == 40 - 6);
        REQUIRE(encounter.combatants()[1].reaction_used);
        REQUIRE(has(text, "Aria moves 5 ft to E5."));
    }
    SECTION("moving around inside its reach is safe") {
        encounter.roll_initiative();
        encounter.take_events();
        REQUIRE(encounter.move_to({6, 4}));  // F6 to G5: still next to the brute on G6
        REQUIRE_FALSE(has(text_of(encounter.take_events()), "opportunity attack"));
    }
    SECTION("Disengage") {
        encounter.roll_initiative();
        encounter.take_events();
        REQUIRE(encounter.disengage());
        REQUIRE(encounter.move_to({1, 5}));
        auto text = text_of(encounter.take_events());
        REQUIRE_FALSE(has(text, "makes an opportunity attack"));
        REQUIRE(encounter.combatants()[0].current_hp == 40);
    }
}

TEST_CASE("monsters walk to their target, or Dash when it's too far", "[battle_map]") {
    Lab lab;
    SECTION("too far: it dashes, and attacks next round") {
        // Initiative: Aria 1, brute 20. Target roll d1; then next round's attack: 15, 4.
        ScriptedRandomSource rolls({1, 20, 1, 15, 4});
        dnd::Dice dice(rolls);
        auto encounter = lab.fight(dice);
        encounter.add_character(lab.fighter(), {}, {});
        encounter.add_monsters(lab.brute(), 1);
        encounter.roll_initiative();
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE(has(text, "Brute dashes toward Aria."));
        REQUIRE(has(text, "Brute moves 35 ft to F"));  // any square next to Aria on E6
        REQUIRE(encounter.distance_between(0, 1) == 5);
        REQUIRE(encounter.combatants()[0].current_hp == 40);
        encounter.next_turn();
        REQUIRE(has(text_of(encounter.take_events()), "Brute attacks Aria"));
    }
    SECTION("close enough: it moves in and attacks in the same turn") {
        ScriptedRandomSource rolls({1, 20, 1, 15, 4});
        dnd::Dice dice(rolls);
        auto encounter = lab.fight(dice);
        encounter.add_character(lab.fighter(), {}, {});
        auto wolf = lab.brute("Wolf");
        wolf.speed = 40;
        encounter.add_monsters(wolf, 1);
        encounter.roll_initiative();
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE(has(text, "Wolf moves 35 ft to F"));
        REQUIRE(encounter.combatants()[0].current_hp == 40 - 6);
    }
    SECTION("a long reach stops short") {
        ScriptedRandomSource rolls({1, 20, 1, 15, 4});
        dnd::Dice dice(rolls);
        auto encounter = lab.fight(dice);
        encounter.add_character(lab.fighter(), {}, {});
        auto giant = lab.brute("Giant");
        giant.attacks.front().reach_ft = 10;
        encounter.add_monsters(giant, 1);
        encounter.roll_initiative();
        REQUIRE(encounter.distance_between(0, 1) == 10);
        REQUIRE(encounter.combatants()[0].current_hp == 40 - 6);
    }
    SECTION("an archer shoots from where it stands") {
        ScriptedRandomSource rolls({1, 20, 1, 15, 4});
        dnd::Dice dice(rolls);
        auto encounter = lab.fight(dice);
        encounter.add_character(lab.fighter(), {}, {});
        auto archer = lab.brute("Archer");
        dnd::MonsterAttack bow = archer.attacks.front();
        bow.name = "Longbow";
        bow.ranged = true;
        bow.preferred = true;
        bow.range_ft = 150;
        bow.long_range_ft = 600;
        archer.attacks.push_back(bow);
        encounter.add_monsters(archer, 1);
        encounter.roll_initiative();
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE_FALSE(has(text, "moves"));
        REQUIRE(encounter.combatants()[1].position == dnd::Square{12, 5});
        REQUIRE(encounter.combatants()[0].current_hp == 40 - 6);
    }
    SECTION("walled off: it can't get there") {
        ScriptedRandomSource rolls({1, 20, 1});
        dnd::Dice dice(rolls);
        dnd::Encounter encounter(dice, lab.repo.get_classes(), lab.repo.get_races());
        dnd::BattleMap map;
        for (int y = 0; y < map.height(); ++y) map.set_terrain({8, y}, dnd::Terrain::Wall);
        encounter.set_map(map);
        encounter.add_character(lab.fighter(), {}, {});
        encounter.add_monsters(lab.brute(), 1);
        encounter.roll_initiative();
        REQUIRE(has(text_of(encounter.take_events()), "Brute can't find a way to reach Aria."));
    }
}

TEST_CASE("monsters favour targets they can reach this turn", "[battle_map]") {
    Lab lab;
    // Initiative: Aria 1, Bram 1, brute 20. Bram (reachable) weighs 2, Aria 1:
    // a d3 of 1 picks Aria, 2 or 3 picks Bram.
    for (int roll : {1, 2, 3}) {
        ScriptedRandomSource rolls({1, 1, 20, roll, 1});
        dnd::Dice dice(rolls);
        auto encounter = lab.fight(dice);
        encounter.add_character(lab.fighter(1, "Aria"), {}, {});
        encounter.add_character(lab.fighter(2, "Bram"), {}, {});
        encounter.add_monsters(lab.brute(), 1);
        REQUIRE(encounter.set_position(0, {0, 0}));
        REQUIRE(encounter.set_position(1, {9, 5}));
        REQUIRE(encounter.set_position(2, {12, 5}));
        encounter.roll_initiative();
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE(has(text, roll == 1 ? "dashes toward Aria" : "Brute attacks Bram"));
    }
}

TEST_CASE("characters make opportunity attacks too", "[battle_map]") {
    Lab lab;
    // Initiative: Aria 1, Bram 1, brute 20. The brute is charmed by Aria, so it
    // goes for Bram (d1), walking out of Aria's reach: her unarmed strike hits
    // (15). Then its own attack on Bram.
    ScriptedRandomSource rolls({1, 1, 20, 1, 15, 1});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(1, "Aria"), {}, {});
    encounter.add_character(lab.fighter(2, "Bram"), {}, {});
    encounter.add_monsters(lab.brute(), 1);
    REQUIRE(encounter.set_position(0, {5, 5}));
    REQUIRE(encounter.set_position(1, {1, 5}));
    REQUIRE(encounter.set_position(2, {6, 5}));
    dnd::ActiveEffect charm;
    charm.kind = dnd::EffectKind::Condition;
    charm.condition = dnd::Condition::Charmed;
    charm.target = 2;
    charm.source = 0;
    encounter.add_effect(charm);

    SECTION("automatic, with the reactions checkbox on") {
        encounter.roll_initiative();
        auto text = text_of(encounter.take_events());
        INFO(text);
        REQUIRE(has(text, "Aria makes an opportunity attack as Brute moves away."));
        REQUIRE(has(text, "Aria attacks Brute"));
        REQUIRE(encounter.distance_between(1, 2) == 5);
    }
    SECTION("not with it off") {
        encounter.set_auto_reactions(false);
        encounter.roll_initiative();
        REQUIRE_FALSE(has(text_of(encounter.take_events()), "makes an opportunity attack"));
    }
}

TEST_CASE("spells and touch abilities need their range", "[battle_map]") {
    Lab lab;
    ScriptedRandomSource rolls({20, 1, 1});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(1, "Aria"), {}, {});
    encounter.add_character(lab.fighter(2, "Bram"), {}, {});
    encounter.add_monsters(lab.brute(), 1);
    REQUIRE(encounter.set_position(0, {2, 5}));
    REQUIRE(encounter.set_position(1, {6, 5}));   // 20 feet from Aria
    REQUIRE(encounter.set_position(2, {14, 5}));  // 60 feet from Aria
    encounter.roll_initiative();
    REQUIRE(encounter.current_index() == 0);

    dnd::Spell touch_heal;
    touch_heal.resolution = dnd::SpellResolution::Heal;
    touch_heal.range_text = "Touch";
    REQUIRE(encounter.spell_target_candidates(touch_heal) == std::vector<int>{0});
    touch_heal.range_text = "60 feet";
    REQUIRE(encounter.spell_target_candidates(touch_heal) == std::vector<int>{0, 1});

    dnd::Spell bolt;
    bolt.resolution = dnd::SpellResolution::Attack;
    bolt.range_text = "60 feet";
    REQUIRE(contains(encounter.spell_target_candidates(bolt), 2));
    bolt.range_text = "Self (15-foot cone)";
    REQUIRE(encounter.spell_target_candidates(bolt).empty());
}

TEST_CASE("a breath weapon only catches those within its reach", "[battle_map]") {
    Lab lab;
    // Initiative: Aria 1, Bram 1, dragon 20. Breath: who's caught (d1), 4d6 =
    // 4 each = 16; Aria's save fails (2).
    ScriptedRandomSource rolls({1, 1, 20, 1, 4, 4, 4, 4, 2});
    dnd::Dice dice(rolls);
    auto encounter = lab.fight(dice);
    encounter.add_character(lab.fighter(1, "Aria"), {}, {});
    encounter.add_character(lab.fighter(2, "Bram"), {}, {});
    auto dragon = lab.brute("Dragon");
    dragon.breath = dnd::MonsterBreath{"Cold Breath", 4, 6, "cold", dnd::Ability::Constitution, 13, 5, 4, false};
    dragon.breath->range_ft = 15;
    encounter.add_monsters(dragon, 1);
    REQUIRE(encounter.set_position(0, {9, 5}));   // 10 feet away
    REQUIRE(encounter.set_position(1, {0, 0}));   // far off
    REQUIRE(encounter.set_position(2, {11, 5}));
    encounter.roll_initiative();
    auto text = text_of(encounter.take_events());
    INFO(text);
    REQUIRE(has(text, "Dragon uses Cold Breath!"));
    REQUIRE(encounter.combatants()[0].current_hp == 40 - 16);
    REQUIRE(encounter.combatants()[1].current_hp == 40);
}

TEST_CASE("monsters don't waste their turn on someone they can't get to", "[battle_map]") {
    Lab lab;
    // Initiative: Aria 1, Bram 1, brute 20. Aria is walled in, so Bram is the
    // only pick (d1); then the attack: 15, 4.
    ScriptedRandomSource rolls({1, 1, 20, 1, 15, 4});
    dnd::Dice dice(rolls);
    dnd::Encounter encounter(dice, lab.repo.get_classes(), lab.repo.get_races());
    dnd::BattleMap map;
    for (int x = 0; x <= 2; ++x) {
        for (int y = 0; y <= 2; ++y) {
            if (x == 2 || y == 2) map.set_terrain({x, y}, dnd::Terrain::Wall);
        }
    }
    encounter.set_map(map);
    encounter.add_character(lab.fighter(1, "Aria"), {}, {});
    encounter.add_character(lab.fighter(2, "Bram"), {}, {});
    encounter.add_monsters(lab.brute(), 1);
    REQUIRE(encounter.set_position(0, {0, 0}));
    REQUIRE(encounter.set_position(1, {9, 5}));
    REQUIRE(encounter.set_position(2, {12, 5}));
    encounter.roll_initiative();
    auto text = text_of(encounter.take_events());
    INFO(text);
    REQUIRE(has(text, "Brute attacks Bram"));
}

TEST_CASE("every seeded monster fights to the end on a map", "[battle_map][smoke]") {
    Lab lab;
    dnd::Item sword;
    for (const auto& item : lab.repo.get_items()) {
        if (item.name == "Longsword +2") sword = item;
    }
    for (const auto& monster : lab.repo.get_monsters()) {
        INFO(monster.name);
        for (unsigned seed : {1u, 2u, 3u}) {
            SeededRandomSource random(seed);
            dnd::Dice dice(random);
            auto encounter = lab.fight(dice);
            for (int id = 1; id <= 3; ++id) {
                auto hero = lab.fighter(id, "Hero" + std::to_string(id));
                hero.level = 8;
                hero.max_hp = 150;
                hero.current_hp = 150;
                encounter.add_character(hero, {}, {{sword, 1, true}});
            }
            encounter.add_monsters(monster, 2);
            encounter.roll_initiative();
            for (int turn = 0; turn < 400 && encounter.status() == dnd::EncounterStatus::InProgress; ++turn) {
                const auto* current = encounter.current();
                if (current && encounter.awaiting_action()) {
                    if (encounter.attack_targets().empty()) {
                        // Walk to the square closest to the nearest monster.
                        dnd::Square best = current->position;
                        int best_distance = INT_MAX;
                        for (dnd::Square at : encounter.move_destinations()) {
                            for (int i = 0; i < static_cast<int>(encounter.combatants().size()); ++i) {
                                const auto& foe = encounter.combatants()[static_cast<size_t>(i)];
                                if (foe.is_character || foe.current_hp <= 0) continue;
                                int d = dnd::distance_ft({at, 1}, encounter.footprint(i));
                                if (d < best_distance) {
                                    best_distance = d;
                                    best = at;
                                }
                            }
                        }
                        if (best != current->position) encounter.move_to(best);
                    }
                    current = encounter.current();
                    if (current && encounter.awaiting_action() && !encounter.attack_targets().empty()) {
                        encounter.attack(encounter.attack_targets().front(), current->attack_bonus,
                                         current->damage_dice_count, current->damage_dice_sides,
                                         current->damage_bonus);
                    }
                }
                encounter.next_turn();
                encounter.take_events();
            }
            REQUIRE(encounter.status() != dnd::EncounterStatus::InProgress);
            // Nobody ends up inside anyone else's space.
            const auto& all = encounter.combatants();
            for (size_t a = 0; a < all.size(); ++a) {
                for (size_t b = a + 1; b < all.size(); ++b) {
                    if (all[a].current_hp <= 0 || all[b].current_hp <= 0) continue;
                    REQUIRE_FALSE(dnd::overlaps(encounter.footprint(static_cast<int>(a)),
                                                encounter.footprint(static_cast<int>(b))));
                }
            }
        }
    }
}
