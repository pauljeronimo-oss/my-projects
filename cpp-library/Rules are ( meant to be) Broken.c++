// Rulebreaker v3 - RAYLIB (graphics) edition.
// Same game and same rules as the console version, but drawn in a window.
//
// Build (Windows, MinGW / the compiler that comes with the raylib installer):
//   g++ rulebreaker_raylib.cpp -o rulebreaker.exe -std=c++17 -O2 -I<raylib>/src -L<raylib>/src -lraylib -lopengl32 -lgdi32 -lwinmm
//
// Controls: W/A/S/D or arrow keys = move,  M = sound on/off,  R = restart,  Esc = quit
//
// SOUND: by default the game uses built-in beep/boop tunes (no files needed).
//   To use your own .wav files instead, set USE_CUSTOM_WAVS = true (see the Sound section below),
//   and put .wav files in a folder called "sounds" next to the .exe, named after the event:
//   pickup, exit_open, poison, hit, smash, descend, rule_change, die, win
//   (you can add numbered variants: pickup1.wav, pickup2.wav ... one is picked at random)
// Events without a .wav file always get the built-in beep tune.
//
// GOAL:   On every floor, collect ALL the pastelia (+) to unlock the exit, then reach the
//         open exit. Survive FINAL_FLOOR floors to win. Walk into an enemy to kill it.
//         Poison hurts you AND kills enemies that step on it. Every few turns the game changes one of its own rules.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "raylib.h"
using namespace std;

struct Pos { int x, y; };
struct Enemy { Pos p; };

struct Game;

// ---------- Rule interface: every rule is a swappable object ----------
struct Rule {
    virtual ~Rule() = default;
    virtual string name() const = 0;
    virtual string blurb() const = 0;

    virtual void onActivate(Game&) {}                          // rule starts
    virtual void onDeactivate(Game&) {}                        // rule ends
    virtual char remapInput(char c) const { return c; }        // input hook
    virtual bool moveEnemy(Game&, Enemy&) { return false; }    // enemy AI hook (true = handled)
    virtual void afterTurn(Game&) {}                           // world-effect hook
    virtual int visionRadius() const { return 99; }            // how far the player sees
    virtual int modifyItemEffect(int hpDelta) const { return hpDelta; }  // item hook
    virtual string activateMessage() const { return ""; }      // message shown when the rule starts
};

unique_ptr<Rule> makeRandomRule(mt19937& rng, const vector<unique_ptr<Rule>>& active);

// ---------- Game state ----------
struct Game {
    static constexpr int RULE_INTERVAL = 10;  // turns between rule changes (was 6) - raise it for more time
    static constexpr int MAX_RULES = 2;       // rules active at once
    static constexpr int MAX_HP = 5;
    static constexpr int FINAL_FLOOR = 8;     // survive this many floors to win

    int W = 24, H = 10;                       // floor size grows with depth
    int floorNo = 1;
    int pasteliaCollected = 0, pasteliaNeeded = 0, pasteliaTotal = 0;  // this floor / this floor / whole run
    int baseEnemies = 4;

    vector<string> map;
    Pos player{1, 1}, exitPos{22, 8};
    vector<Enemy> enemies;
    vector<unique_ptr<Rule>> rules;
    unique_ptr<Rule> nextRule;                // previewed rule, activates at the next change
    int hp = 3, turn = 0;
    string message;
    mt19937 rng{random_device{}()};

    // Sound hook: the game just says WHAT happened ("pickup", "hit", ...), main() decides how it sounds.
    function<void(const string&)> sound = [](const string&) {};

    bool inBounds(Pos p) const { return p.x >= 0 && p.x < W && p.y >= 0 && p.y < H; }
    bool walkable(Pos p) const { return inBounds(p) && map[p.y][p.x] != '#'; }
    bool isPlayer(Pos p) const { return p.x == player.x && p.y == player.y; }
    int enemyIndexAt(Pos p) const {
        for (size_t i = 0; i < enemies.size(); ++i)
            if (enemies[i].p.x == p.x && enemies[i].p.y == p.y) return (int)i;
        return -1;
    }

    // flood fill from the player: which tiles can be walked to?
    vector<vector<bool>> reachable() const {
        vector<vector<bool>> seen(H, vector<bool>(W, false));
        vector<Pos> q{player};
        seen[player.y][player.x] = true;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (size_t i = 0; i < q.size(); ++i)
            for (int k = 0; k < 4; ++k) {
                Pos n{q[i].x + dx[k], q[i].y + dy[k]};
                if (walkable(n) && !seen[n.y][n.x]) { seen[n.y][n.x] = true; q.push_back(n); }
            }
        return seen;
    }

    // build a fresh floor for floorNo (rules and turn counter carry over)
    void generateFloor() {
        W = min(40, 22 + 2 * floorNo);
        H = min(16, 9 + floorNo);
        player = {1, 1};
        exitPos = {W - 2, H - 2};
        enemies.clear();
        pasteliaCollected = 0;
        pasteliaNeeded = min(8, 2 + floorNo);
        baseEnemies = min(12, 3 + floorNo);
        int poisons = 2 + floorNo / 2;

        uniform_int_distribution<int> rx(1, W - 2), ry(1, H - 2);
        vector<vector<bool>> reach;
        do {  // regenerate until the exit can be reached
            map.assign(H, string(W, '.'));
            for (int x = 0; x < W; ++x) map[0][x] = map[H - 1][x] = '#';
            for (int y = 0; y < H; ++y) map[y][0] = map[y][W - 1] = '#';
            for (int i = 0; i < W * H / 10; ++i) map[ry(rng)][rx(rng)] = '#';
            map[player.y][player.x] = '.';
            map[exitPos.y][exitPos.x] = 'X';   // sealed until all pastelia are collected
            reach = reachable();
        } while (!reach[exitPos.y][exitPos.x]);

        // pastelia and poison only go on tiles the player can actually reach
        vector<Pos> spots;
        for (int y = 1; y < H - 1; ++y)
            for (int x = 1; x < W - 1; ++x)
                if (reach[y][x] && map[y][x] == '.' && !(x == player.x && y == player.y))
                    spots.push_back({x, y});
        shuffle(spots.begin(), spots.end(), rng);
        size_t idx = 0;
        for (int i = 0; i < pasteliaNeeded && idx < spots.size(); ++i, ++idx)
            map[spots[idx].y][spots[idx].x] = '+';
        for (int i = 0; i < poisons && idx < spots.size(); ++i, ++idx)
            map[spots[idx].y][spots[idx].x] = '-';

        for (int tries = 0; (int)enemies.size() < baseEnemies && tries < 2000; ++tries) {
            Pos p{rx(rng), ry(rng)};
            if (map[p.y][p.x] == '.' && !isPlayer(p) && enemyIndexAt(p) < 0
                && abs(p.x - player.x) + abs(p.y - player.y) > 6)
                enemies.push_back({p});
        }
    }

    void init() {
        generateFloor();
        rules.push_back(makeRandomRule(rng, rules));
        rules.back()->onActivate(*this);
        nextRule = makeRandomRule(rng, rules);
        message = "Floor 1: collect all " + to_string(pasteliaNeeded) + " pastelia (+), then reach the exit. First rule: "
                  + rules.back()->name() + " - " + rules.back()->blurb() + " " + rules.back()->activateMessage();
    }

    int visionRadius() const {
        int v = 99;
        for (auto& r : rules) v = min(v, r->visionRadius());
        return v;
    }

    // default enemy behaviour: step toward the player
    void defaultEnemyMove(Enemy& e) {
        int dx = (player.x > e.p.x) - (player.x < e.p.x);
        int dy = (player.y > e.p.y) - (player.y < e.p.y);
        Pos options[2] = {{e.p.x + dx, e.p.y}, {e.p.x, e.p.y + dy}};
        if (rng() % 2) swap(options[0], options[1]);
        for (Pos o : options)
            if ((o.x != e.p.x || o.y != e.p.y) && walkable(o) && enemyIndexAt(o) < 0) { e.p = o; return; }
    }

    void unlockExit() {
        for (auto& row : map) replace(row.begin(), row.end(), 'X', '>');
        message += " The exit is open!";
        sound("exit_open");
    }

    void pickUpItem() {
        char& c = map[player.y][player.x];
        if (c != '+' && c != '-') return;
        bool pasteli = (c == '+');
        int delta = pasteli ? 1 : -1;
        for (auto& r : rules) delta = r->modifyItemEffect(delta);  // rules may swap the effect
        hp = min((int)MAX_HP, hp + delta);
        c = '.';
        if (pasteli) {
            ++pasteliaCollected; ++pasteliaTotal;
            message += " Pasteli " + to_string(pasteliaCollected) + "/" + to_string(pasteliaNeeded)
                       + (delta > 0 ? " (+1 HP)." : " - but it hurts! (-1 HP).");
            if (pasteliaCollected == pasteliaNeeded) unlockExit();
            else sound(delta > 0 ? "pickup" : "poison");
        } else {
            message += (delta < 0) ? " Poison! (-1 HP)." : " Odd - the poison heals you (+1 HP).";
            sound(delta < 0 ? "poison" : "pickup");
        }
    }

    // 0 = nothing happened, 1 = descended to a new floor, 2 = escaped the final floor
    int checkExit() {
        char c = map[player.y][player.x];
        if (c == 'X') { message += " The exit is sealed - collect all the pastelia first."; return 0; }
        if (c != '>') return 0;
        if (floorNo >= FINAL_FLOOR) return 2;
        ++floorNo;
        hp = min((int)MAX_HP, hp + 1);
        generateFloor();
        message = " You descend to floor " + to_string(floorNo) + " (+1 HP). Collect " + to_string(pasteliaNeeded)
                  + " pastelia, then find the exit.";
        sound("descend");
        return 1;
    }

    bool die() {
        message += " You died on floor " + to_string(floorNo) + " with " + to_string(pasteliaTotal) + " pastelia collected.";
        sound("die");
        return false;
    }
    bool win() {
        message += " You escaped all " + to_string(FINAL_FLOOR) + " floors with " + to_string(pasteliaTotal) + " pastelia. You win!";
        sound("win");
        return false;
    }

    void rotateRules() {
        if ((int)rules.size() >= MAX_RULES) {
            rules.front()->onDeactivate(*this);   // oldest rule expires
            rules.erase(rules.begin());
        }
        rules.push_back(move(nextRule));          // previewed rule becomes active
        rules.back()->onActivate(*this);
        nextRule = makeRandomRule(rng, rules);    // preview the one after that
        message += " RULE CHANGE! " + rules.back()->name() + " - " + rules.back()->blurb() + " " + rules.back()->activateMessage();
        sound("rule_change");
    }

    // game fact (not a rule): an enemy that steps on poison dies, and the poison is used up
    void poisonKillsEnemies() {
        for (size_t i = 0; i < enemies.size(); ) {
            char& c = map[enemies[i].p.y][enemies[i].p.x];
            if (c == '-') {
                c = '.';
                enemies.erase(enemies.begin() + i);
                message += " An enemy stepped on poison and died!";
                sound("smash");
            } else ++i;
        }
    }

    // returns false when the game is over
    bool playTurn(char c) {
        message.clear();
        for (auto& r : rules) c = r->remapInput(c);

        Pos d{0, 0};
        if (c == 'w') d.y = -1; else if (c == 's') d.y = 1;
        else if (c == 'a') d.x = -1; else if (c == 'd') d.x = 1;
        Pos np{player.x + d.x, player.y + d.y};

        int hit = enemyIndexAt(np);
        if (hit >= 0) { enemies.erase(enemies.begin() + hit); message += " You smash an enemy!"; sound("smash"); }
        else if (walkable(np)) player = np;
        pickUpItem();
        if (hp <= 0) return die();
        int ex = checkExit();
        if (ex == 2) return win();
        if (ex == 1) return true;                 // fresh floor, enemies don't act this turn

        for (auto& e : enemies) {
            bool handled = false;
            for (auto& r : rules) if (r->moveEnemy(*this, e)) { handled = true; break; }
            if (!handled) defaultEnemyMove(e);
        }
        for (auto& r : rules) r->afterTurn(*this);
        poisonKillsEnemies();                     // enemies that stepped on poison die
        pickUpItem();                             // wind might have pushed you onto an item
        if (hp <= 0) return die();
        ex = checkExit();                         // ...or onto the exit
        if (ex == 2) return win();
        if (ex == 1) return true;

        int touch = enemyIndexAt(player);
        while (touch >= 0) {
            --hp; enemies.erase(enemies.begin() + touch);
            message += " An enemy hits you!";
            sound("hit");
            touch = enemyIndexAt(player);
        }
        if (hp <= 0) return die();

        if (++turn % RULE_INTERVAL == 0) rotateRules();
        return true;
    }
};

// ---------- Concrete rules ----------
struct ReversedControls : Rule {
    string name() const override { return "Reversed Controls"; }
    string blurb() const override { return "up is down, left is right"; }
    char remapInput(char c) const override {
        switch (c) { case 'w': return 's'; case 's': return 'w'; case 'a': return 'd'; case 'd': return 'a'; }
        return c;
    }
};

struct FleeingEnemies : Rule {
    string name() const override { return "Cowards"; }
    string blurb() const override { return "enemies run away from you"; }
    bool moveEnemy(Game& g, Enemy& e) override {
        int dx = (e.p.x > g.player.x) - (e.p.x < g.player.x);
        int dy = (e.p.y > g.player.y) - (e.p.y < g.player.y);
        Pos options[2] = {{e.p.x + dx, e.p.y}, {e.p.x, e.p.y + dy}};
        for (Pos o : options)
            if ((o.x != e.p.x || o.y != e.p.y) && g.walkable(o) && g.enemyIndexAt(o) < 0) { e.p = o; break; }
        return true;
    }
};

struct DrunkenEnemies : Rule {
    string name() const override { return "Drunken Enemies"; }
    string blurb() const override { return "enemies stumble randomly"; }
    bool moveEnemy(Game& g, Enemy& e) override {
        static const Pos dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        Pos d = dirs[g.rng() % 4];
        Pos np{e.p.x + d.x, e.p.y + d.y};
        if (g.walkable(np) && g.enemyIndexAt(np) < 0) e.p = np;
        return true;
    }
};

// Uses onActivate: the wind direction is rolled when the rule starts.
struct StrongWind : Rule {
    Pos d{1, 0};
    string dirName = "a random direction";
    bool active = false;
    string name() const override { return "Strong Wind"; }
    string blurb() const override { return "you get pushed " + dirName + " each turn"; }
    void onActivate(Game& g) override {
        static const Pos ds[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        static const char* names[4] = {"east", "west", "south", "north"};
        int i = g.rng() % 4;
        d = ds[i]; dirName = names[i]; active = true;
    }
    void afterTurn(Game& g) override {
        if (!active) return;
        Pos np{g.player.x + d.x, g.player.y + d.y};
        if (g.walkable(np)) g.player = np;
    }
};

struct Fog : Rule {
    string name() const override { return "Thick Fog"; }
    string blurb() const override { return "you only see 3 tiles around you"; }
    int visionRadius() const override { return 3; }
    string activateMessage() const override { return "We have 0 visibility - visibility is limited to 3 tiles around you!"; }
};

struct ShiftingWalls : Rule {
    string name() const override { return "Shifting Walls"; }
    string blurb() const override { return "walls slide around each turn"; }
    void afterTurn(Game& g) override {
        static const Pos dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int moved = 0, tries = 0; moved < 3 && tries < 60; ++tries) {
            int x = 1 + g.rng() % (g.W - 2), y = 1 + g.rng() % (g.H - 2);
            if (g.map[y][x] != '#') continue;
            Pos d = dirs[g.rng() % 4];
            Pos np{x + d.x, y + d.y};
            bool interior = np.x >= 1 && np.x <= g.W - 2 && np.y >= 1 && np.y <= g.H - 2;
            if (interior && g.map[np.y][np.x] == '.' && !g.isPlayer(np) && g.enemyIndexAt(np) < 0) {
                g.map[y][x] = '.';
                g.map[np.y][np.x] = '#';
                ++moved;
            }
        }
    }
};

// Pastelia hurt and poison heals - but pastelia still count toward the quota.
struct MixedUpItems : Rule {
    string name() const override { return "Mixed-up Items"; }
    string blurb() const override { return "pastelia hurt, poison heals"; }
    int modifyItemEffect(int hpDelta) const override { return -hpDelta; }
};

unique_ptr<Rule> makeRandomRule(mt19937& rng, const vector<unique_ptr<Rule>>& active) {
    while (true) {
        unique_ptr<Rule> r;
        switch (rng() % 7) {
            case 0: r = make_unique<ReversedControls>(); break;
            case 1: r = make_unique<FleeingEnemies>(); break;
            case 2: r = make_unique<DrunkenEnemies>(); break;
            case 3: r = make_unique<StrongWind>(); break;
            case 4: r = make_unique<Fog>(); break;
            case 5: r = make_unique<ShiftingWalls>(); break;
            default: r = make_unique<MixedUpItems>(); break;
        }
        bool dup = any_of(active.begin(), active.end(),
                          [&](const unique_ptr<Rule>& a) { return a->name() == r->name(); });
        if (!dup) return r;
    }
}

// ---------- Sound (raylib audio) ----------
struct BeepNote { int freq; int ms; };   // pitch in Hz, length in milliseconds
static bool soundOn = true;
static const bool USE_CUSTOM_WAVS = false;   // false = always use the built-in beep/boop tunes; true = use sounds/*.wav when they exist
static map<string, vector<Sound>> sfx;   // event name -> one or more sounds (one is picked at random)

// make a short beep tune as a raylib Sound (used when no .wav file exists for an event)
static Sound makeBeepSound(const vector<BeepNote>& notes) {
    const int rate = 44100;
    int frames = 0;
    for (auto& n : notes) frames += rate * n.ms / 1000;
    short* data = (short*)malloc(sizeof(short) * frames);
    int i = 0;
    for (auto& n : notes) {
        int len = rate * n.ms / 1000;
        for (int k = 0; k < len; ++k, ++i) {
            float fade = min(1.0f, min(k, len - k) / 200.0f);        // tiny fade in/out = no clicks
            data[i] = (short)(sinf(2.0f * 3.14159265f * n.freq * k / rate) * 9000 * fade);
        }
    }
    Wave w{};
    w.frameCount = frames; w.sampleRate = rate; w.sampleSize = 16; w.channels = 1; w.data = data;
    Sound s = LoadSoundFromWave(w);
    UnloadWave(w);
    return s;
}

static void loadSounds() {
    static const map<string, vector<BeepNote>> tunes = {
        {"pickup",      {{660, 60}, {880, 80}}},
        {"exit_open",   {{523, 90}, {659, 90}, {784, 90}, {1047, 200}}},
        {"poison",      {{220, 120}, {160, 160}}},
        {"hit",         {{160, 80}, {110, 120}}},
        {"smash",       {{320, 40}, {220, 60}}},
        {"descend",     {{392, 100}, {330, 100}, {262, 180}}},
        {"rule_change", {{700, 50}, {500, 50}, {700, 50}}},
        {"die",         {{300, 150}, {250, 150}, {200, 150}, {120, 400}}},
        {"win",         {{523, 110}, {659, 110}, {784, 110}, {1047, 110}, {784, 90}, {1047, 350}}},
    };
    for (auto& t : tunes) {
        const string& name = t.first;
        vector<string> files{"sounds/" + name + ".wav"};
        for (int i = 1; i <= 9; ++i) files.push_back("sounds/" + name + to_string(i) + ".wav");
        if (USE_CUSTOM_WAVS)
            for (auto& f : files)
                if (FileExists(f.c_str())) sfx[name].push_back(LoadSound(f.c_str()));   // your own files win
        if (sfx[name].empty()) sfx[name].push_back(makeBeepSound(t.second));        // otherwise the beep tune
    }
}

static void playSoundEvent(const string& name) {
    if (!soundOn) return;
    auto it = sfx.find(name);
    if (it == sfx.end() || it->second.empty()) return;
    static mt19937 soundRng{random_device{}()};
    PlaySound(it->second[soundRng() % it->second.size()]);
}

// ---------- Drawing ----------
static const int SCREEN_W = 1280, SCREEN_H = 720, HUD_H = 150;

// draw text wrapped to a maximum width; returns the y just below the last line
static int drawWrapped(const string& text, int x, int y, int maxW, int fontSize, Color col) {
    string line, word;
    auto flush = [&]() { if (!line.empty()) { DrawText(line.c_str(), x, y, fontSize, col); y += fontSize + 4; line.clear(); } };
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == ' ') {
            if (!word.empty()) {
                string test = line.empty() ? word : line + " " + word;
                if (MeasureText(test.c_str(), fontSize) > maxW) { flush(); line = word; }
                else line = test;
                word.clear();
            }
        } else word += text[i];
    }
    flush();
    return y;
}

static void drawGame(const Game& g, bool over) {
    int vis = g.visionRadius();
    int tile = min(48, min(SCREEN_W / g.W, (SCREEN_H - HUD_H - 10) / g.H));
    int ox = (SCREEN_W - tile * g.W) / 2, oy = HUD_H;
    float t = (float)GetTime();

    for (int y = 0; y < g.H; ++y) {
        for (int x = 0; x < g.W; ++x) {
            int px = ox + x * tile, py = oy + y * tile;
            int cx = px + tile / 2, cy = py + tile / 2;
            Pos p{x, y};
            if (max(abs(x - g.player.x), abs(y - g.player.y)) > vis) {   // fog: you can't see this tile
                DrawRectangle(px, py, tile, tile, Color{8, 8, 12, 255});
                continue;
            }
            char c = g.map[y][x];
            if (c == '#') {                                              // wall
                DrawRectangle(px, py, tile, tile, Color{70, 74, 92, 255});
                DrawRectangle(px + 2, py + 2, tile - 4, tile - 4, Color{92, 97, 120, 255});
            } else {                                                     // floor
                DrawRectangle(px, py, tile, tile, ((x + y) % 2) ? Color{28, 30, 40, 255} : Color{32, 34, 46, 255});
            }
            if (c == '+') {                                              // pasteli (gold, bobbing)
                float bob = sinf(t * 4 + x) * tile * 0.05f;
                DrawCircle(cx, (int)(cy + bob), tile * 0.30f, Color{255, 200, 40, 255});
                DrawCircle(cx, (int)(cy + bob), tile * 0.18f, Color{255, 232, 130, 255});
            } else if (c == '-') {                                       // poison (purple bottle)
                DrawCircle(cx, cy + tile / 8, tile * 0.26f, Color{150, 60, 200, 255});
                DrawRectangle(cx - tile / 10, cy - tile / 3, tile / 5, tile / 4, Color{200, 160, 230, 255});
            } else if (c == 'X') {                                       // sealed exit
                DrawRectangle(px + 3, py + 3, tile - 6, tile - 6, Color{120, 40, 40, 255});
                DrawLine(px + 6, py + 6, px + tile - 6, py + tile - 6, Color{255, 120, 120, 255});
                DrawLine(px + tile - 6, py + 6, px + 6, py + tile - 6, Color{255, 120, 120, 255});
            } else if (c == '>') {                                       // open exit (pulsing green)
                int pulse = (int)(sinf(t * 5) * 40);
                DrawRectangle(px + 3, py + 3, tile - 6, tile - 6, Color{40, (unsigned char)(170 + pulse), 80, 255});
                DrawTriangle(Vector2{(float)(px + tile * 0.35f), (float)(py + tile * 0.25f)},
                             Vector2{(float)(px + tile * 0.35f), (float)(py + tile * 0.75f)},
                             Vector2{(float)(px + tile * 0.75f), (float)(py + tile * 0.5f)}, WHITE);
            }
            if (g.enemyIndexAt(p) >= 0) {                                // enemy
                DrawRectangle(px + tile / 8, py + tile / 8, tile * 3 / 4, tile * 3 / 4, Color{210, 50, 50, 255});
                DrawCircle(cx - tile / 6, cy - tile / 12, tile / 10.0f, WHITE);
                DrawCircle(cx + tile / 6, cy - tile / 12, tile / 10.0f, WHITE);
                DrawCircle(cx - tile / 6, cy - tile / 12, tile / 20.0f, BLACK);
                DrawCircle(cx + tile / 6, cy - tile / 12, tile / 20.0f, BLACK);
            }
            if (g.isPlayer(p)) {                                         // player
                DrawCircle(cx, cy, tile * 0.38f, Color{60, 190, 230, 255});
                DrawCircle(cx - tile / 8, cy - tile / 10, tile / 11.0f, WHITE);
                DrawCircle(cx + tile / 8, cy - tile / 10, tile / 11.0f, WHITE);
                DrawCircle(cx - tile / 8, cy - tile / 10, tile / 22.0f, BLACK);
                DrawCircle(cx + tile / 8, cy - tile / 10, tile / 22.0f, BLACK);
            }
        }
    }

    // ----- HUD -----
    DrawRectangle(0, 0, SCREEN_W, HUD_H - 4, Color{16, 17, 24, 255});
    DrawText(TextFormat("Floor %d / %d", g.floorNo, Game::FINAL_FLOOR), 20, 10, 28, RAYWHITE);
    DrawText(TextFormat("Pastelia %d / %d", g.pasteliaCollected, g.pasteliaNeeded), 220, 10, 28, Color{255, 200, 40, 255});
    DrawText("HP", 460, 12, 24, RAYWHITE);
    for (int i = 0; i < Game::MAX_HP; ++i)
        DrawCircle(520 + i * 30, 25, 11, i < g.hp ? Color{230, 50, 70, 255} : Color{60, 60, 70, 255});
    DrawText(TextFormat("Turn %d", g.turn), 700, 12, 24, LIGHTGRAY);
    DrawText(soundOn ? "Sound: ON  (M)" : "Sound: OFF (M)", 1010, 12, 22, GRAY);

    string active = "Active rules: ";
    for (auto& r : g.rules) active += "[" + r->name() + "] ";
    DrawText(active.c_str(), 20, 48, 22, Color{255, 140, 80, 255});

    int left = Game::RULE_INTERVAL - (g.turn % Game::RULE_INTERVAL);
    string next = "Next rule in " + to_string(left) + " turn" + (left == 1 ? "" : "s") + ": " + g.nextRule->name()
                  + " (" + g.nextRule->blurb() + ")";
    DrawText(next.c_str(), 20, 76, 22, left <= 2 ? Color{255, 90, 90, 255} : Color{140, 170, 255, 255});
    float frac = (float)(g.turn % Game::RULE_INTERVAL) / Game::RULE_INTERVAL;     // progress bar to the next change
    DrawRectangle(20, 104, 400, 8, Color{50, 52, 66, 255});
    DrawRectangle(20, 104, (int)(400 * frac), 8, Color{140, 170, 255, 255});

    drawWrapped(g.message, 450, 48, SCREEN_W - 470, 20, Color{230, 230, 230, 255});

    if (over) {                                                  // game over / win banner
        bool died = g.hp <= 0;
        DrawRectangle(0, SCREEN_H / 2 - 70, SCREEN_W, 140, Color{0, 0, 0, 200});
        const char* title = died ? "YOU DIED" : "YOU WIN!";
        DrawText(title, (SCREEN_W - MeasureText(title, 60)) / 2, SCREEN_H / 2 - 55, 60,
                 died ? Color{230, 60, 60, 255} : Color{80, 220, 120, 255});
        const char* sub = "Press R to play again, Esc to quit";
        DrawText(sub, (SCREEN_W - MeasureText(sub, 26)) / 2, SCREEN_H / 2 + 20, 26, RAYWHITE);
    }
}

static int keyToMove() {
    if (IsKeyPressed(KEY_W) || IsKeyPressed(KEY_UP))    return 'w';
    if (IsKeyPressed(KEY_S) || IsKeyPressed(KEY_DOWN))  return 's';
    if (IsKeyPressed(KEY_A) || IsKeyPressed(KEY_LEFT))  return 'a';
    if (IsKeyPressed(KEY_D) || IsKeyPressed(KEY_RIGHT)) return 'd';
    return 0;
}

int main() {
    InitWindow(SCREEN_W, SCREEN_H, "Rulebreaker");
    InitAudioDevice();
    SetTargetFPS(60);
    ChangeDirectory(GetApplicationDirectory());   // so the "sounds" folder is found next to the .exe
    loadSounds();

    auto newGame = []() {
        auto g = make_unique<Game>();
        g->sound = playSoundEvent;                // connect game events to sounds
        g->init();
        return g;
    };
    unique_ptr<Game> g = newGame();
    bool over = false;

    while (!WindowShouldClose()) {                // Esc closes the window
        if (IsKeyPressed(KEY_M)) soundOn = !soundOn;
        if (over) {
            if (IsKeyPressed(KEY_R)) { g = newGame(); over = false; }
        } else {
            int c = keyToMove();
            if (c && !g->playTurn((char)c)) over = true;
        }
        BeginDrawing();
        ClearBackground(Color{12, 12, 18, 255});
        drawGame(*g, over);
        EndDrawing();
    }

    for (auto& kv : sfx) for (auto& s : kv.second) UnloadSound(s);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
