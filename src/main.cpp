#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <random>
#include <map>
#include <sstream>

using namespace geode::prelude;

// Ein Plan: Tick, an dem gedrueckt wird -> wie viele Ticks gehalten wird
using Plan = std::map<int, int>;

static Plan s_best, s_try;
static int s_bestTick = 0, s_attempt = 0, s_holdUntil = -1, s_stale = 0, s_from = 0;
static float s_bestPercent = 0.f;
static bool s_down = false, s_done = false;
static std::mt19937 s_rng{std::random_device{}()};

static int rnd(int a, int b) { return std::uniform_int_distribution<int>(a, b)(s_rng); }

static bool active() {
    auto pl = PlayLayer::get();
    return pl && pl->m_isPracticeMode && Mod::get()->getSettingValue<bool>("enabled");
}

static bool replayOnly() { return Mod::get()->getSettingValue<bool>("replay"); }

static auto macroPath(GJGameLevel* level) {
    int id = level->m_levelID.value();
    std::string name = id ? fmt::format("{}.txt", id)
        : fmt::format("lokal-{}.txt", std::string(level->m_levelName));
    return Mod::get()->getSaveDir() / name;
}

static void saveMacro(GJGameLevel* level) {
    std::ostringstream out;
    out << s_bestTick << ' ' << s_bestPercent << ' ' << s_done << '\n';
    for (auto [tick, hold] : s_best) out << tick << ' ' << hold << '\n';
    if (!utils::file::writeString(macroPath(level), out.str()))
        log::warn("Makro konnte nicht gespeichert werden");
}

static void loadMacro(GJGameLevel* level) {
    auto text = utils::file::readString(macroPath(level));
    if (!text) return;
    std::istringstream in(text.unwrap());
    in >> s_bestTick >> s_bestPercent >> s_done;
    int tick, hold;
    while (in >> tick >> hold) s_best[tick] = hold;
}

// Alles vor s_from bleibt fest (Checkpoint), danach wird probiert.
// Je laenger ohne Fortschritt, desto weiter geht die KI zurueck.
static Plan mutate() {
    Plan p = s_best;
    int depth = 1 + (s_stale / 60) % 8;
    int window = rnd(40, 120 * depth);
    s_from = std::max(0, s_bestTick - window);
    if (rnd(0, 1)) {
        // Feinschliff: vorhandene Klicks leicht verschieben oder anders lang halten
        Plan q;
        for (auto [key, len] : p) {
            int t = key, hold = len; // Kopien, die man aendern darf
            if (t >= s_from && rnd(0, 2) == 0) {
                if (rnd(0, 7) == 0) continue;
                t = std::max(s_from, t + rnd(-12, 12));
                hold = std::max(1, hold + rnd(-10, 10));
            }
            q[t] = hold;
        }
        if (rnd(0, 1)) q[rnd(s_from, s_bestTick + 20)] = rnd(1, 40);
        return q;
    }
    p.erase(p.lower_bound(s_from), p.end());
    int t = s_from + rnd(0, 60);
    while (t <= s_bestTick + 30) {
        bool spam = rnd(0, 3) == 0; // schnelle Klickfolgen
        int hold = spam ? rnd(1, 4) : rnd(0, 2) ? rnd(2, 24) : rnd(25, 480);
        p[t] = hold;
        t += hold + (spam ? rnd(1, 8) : rnd(1, 100));
    }
    return p;
}

class $modify(GJBaseGameLayer) {
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this && active()) {
            int tick = m_gameState.m_currentProgress;
            auto it = s_try.find(tick);
            if (it != s_try.end()) s_holdUntil = tick + it->second;
            bool want = tick < s_holdUntil;
            if (want != s_down) {
                s_down = want;
                this->handleButton(want, 1, true);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(PlayLayer) {
    void updateLabel() {
        auto label = static_cast<CCLabelBMFont*>(this->getChildByID("status"_spr));
        if (!label) return;
        label->setVisible(active());
        auto text = fmt::format("{}Versuch {}  Rekord {:.1f}%",
            s_done ? "Geschafft! " : "", s_attempt, s_bestPercent);
        label->setString(text.c_str());
    }

    void setupHasCompleted() {
        s_best.clear(); s_try.clear();
        s_bestTick = s_attempt = s_stale = s_from = 0;
        s_bestPercent = 0.f; s_done = false;
        loadMacro(m_level);
        PlayLayer::setupHasCompleted();
        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setID("status"_spr);
        label->setScale(0.35f);
        auto size = CCDirector::get()->getWinSize();
        label->setPosition({size.width / 2, size.height - 30});
        this->addChild(label, 1000);
    }

    void resetLevel() {
        s_holdUntil = -1;
        s_down = false;
        if (active()) {
            // immer vom Start, damit das Makro exakt bleibt
            this->removeAllCheckpoints();
            if (s_done || replayOnly()) { s_try = s_best; s_from = 0; }
            else { s_try = mutate(); s_attempt++; s_stale++; }
        }
        PlayLayer::resetLevel();
        this->updateLabel();
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (object == m_anticheatSpike || !active() || s_done || replayOnly()) return;
        int tick = m_gameState.m_currentProgress;
        if (m_player1->m_isDead && tick > s_bestTick) {
            s_bestTick = tick;
            s_best = s_try;
            s_stale = 0;
            s_bestPercent = this->getCurrentPercent();
            saveMacro(m_level);
            this->updateLabel();
        }
    }

    void levelComplete() {
        if (active()) {
            s_done = true;
            s_best = s_try;
            s_bestPercent = 100.f;
            saveMacro(m_level);
            this->updateLabel();
        }
        PlayLayer::levelComplete();
    }
};

// Tempo: mehr Spielzeit pro Bild, die Physik-Ticks bleiben gleich gross
class $modify(CCScheduler) {
    void update(float dt) {
        if (active()) {
            // Turbo bis kurz vor die Stelle, an der probiert wird
            auto pl = PlayLayer::get();
            bool fixed = pl->m_gameState.m_currentProgress < s_from - 240;
            dt *= Mod::get()->getSettingValue<int64_t>(fixed ? "turbo" : "speed");
        }
        CCScheduler::update(dt);
    }
};
