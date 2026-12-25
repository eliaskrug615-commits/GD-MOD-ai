#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <random>
#include <map>

using namespace geode::prelude;

// Ein Plan: Tick, an dem gedrueckt wird -> wie viele Ticks gehalten wird
using Plan = std::map<int, int>;

static Plan s_best, s_try;
static int s_bestTick = 0, s_attempt = 0, s_holdUntil = -1;
static float s_bestPercent = 0.f;
static bool s_down = false, s_done = false;
static std::mt19937 s_rng{std::random_device{}()};

static int rnd(int a, int b) { return std::uniform_int_distribution<int>(a, b)(s_rng); }

static bool active() {
    auto pl = PlayLayer::get();
    return pl && pl->m_isPracticeMode && Mod::get()->getSettingValue<bool>("enabled");
}

// Besten Plan kopieren und kurz vor dem Tod veraendern
static Plan mutate() {
    Plan p = s_best;
    int window = rnd(0, 4) ? rnd(60, 150) : rnd(200, 700);
    int from = std::max(0, s_bestTick - window);
    p.erase(p.lower_bound(from), p.end());
    int t = from + rnd(0, 60);
    while (t <= s_bestTick + 30) {
        int hold = rnd(0, 2) ? rnd(2, 24) : rnd(25, 110);
        p[t] = hold;
        t += hold + rnd(4, 100);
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
        s_bestTick = 0; s_attempt = 0; s_bestPercent = 0.f; s_done = false;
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
            s_try = s_done ? s_best : mutate();
            s_attempt++;
        }
        PlayLayer::resetLevel();
        this->updateLabel();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (object == m_anticheatSpike || !active() || s_done) return;
        int tick = m_gameState.m_currentProgress;
        if (m_player1->m_isDead && tick > s_bestTick) {
            s_bestTick = tick;
            s_best = s_try;
            s_bestPercent = this->getCurrentPercent();
            this->updateLabel();
        }
    }

    void levelComplete() {
        if (active()) {
            s_done = true;
            s_best = s_try;
            s_bestPercent = 100.f;
            this->updateLabel();
        }
        PlayLayer::levelComplete();
    }
};
