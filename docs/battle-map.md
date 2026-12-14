# A battle map

Status: **phase 1 (grid rules and movement) done.** Every recommendation was taken on 2026-12-13.

**Phase 1 as built:**
- **`dnd/battle_map.hpp`:**
  - `BattleMap` (16×12 by default, with open, difficult, and wall squares) and `square_name` ("A1" is the top left).
  - `distance_ft` between two spaces: every square is 5 feet, diagonals included.
  - `MoveField`: the cheapest walks from a square, around walls and creatures, and where a creature can end its move.
  - `spell_range_ft`, which reads a spell's existing range text, so spells needed no migration.
- **Migration 39:**
  - `Monsters.Speed`, `Monsters.Size`, and `Monsters.BreathRangeFt`.
  - `MonsterAttacks.ReachFt`, `RangeFt`, and `LongRangeFt`.
  - `WeaponStats.RangeFt` and `LongRangeFt`.
  - It seeds the SRD sizes and speeds, the giants' and dragons' reach, and the PHB weapon ranges. Fliers get their flying speed, since flight isn't modeled.
- **`Encounter`:**
  - `set_map` turns the map on, and an encounter without one plays exactly as before.
  - `place_combatants` puts the two front lines 40 feet apart across the middle, and `set_position` places a combatant by hand.
  - `move_to` and `move_destinations`, with movement in `TurnState`. Dash, Cunning Action's Dash, and Step of the Wind add your speed again.
  - Speed is 0 while grappled, restrained, or unable to move. It's halved at exhaustion 2, 0 at exhaustion 5, and lowered by *Ray of Frost*. Standing up from prone costs half of it.
  - **Opportunity attacks** happen when you leave a hostile creature's reach. Disengage (a new action, and the bonus-action versions) prevents them. Characters' are automatic under the reactions checkbox, and a bow can't make one.
  - **Range:**
    - Attack targets are limited by reach or long range.
    - Spell targets are limited by the spell's range. An area spell's size is its range for now, so *Burning Hands* reaches 15 feet.
    - Touch is 5 feet: Lay on Hands, Stabilize, *Cure Wounds*, and *Revivify*.
    - Bardic Inspiration and *Hellish Rebuke* reach 60 feet, and Turn Undead and Preserve Life 30 feet.
    - Breath weapons catch only those within their cone's length, and monster spellcasters only cast at targets in range.
  - **Monsters move:** the mind still picks the target, but targets it can reach this turn weigh double. A target it can't get to at all is skipped unless no one else can be reached either.
    - It walks to the cheapest square in reach of its shortest melee attack, so every attack of a Multiattack lands. Archers stay put while their target is in normal range.
    - When the target is too far for one move, it Dashes toward it instead of attacking.
- **Not yet in the app:** no window sets a map, so phase 1 changes nothing for players. That's why it isn't released on its own; phase 2 turns the map on.
- **Departures from the plan:**
  - Spell ranges come from the range text, not a new column.
  - Thrown weapons are still used in melee only, since throwing isn't modeled.
  - A Wild Shape beast keeps the druid's one square, since no form is bigger than Medium yet.
  - Help still works at any distance.
  - Cutting Words doesn't check its 60-foot range.
  - Monsters never Disengage, and Turned creatures still just hold still.
  - Stepping back from melee to shoot moves to phase 3, along with the disadvantage that makes it worth doing.
- **Tests:**
  - `tests/test_battle_map.cpp` covers the grid rules.
  - `tests/test_encounter_map.cpp` covers placement, movement, speed, opportunity attacks, monster movement, range, and breath.
  - A smoke test fights every seeded monster on a map with three seeds.

## Where things stand

Combat has no positions. Each rule that needs one is assumed away:
- **Melee attacks** are assumed to be within 5 feet, and **ranged attacks** are assumed not to be ([effects-system.md](effects-system.md#rules-without-a-map)).
- **Area spells** let the caster choose up to `MaxTargets` enemies, and they never catch allies ([magic-system.md](magic-system.md#areas-without-a-map)). Breath weapons catch up to four random characters.
- **Shown only:** Dash, Disengage, Cunning Action's Dash and Disengage, Step of the Wind, speed, forced movement (*Thunderwave*, *Ray of Frost*), Sculpt Spells, and Careful Spell.
- **Left out:**
  - Opportunity attacks, Hide, and Ready.
  - The Protection fighting style.
  - Charge, Pounce, and Nimble Escape.
  - *Spiritual Weapon*, *Spirit Guardians*, *Moonbeam*, and *Call Lightning*.
  - Cover, flanking, and protecting the back line.
- **Sneak Attack** counts any other conscious party member as being "within 5 feet of the target".
- **Speed and size** aren't stored. Monsters have neither, and characters get speed from their race only in the wizard.

That's most of the open TODO items under Combat and Magic.

## Goals

- **A square grid** with 5-foot squares (PHB ch. 9, *Variant: Playing on a Grid*). Every combatant has a square, and a Large creature takes 2×2 (questions 1 and 2).
- **Movement on your turn:** up to your speed, split around your action as the PHB allows. Dash doubles it, and difficult terrain costs double.
- **Range that matters:**
  - Melee needs the target within reach (5 feet, or 10 feet with a Reach weapon).
  - Ranged attacks have a normal and a long range, with disadvantage at long range or when a hostile creature is within 5 feet of the attacker.
  - Spells have their PHB range.
- **Opportunity attacks** when you leave a hostile creature's reach, unless you Disengaged. They use the reaction and are automatic, like the other reactions (question 6).
- **Real areas:** spheres, cubes, cones, and lines, placed by the caster. They catch everyone inside, allies too. Sculpt Spells and Careful Spell then mean something.
- **Monsters move:** each one walks toward the target its mind picks ([monster-ai.md](monster-ai.md)). Archers and casters keep their distance, and breath weapons aim their cones.
- **The rules above become real:** Sneak Attack's "an ally within 5 feet of the target", Prone's ranged disadvantage, Hide, Disengage, and the map-bound monster traits.

## Non-goals for now

- **Line of sight and lighting.** Walls block movement and give cover, but there's no fog of war and no darkvision.
- **Flying, burrowing, climbing, and swimming.**
- **Drawing your own maps.** Maps come from the adventure's code, like scenes do.
- **Hex grids, gridless play, and 3D.**

## Rules (pure functions in `dndcore`, with tests)

A new `dnd/battle_map.hpp`:
- `BattleMap`: width, height, and per-square terrain (open, difficult, or wall).
- `distance_ft(a, b)`: each square counts as 5 feet, diagonals included (question 3).
- `path_cost(map, from, to, occupied)`: the cheapest walk, around walls and other creatures. You can pass through an ally's square but not an enemy's, and you can't end in either.
- `squares_in_area(shape, origin, direction, size)`: which squares a sphere, cube, cone, or line covers, using the DMG's template rule (a square is in when at least half of it is covered).
- `cover(map, from, to)`: none, half, or three-quarters, from walls and creatures in between.

In `Encounter`:
- **Positions** live on `Combatant`, along with the movement left this turn.
- **A new action, `move(path)`**, checks the cost, triggers opportunity attacks, and logs "Clark moves 25 ft."
- **The target lists** (`attack_targets`, `spell_target_candidates`, and the bonus-action targets) filter by reach and range.
- **An encounter with no map** keeps today's rules (question 4). The existing tests then stay valid as they are.

**Data:** a migration adds `Speed` and `Size` to `Monsters`, `Range` and `LongRange` to weapon stats, and `RangeFt` plus an area shape and size to `Spells`. Character speed comes from the race (Dwarves and Halflings 25, everyone else 30).

## UI

- **The combat screen gets a map:** a `QGraphicsView` grid with a token per combatant, beside the participants table. On narrow windows it moves into a tab.
- **On your turn:**
  - The squares you can reach are shaded. Click one to move there.
  - Click an enemy to target it, or use the existing target lists.
  - An area spell shows its template under the cursor before you cast.
- **Monster turns** animate their moves briefly, and the log says where they went.
- **Hovering a token** shows the same status tooltip as the table.

## Build phases

1. **Grid rules and movement:**
   - `BattleMap`, distance, paths, positions, and speed and size data.
   - `move`, Dash, Disengage, reach, weapon range, and opportunity attacks.
   - Monsters walk to their target before attacking.
   - Placement: the party starts on one edge and the monsters on the other. Surprise and Choice scenes can change that later.
   - Tested in `dndcore` with scripted dice, with the UI unchanged except for a "position" column.
2. **The map on the combat screen:** tokens, click to move, click to target, and reachable squares shaded. Combat Encounter and adventures both use it. Each fight gets an open 16×12 room until phase 4.
3. **Areas, cover, and range:**
   - Area templates for spells and breath weapons, catching allies too.
   - Sculpt Spells and Careful Spell become real.
   - Half and three-quarters cover, long-range disadvantage, and disadvantage for shooting in melee.
   - Sneak Attack checks for an ally within 5 feet, and Prone's ranged disadvantage applies.
4. **Terrain and what it unlocks:**
   - Adventure fights get hand-made maps (walls, pillars, difficult terrain) built with helpers in `adventure.cpp`.
   - Hide, Ready, Nimble Escape, Charge, and Pounce.
   - The Protection fighting style.
   - *Spiritual Weapon*, *Spirit Guardians*, and *Moonbeam* become automated.

Phase 1 isn't released on its own, since the app doesn't use it until phase 2. Each phase after that is playable and released on its own.

## Open questions

1. **Grid or zones:**
   - **(a) Recommended:** a square grid. It's the 2014 rules' own variant, every distance in the books works as written, and areas and opportunity attacks fall out of it.
   - **(b)** Zones (engaged / near / far). This is cheaper and closer to theater of the mind. But every spell's range and area needs its own conversion, and that's the same guesswork `MaxTargets` is today.
2. **Creature size:**
   - **(a) Recommended:** Medium and smaller take one square, Large 2×2, and Huge 3×3. The ogres, giants, and dragons then take up room on the map.
   - **(b)** Every creature takes one square.
3. **Diagonals:**
   - **(a) Recommended:** every square counts as 5 feet, diagonals included, as the DMG (ch. 8) describes the PHB's grid. It's simple to read off the map.
   - **(b)** The DMG's optional 5-10-5 rule: every second diagonal costs 10 feet.
4. **Fights without a map:**
   - **(a) Recommended:** the app always uses the map, but an `Encounter` with no map keeps today's assumptions. The ~5,000 lines of tests that build an `Encounter` stay valid, and new tests opt in.
   - **(b)** A "theater of the mind" checkbox in the app that keeps the old rules. This is more choice, but two rule sets to playtest.
5. **How monsters move:**
   - **(a) Recommended:** the mind still picks the target, but a target the creature can't reach this turn weighs half. Melee monsters close in and attack. Archers and casters stay at range, stepping back first if someone is next to them (Cunning and Tactical only, since they take the opportunity attack into account).
   - **(b)** Always toward the nearest enemy, ignoring the mind's weights.
6. **Opportunity attacks by characters:**
   - **(a) Recommended:** automatic, under the existing reactions checkbox, as with *Shield* and Uncanny Dodge.
   - **(b)** Ask each time. This means a pop-up in the middle of a monster's turn, which the app avoids today.
7. **Moving your character:**
   - **(a) Recommended:** click a shaded square, and the token takes the cheapest path, provoking any opportunity attacks along the way. You can move several times per turn until your speed runs out.
   - **(b)** Click each square of the path. This allows exact routes around enemies, but it's slower.
