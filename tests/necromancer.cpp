// SPDX-License-Identifier: GPL-3.0-or-later
// All thirty Necromancer skills, cast as a player casts them (cmd::UseSkill through World::tick) at monsters in an
// open field: each does what it says. Then Iron Golem's item through the save.
#include <gamedata_load.hpp>
#include <world.hpp>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
using namespace d2d::game;
using namespace d2d::d2s;
namespace rule = d2d::rules;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #x); std::fflush(stdout); } } while (0)

static Level make_open_level() {
    Level area;
    area.id = 2; area.ds1 = d2d::ds1::Map(48, 48, 0, 1); area.walk.assign(240 * 240, 0);
    return area;
}
struct Field {
    const GameData& d;
    Level area = make_open_level();
    World w;
    std::uint32_t now = 1000;
    rule::Rng rng{ 4242 };
    explicit Field(const GameData& data, int level = 40, int points = 10) : d(data), w(&data, -1, -1) {
        rule::Rng seed{ 11 };
        auto made = new_character(d, kNecromancer, "Necro", false, true, seed);
        Character c;
        c.name = made.header.name; c.header = made.header; c.character_class = kNecromancer; c.stats = made.stats;
        c.expansion = true;
        c.stats.values[kLevel] = level; c.stats.values[kEne] = 100;
        c.stats.values[kLife] = c.stats.values[kMaxLife] = 2000 << 8; c.stats.values[kMana] = c.stats.values[kMaxMana] = 2000 << 8;
        for (int i = 0; i < 30; ++i) c.stats.skills[std::size_t(i)] = std::uint8_t(points);
        w.character = c;
        w.arrive(&area, 20.f, 20.f, "necro");
        w.fight.mon_level = &area;
        w.fight.update_fighters(now);
    }
    int id(const char* name) const { const auto* row = w.fight.skill_named(name); CHECK(row); return row->id; }
    Monster& put(float x, float y, int life = 20000, bool dead = false, const char* type = "zombie1") {
        auto m = make_monster(d, d.monsters.row(type), x, y, rng, 0);
        m.id = w.fight.next_id++;
        m.stats.hit_points = m.hit_points = life; m.sighted = true;
        if (dead) { m.hit_points = 0; m.mode = "DD"; }
        w.fight.monsters.push_back(m);
        return w.fight.monsters.back();
    }
    // One of the hero's level that hits hard and comes straight on (a level 1 one hits a level 40 hero 5 times in 100).
    Monster& put_fierce(float x, float y, int blow) {
        auto& m = put(x, y, 20000, false, "skeleton1");
        auto& it = m.stats;
        it.level = 40; it.a1_min = it.a1_max = it.a2_min = it.a2_max = blow; it.to_hit = it.to_hit2 = 1 << 20;
        return m;
    }
    // What each monster has lost, its own healing aside.
    std::map<int, int> taken;
    void tick(std::vector<Command> commands = {}) {
        std::map<int, int> before;
        for (const auto& m : w.fight.monsters) before[m.id] = m.hit_points;
        now += 40; w.tick(commands, now, now - 40);
        for (const auto& m : w.fight.monsters) if (const auto was = before.find(m.id); was != before.end() && m.hit_points < was->second) taken[m.id] += was->second - m.hit_points;
    }
    void run(float seconds) { for (int i = 0; i < int(seconds * 25); ++i) tick(); }
    void cast(int skill, float x, float y, int unit = -1, float seconds = 1.6f) {
        w.character.stats.values[kMana] = w.character.stats.values[kMaxMana];
        tick({ cmd::UseSkill{ skill, x, y, unit, false } });
        run(seconds);
    }
    int lost(std::size_t i) const { const auto found = taken.find(w.fight.monsters[i].id); return found == taken.end() ? 0 : found->second; }
    int alive_pets() const { return int(std::ranges::count_if(w.fight.pets, [](const auto& p) { return p.monster.alive(); })); }
};
static std::set<std::string> passed;
static void pass(const char* name, const std::string& what) { passed.insert(name); std::printf("PASS %-18s %s\n", name, what.c_str()); std::fflush(stdout); }
static Item thing(const GameData& d, const char* code, std::vector<ItemProp> props, rule::Rng& rng) {
    auto item = rule::generate_item(d.rules, code, 30, 4, rng);
    item.identified = true; item.props = std::move(props); item.location = 0; item.slot = 0;
    return item;
}
static void lay(Field& f, Item item, float x, float y) {
    Loot::GroundItem g;
    g.id = f.w.loot.next_id++; g.item = std::move(item); g.x = x; g.y = y; g.now_ms = f.now;
    f.w.loot.enter(&f.area);
    f.w.loot.ground.push_back(g);
}

int main(int argc, char** argv) try {
    if (argc < 2) return 1;
    setenv("D2D_SERIAL_LOADING", "1", 1);
    auto data = load_game_data(argv[1], std::filesystem::path(argv[1]) / "LODPatch_114d.exe", 3, false);
    CHECK(data);
    auto& d = *data;

    // Missiles and bursts
    for (const char* name : { "Teeth", "Bone Spear", "Bone Spirit", "Poison Nova" }) {
        Field f(d);
        f.put(23.f, 20.f); if (std::string(name) == "Poison Nova") f.put(20.f, 22.f); else f.put(24.5f, 20.f);
        f.cast(f.id(name), 23.f, 20.f, f.w.fight.monsters[0].id, 4.f);
        if (f.lost(0) <= 0) std::printf("     %s: at %.1f %.1f, level %s, %zu monsters, first at %.1f %.1f mode %s, mana %d of %d, pmode %d, %zu missiles, skill level %d\n", name, f.w.player.x, f.w.player.y, f.w.level == &f.area ? "field" : "another",
            f.w.fight.monsters.size(), f.w.fight.monsters[0].unit.x, f.w.fight.monsters[0].unit.y, std::string(f.w.fight.monsters[0].mode).c_str(), int(f.w.character.stats.values[kMana] >> 8), int(f.w.character.stats.values[kMaxMana] >> 8), f.w.fight.pmode, f.w.fight.missiles.size(), f.w.fight.skill_level(f.id(name)));
        CHECK(f.lost(0) > 0);
        if (std::string(name) == "Bone Spear" || std::string(name) == "Poison Nova") CHECK(f.lost(1) > 0);   // through the first
        pass(name, std::to_string(f.lost(0)) + " / " + std::to_string(f.lost(1)) + " life");
    }
    {   // Bone Spirit finds its own way to one it wasn't aimed at
        Field f(d);
        f.put(24.f, 22.f);
        f.cast(f.id("Bone Spirit"), 25.f, 20.f, -1, 4.f);
        std::printf("     Bone Spirit at empty ground, a zombie aside: %d\n", f.lost(0));
    }
    {
        Field f(d);
        f.w.character.stats.values[kDex] = 300; f.w.character.stats.values[kStr] = 100;
        auto dagger = thing(d, "dgr", {}, f.rng); dagger.location = item_location::kEquipped; dagger.slot = body_location::kRightArm;
        dagger.durability = dagger.max_durability = 50;
        f.w.character.items.push_back(dagger);
        f.put(21.f, 20.f);
        for (int i = 0; i < 12 && f.w.fight.monsters[0].poison_until <= f.now; ++i) f.cast(f.id("Poison Dagger"), f.w.fight.monsters[0].unit.x, f.w.fight.monsters[0].unit.y, f.w.fight.monsters[0].id);
        const int after = f.lost(0);
        CHECK(f.w.fight.monsters[0].poison_until > f.now);
        f.run(2.f); CHECK(f.lost(0) > after);
        pass("Poison Dagger", std::to_string(after) + " then " + std::to_string(f.lost(0)));
    }
    for (const char* name : { "Corpse Explosion", "Poison Explosion" }) {
        Field f(d);
        auto& body = f.put(23.f, 20.f, 1000, true); body.stats.hit_points = 1000;
        f.put(23.8f, 20.f);
        if (std::string(name) == "Poison Explosion") f.put(23.f, 18.9f);                 // the clouds go every way
        f.cast(f.id(name), 23.f, 20.f, -1, 3.f);
        if (f.w.fight.monsters.size() > 2) CHECK(f.lost(2) > 0);
        CHECK(f.lost(1) > 0); CHECK(f.w.fight.monsters[0].corpse_used);
        pass(name, std::to_string(f.lost(1)) + " life");
        const auto mana = f.w.character.stats.values[kMana];
        f.w.character.stats.values[kMana] = f.w.character.stats.values[kMaxMana];
        f.tick({ cmd::UseSkill{ f.id(name), 23.f, 20.f, -1, false } });
        f.run(1.f); (void)mana;
        CHECK(f.w.character.stats.values[kMana] == f.w.character.stats.values[kMaxMana]);      // no corpse: nothing paid
    }

    // Curses: on those in reach, one at a time, each with its work
    for (const char* name : { "Amplify Damage", "Dim Vision", "Weaken", "Iron Maiden", "Terror", "Confuse", "Life Tap", "Attract", "Decrepify", "Lower Resist" }) {
        Field f(d);
        f.put(26.f, 20.f); f.put(26.f, 20.6f); f.put(27.f, 20.f); f.put(40.f, 40.f);
        const int skill = f.id(name);
        const auto before = f.w.fight.target_of(0);
        f.cast(skill, 26.f, 20.f, f.w.fight.monsters[0].id, 1.2f);
        const auto& mark = f.w.fight.monsters[0].curse;
        CHECK(mark.skill == skill && mark.until > f.now);
        CHECK(f.w.fight.monsters[3].curse.skill < 0);
        const std::string n = name;
        if (n != "Attract" && n != "Confuse") CHECK(f.w.fight.monsters[1].curse.skill == skill);
        const auto after = f.w.fight.target_of(0);
        const float way = std::hypot(f.w.fight.monsters[0].unit.x - f.w.player.x, f.w.fight.monsters[0].unit.y - f.w.player.y);
        f.run(4.f);
        const float later = std::hypot(f.w.fight.monsters[0].unit.x - f.w.player.x, f.w.fight.monsters[0].unit.y - f.w.player.y);
        if (n == "Amplify Damage") CHECK(after.res[0] == before.res[0] - 100);
        if (n == "Decrepify") CHECK(after.res[0] == before.res[0] - 50);
        if (n == "Lower Resist") CHECK(after.res[2] < before.res[2] && after.res[3] < before.res[3] && after.res[4] < before.res[4] && after.res[5] < before.res[5]);
        if (n == "Terror") CHECK(later > way);                                         // it runs
        if (n == "Iron Maiden") CHECK(f.w.fight.monsters[0].reflect_pct > 0);
        char line[120]; std::snprintf(line, sizeof line, "%.0f s left, way %.1f -> %.1f, physical %d -> %d, speed %d", double(mark.until - f.now) / 1000, way, later, before.res[0], after.res[0], f.w.fight.monsters[0].speed_pct);
        pass(name, line);
    }
    {   // Life Tap: a blow landed on the cursed heals the striker
        Field f(d);
        f.put(21.f, 20.f);
        f.cast(f.id("Life Tap"), 21.f, 20.f, f.w.fight.monsters[0].id, 1.f);
        f.w.character.stats.values[kLife] = 1000 << 8;
        rule::Blow blow; blow.hit = true; blow.phys = blow.damage = 200;
        f.w.fight.land(0, blow, true, f.now);
        CHECK(f.w.character.stats.values[kLife] > (1050 << 8));
        std::printf("     Life Tap gave %d for 200\n", int(f.w.character.stats.values[kLife] >> 8) - 1000);
    }
    {   // Iron Maiden: what it does to a skeleton comes back on it
        Field f(d);
        f.put_fierce(21.f, 20.f, 50);
        f.cast(f.id("Iron Maiden"), 21.f, 20.f, f.w.fight.monsters[0].id, 1.f);
        f.w.character.stats.values[kDex] = 0;
        f.run(8.f);
        std::printf("     Iron Maiden returned %d for %d\n", f.lost(0), 2000 - int(f.w.character.stats.values[kLife] >> 8));
        CHECK(f.lost(0) > 0);
    }

    // What the cursed do: confused ones strike each other, an attractive one is struck by the rest, the blinded don't come
    for (const char* name : { "Confuse", "Attract", "Dim Vision", "" }) {
        Field f(d);
        for (const auto& [x, y] : { std::pair{ 26.f, 20.f }, { 26.8f, 20.f }, { 26.f, 20.8f }, { 26.8f, 20.8f }, { 27.5f, 20.4f } }) f.put_fierce(x, y, 50);
        if (*name) f.cast(f.id(name), 26.4f, 20.4f, f.w.fight.monsters[0].id, .6f);
        f.run(8.f);
        int all = 0; float nearest = 99;
        for (std::size_t i = 0; i < 5; ++i) { all += f.lost(i); nearest = std::min(nearest, std::hypot(f.w.fight.monsters[i].unit.x - f.w.player.x, f.w.fight.monsters[i].unit.y - f.w.player.y)); }
        std::printf("     %s: %d dealt among themselves, nearest %.1f\n", *name ? name : "no curse", all, nearest);
        if (std::string(name) == "Confuse" || std::string(name) == "Attract") CHECK(all > 0);
        if (std::string(name) == "Dim Vision") CHECK(nearest > 3.f);
        if (!*name) CHECK(all == 0 && nearest < 2.f);
    }
    {   // weakened ones hit for less, decrepit ones too
        std::map<std::string, std::int64_t> hurt;
        for (const char* name : { "", "Weaken", "Decrepify" }) {
            Field f(d);
            f.put_fierce(21.f, 20.f, 100);
            if (*name) f.cast(f.id(name), 21.f, 20.f, f.w.fight.monsters[0].id, .6f);
            std::int64_t most = 0;
            for (int i = 0; i < 25 * 8; ++i) { const auto was = f.w.character.stats.values[kLife]; f.tick(); most = std::max(most, was - f.w.character.stats.values[kLife]); }
            hurt[name] = most >> 8;
            std::printf("     a 100 blow%s%s: %d\n", *name ? " under " : "", name, int(most >> 8));
        }
        CHECK(hurt["Weaken"] > 0 && hurt["Weaken"] < hurt[""] && hurt["Decrepify"] > 0 && hurt["Decrepify"] < hurt[""]);
    }

    // Bone
    {
        Field f(d);
        f.cast(f.id("Bone Armor"), 20.f, 20.f);
        bool up = false;
        for (const auto& state : f.w.fight.self_states) up = up || state.skill == f.id("Bone Armor");
        CHECK(up);
        f.put_fierce(20.8f, 20.f, 1);
        const auto life = f.w.character.stats.values[kLife];
        f.run(5.f);
        CHECK(f.w.character.stats.values[kLife] >= life);                              // the armour took it
        f.w.fight.self_states.clear(); f.run(15.f);
        CHECK(f.w.character.stats.values[kLife] < life);                               // and without it
        pass("Bone Armor", "up, took the zombie's blows");
    }
    for (const char* name : { "Bone Wall", "Bone Prison" }) {
        Field f(d);
        f.put(25.f, 20.f);
        f.cast(f.id(name), 25.f, 20.f, std::string(name) == "Bone Prison" ? f.w.fight.monsters[0].id : -1, 1.f);
        const int pieces = f.alive_pets();
        CHECK(pieces >= (std::string(name) == "Bone Prison" ? 8 : 5));
        float x0 = 99, x1 = 0, y0 = 99, y1 = 0;
        for (const auto& p : f.w.fight.pets) { x0 = std::min(x0, p.monster.unit.x); x1 = std::max(x1, p.monster.unit.x); y0 = std::min(y0, p.monster.unit.y); y1 = std::max(y1, p.monster.unit.y); }
        const float mx = f.w.fight.monsters[0].unit.x;
        f.run(4.f);
        if (std::string(name) == "Bone Prison") CHECK(std::abs(f.w.fight.monsters[0].unit.x - mx) < 2.5f);
        const int left = f.alive_pets();
        f.run(24.f); CHECK(f.alive_pets() == 0);
        char line[120]; std::snprintf(line, sizeof line, "%d pieces over %.1f x %.1f, %d after 4 s, gone in time", pieces, x1 - x0, y1 - y0, left);
        pass(name, line);
    }

    // The dead that serve
    for (const char* name : { "Raise Skeleton", "Raise Skeletal Mage", "Revive" }) {
        Field f(d);
        f.put(22.f, 20.f, 400, true); f.put(22.f, 21.f, 400, true); f.put(25.f, 20.f);
        f.cast(f.id(name), 22.f, 20.f, -1, 1.5f);
        CHECK(f.alive_pets() == 1 && f.w.fight.monsters[0].corpse_used);
        f.cast(f.id(name), 22.f, 21.f, -1, 1.5f);
        CHECK(f.alive_pets() == 2);
        f.run(10.f);
        CHECK(f.lost(2) > 0);
        pass(name, "two raised, " + std::to_string(f.lost(2)) + " dealt");
    }
    {   // the looks by mastery, a mage's by its element
        std::map<std::string, std::set<std::string>> looks;
        for (const int points : { 1, 10 }) {
            Field f(d, 40, points);
            for (int i = 0; i < 20; ++i) {
                f.put(22.f, 20.f, 400, true);
                f.w.fight.summon(*f.w.fight.skill_named("Raise Skeleton"), points, 22.f, 20.f, f.now);
                f.w.fight.monsters.clear();
                CHECK(!f.w.fight.pets.empty());
                const auto& comp = f.w.fight.pets.back().monster.npc.comp;
                looks["skeleton " + std::to_string(points)].insert(comp[0] + "/" + comp[1] + "/" + comp[5] + "/" + comp[7]);
                f.put(22.f, 20.f, 400, true);
                f.w.fight.summon(*f.w.fight.skill_named("Raise Skeletal Mage"), points, 22.f, 20.f, f.now);
                f.w.fight.monsters.clear();
                const auto& mage = f.w.fight.pets.back();
                static constexpr const char* kElement[] = { "pos", "cld", "fir", "lht" };
                CHECK(mage.monster.npc.comp[11] == kElement[mage.variant] && mage.monster.npc.comp[12] == kElement[mage.variant]);
            }
        }
        for (const auto& [who, all] : looks) { std::printf("     %s:", who.c_str()); for (const auto& one : all) std::printf(" %s", one.c_str()); std::puts(""); }
        CHECK(looks["skeleton 1"] != looks["skeleton 10"]);
    }

    // Golems
    const auto golem = [&](const char* name) {
        auto f = std::make_unique<Field>(d);
        f->put(24.f, 20.f, 20000, false, "fallen1");
        if (std::string(name) == "IronGolem") lay(*f, thing(d, "lsd", { { kColdMinDamage, 0, 5 }, { kColdMaxDamage, 0, 9 }, { kColdLength, 0, 50 } }, f->rng), 22.f, 20.f);
        f->cast(f->id(name), 22.f, 20.f, -1, 1.f);
        CHECK(f->alive_pets() == 1);
        return f;
    };
    for (const char* name : { "Clay Golem", "BloodGolem", "IronGolem", "FireGolem" }) {
        auto f = golem(name);
        f->w.character.stats.values[kLife] = 1000 << 8;
        auto& pet = f->w.fight.pets[0];
        const int ar = f->w.fight.pet_attack_stats(pet).to_hit;
        pet.monster.hit_points = pet.monster.stats.hit_points / 2;
        const int half = pet.monster.hit_points;
        bool slowed = false, chilled = false;
        for (int i = 0; i < 25 * 15; ++i) { f->tick(); slowed = slowed || f->w.fight.monsters[0].slow_until > f->now; chilled = chilled || f->w.fight.monsters[0].chill_until > f->now; }
        CHECK(f->lost(0) > 0);
        if (std::string(name) == "Clay Golem") CHECK(slowed && f->w.fight.monsters[0].slow_speed > 0);
        else CHECK(!slowed);
        if (std::string(name) == "BloodGolem") CHECK(f->w.fight.pets[0].monster.hit_points > half && f->w.character.stats.values[kLife] > (1000 << 8));
        if (std::string(name) == "IronGolem") CHECK(chilled && f->w.loot.ground.empty());
        char line[160]; std::snprintf(line, sizeof line, "%d dealt, attack rating %d, its life %d -> %d, mine 1000 -> %d%s", f->lost(0), ar, half, f->w.fight.pets.empty() ? 0 : f->w.fight.pets[0].monster.hit_points,
                                                   int(f->w.character.stats.values[kLife] >> 8), slowed ? ", slowed" : "");
        pass(name, line);
    }
    {   // a struck Clay Golem slows its striker, by its own event
        auto f = golem("Clay Golem");
        auto foe = f->w.fight.pet_foe(f->w.fight.pets[0]);
        CHECK(foe.clay_slow > 0);
        f->w.fight.pets[0].slow = 0;                                                   // its own blows slow no one now
        f->w.fight.pets[0].monster.stats.hit_points = f->w.fight.pets[0].monster.hit_points = 20000;
        CHECK(!f->w.fight.pet_foe(f->w.fight.pets[0]).clay_slow);
        foe.fighter.defense = 0;
        int struck = 0;
        for (int i = 0; i < 25 * 20 && !struck; ++i) { f->w.fight.pets[0].slow = 0; f->w.fight.monsters[0].slow_until = 0; f->w.fight.pets[0].slow = foe.clay_slow; const int mine = f->w.fight.pets[0].monster.hit_points; f->tick(); struck = f->w.fight.pets[0].monster.hit_points < mine && f->w.fight.monsters[0].slow_until > f->now; }
        CHECK(struck);
    }
    {   // Iron Golem: metal only, nothing spent without; the item's stats its own; the save keeps it and raises it again
        Field f(d);
        const int iron = f.id("IronGolem");
        lay(f, thing(d, "lea", {}, f.rng), 22.f, 20.f);                                 // leather
        f.cast(iron, 22.f, 20.f);
        CHECK(f.alive_pets() == 0 && f.w.loot.ground.size() == 1);
        CHECK(f.w.character.stats.values[kMana] == f.w.character.stats.values[kMaxMana]);
        auto hidden = thing(d, "lsd", {}, f.rng); hidden.identified = false;
        lay(f, hidden, 22.5f, 20.f);
        f.cast(iron, 22.5f, 20.f); CHECK(f.alive_pets() == 0);
        f.w.loot.ground.clear();
        lay(f, thing(d, "plt", { { kFireResist, 0, 30 }, { kMaxLife, 0, 50 }, { 151, 120, 3 } }, f.rng), 22.f, 20.f);   // Meditation, as a runeword gives
        f.cast(iron, 22.f, 20.f);
        CHECK(f.alive_pets() == 1 && f.w.loot.ground.empty() && f.w.fight.pets[0].golem);
        const int with = f.w.fight.pet_foe(f.w.fight.pets[0]).fighter.defense, res = f.w.fight.pets[0].res[0], life = f.w.fight.pets[0].monster.stats.hit_points;
        const auto item = f.w.fight.pets[0].golem->item;
        CHECK(item.defense > 0);
        lay(f, thing(d, "dgr", {}, f.rng), 22.f, 20.f);
        const int thorns = f.w.fight.pet_foe(f.w.fight.pets[0]).fighter.thorns_pct;
        CHECK(thorns > 0);
        f.cast(iron, 22.f, 20.f);                                                       // another takes its place
        CHECK(f.alive_pets() == 1 && f.w.fight.pets.back().golem->item.code == "dgr");
        CHECK(with > f.w.fight.pet_foe(f.w.fight.pets.back()).fighter.defense && res - f.w.fight.pets.back().res[0] == 30 && life > f.w.fight.pets.back().monster.stats.hit_points);

        auto header = f.w.character.header; header.level = 40;
        const std::optional<Item> kept = item, none;
        const std::vector<Item> no_items;
        const auto bytes = write_save({}, header, f.w.character.stats, f.w.character.items, *d.item_tables, &no_items, &no_items, &kept);
        const auto back = parse_golem(bytes, *d.item_tables);
        CHECK(back.item && back.item->code == "plt" && back.item->props.size() == item.props.size() && back.end == bytes.size());
        const auto again = write_save(bytes, header, f.w.character.stats, f.w.character.items, *d.item_tables, &no_items, &no_items, &kept);
        CHECK(again.size() == bytes.size());
        const auto gone = write_save(bytes, header, f.w.character.stats, f.w.character.items, *d.item_tables, &no_items, &no_items, &none);
        CHECK(!parse_golem(gone, *d.item_tables).item && parse_items(gone, *d.item_tables).size() == f.w.character.items.size());
        Field next(d);
        next.w.character.golem_item = back.item;
        next.run(1.f);
        CHECK(next.alive_pets() == 1 && next.w.fight.pets[0].golem && next.w.fight.pets[0].golem->item.code == "plt" && !next.w.character.golem_item);
        Field unskilled(d, 40, 0);
        unskilled.w.character.golem_item = back.item;
        unskilled.run(1.f);
        CHECK(unskilled.alive_pets() == 0 && unskilled.w.character.golem_item);         // it waits in the save
        std::printf("     Iron Golem of plate: defence %d, fire %d, life %d, thorns %d %%\n", with, res, life, thorns);
    }

    // The passives
    {
        const auto skeleton = [&](const char* skill, int points) {
            Field f(d, 40, 1);
            const auto& ids = d.skills.class_ids[2];
            const auto at = std::ranges::find(ids, f.id(skill));
            f.w.character.stats.skills[std::size_t(at - ids.begin())] = std::uint8_t(points);
            f.w.fight.update_fighters(f.now);
            f.put(22.f, 20.f, 400, true);
            f.w.fight.summon(*f.w.fight.skill_named("Raise Skeleton"), 5, 22.f, 20.f, f.now);
            f.w.fight.summon(*f.w.fight.skill_named("Clay Golem"), 5, 22.f, 22.f, f.now);
            CHECK(f.w.fight.pets.size() == 2);
            const auto& bones = f.w.fight.pets[0], &clay = f.w.fight.pets[1];
            return std::array<int, 6>{ bones.monster.stats.hit_points, bones.monster.stats.a1_max, clay.monster.stats.hit_points, clay.monster.stats.to_hit, bones.res[0], clay.speed_pct };
        };
        const auto bare = skeleton("Skeleton Mastery", 0), mastery = skeleton("Skeleton Mastery", 20), golems = skeleton("Golem Mastery", 20), resist = skeleton("Summon Resist", 20);
        CHECK(mastery[0] > bare[0] && mastery[1] > bare[1]); pass("Skeleton Mastery", "life " + std::to_string(bare[0]) + " -> " + std::to_string(mastery[0]));
        CHECK(golems[2] > bare[2] && golems[3] > bare[3] && golems[5] > bare[5]); pass("Golem Mastery", "life " + std::to_string(bare[2]) + " -> " + std::to_string(golems[2]) + ", speed +" + std::to_string(golems[5]));
        CHECK(resist[4] > bare[4]); pass("Summon Resist", std::to_string(bare[4]) + " -> " + std::to_string(resist[4]));
    }
    std::printf("PASS necromancer: %zu skills\n", passed.size());
    CHECK(passed.size() == 30);
    return failures ? 1 : 0;
} catch (const std::exception& error) { std::fprintf(stderr, "FAIL: %s\n", error.what()); return 1; }
