#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGarageLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <tuple>

using namespace geode::prelude;

static char const* kVersion = "v1.2.0";
static char const* kVersionUrl =
    "https://github.com/parkertripoli-wq/Cerium-Client-Download/raw/refs/heads/main/version.txt";
static char const* kPackageUrl =
    "https://github.com/parkertripoli-wq/Cerium-Client-Download/raw/refs/heads/main/parker.cerium.geode";

static auto s_booted = std::chrono::steady_clock::now();
static int s_rebind = 0;
static int s_fps = 0;
static int s_deaths = 0;
static int s_jumps = 0;
static int s_tries = 0;
static int s_step = 0;
static int s_dec = 0;
static float s_bestBot = 0.f;
static float s_lastX = 0.f;
static bool s_cheated = false;
static bool s_botPress = false;
static bool s_held = false;
static bool s_botDied = false;
static bool s_failQueued = false;
static bool s_inPlayUpdate = false;
static bool s_savedClear = false;
static float s_clickAt = -10.f;
static std::vector<float> s_clicks;
static std::vector<char> s_path;

struct Ev {
    float x;
    int down;
    int button;
    int p1;
};
static std::vector<Ev> s_macro;
static size_t s_next = 0;

static bool on(std::string const& k) { return Mod::get()->getSavedValue<bool>(k); }
static float speed() {
    float s = Mod::get()->getSavedValue<float>("speed");
    if (s < 0.25f || s > 2.f) return 1.f;
    return s;
}
static void setSpeed(float s) {
    if (s < 0.25f) s = 0.25f;
    if (s > 2.f) s = 2.f;
    s = std::round(s * 20.f) / 20.f;
    Mod::get()->setSavedValue<float>("speed", s);
    if (s != 1.f) s_cheated = true;
}
static void noteAccuracy(int frames, int bad) {
    if (frames < 30) return;
    float a = 100.f * (1.f - (float)bad / (float)frames);
    float prev = Mod::get()->getSavedValue<float>("best-acc");
    if (a > prev) Mod::get()->setSavedValue<float>("best-acc", a);
}
static int safeMode() {
    int m = Mod::get()->getSavedValue<int>("safe");
    return m < 0 || m > 2 ? 0 : m;
}
static bool cheating() {
    return on("stepper") || on("startpos") || on("autoclicker") || on("straight-fly") || on("auto-bot") || on("bot-play") || on("bot-record") || on("noclip") || on("hitboxes") ||
        on("no-mirror") || on("dual-click") || speed() != 1.f;
}
static bool blockSave() { return safeMode() == 1 || (safeMode() == 0 && (s_cheated || cheating())); }
static int menuKey() {
    int k = Mod::get()->getSavedValue<int>("menu-key");
    return k > 0 ? k : (int)KEY_Tab;
}
static int restartKey() {
    int k = Mod::get()->getSavedValue<int>("restart-key");
    return k > 0 ? k : (int)KEY_R;
}
static char const* keyLabel(int key) {
    if (auto d = CCKeyboardDispatcher::get()) {
        if (auto s = d->keyToString(static_cast<enumKeyCodes>(key))) {
            if (s[0]) return s;
        }
    }
    return "Key";
}
static void say(char const* text) { Notification::create(text)->show(); }
static std::filesystem::path toStd(std::string const& t) { return std::u8string(t.begin(), t.end()); }

struct Hack {
    char const* id;
    char const* name;
    char const* hint;
    int tab;
};
static constexpr Hack HACKS[] = {
    {"noclip", "Noclip", "Pass through spikes. Safe mode turns on.", 6},
    {"no-death", "No Death Effect", "Hides the death explosion.", 0},
    {"no-trail", "No Trail", "Removes the icon trail.", 0},
    {"no-wave", "Hide Wave Trail", "Hides the wave line.", 0},
    {"hide-player", "Hide Player", "Hides your icon. Size stays the same.", 0},
    {"ghost", "Ghost Player", "See-through icon. Size stays the same.", 0},
    {"rainbow", "Rainbow Icon", "Cycles your main color.", 0},
    {"rainbow2", "Rainbow Trim", "Cycles your second color.", 0},
    {"night", "Night Mode", "Dims the screen.", 4},
    {"teal-tint", "Teal Filter", "Teal screen tint.", 4},
    {"warm", "Warm Filter", "Orange screen tint.", 4},
    {"red-tint", "Red Filter", "Red screen tint.", 4},
    {"cinema", "Cinema Bars", "Black bars top and bottom.", 4},
    {"center-line", "Center Line", "Vertical line mid-screen.", 4},
    {"crosshair", "Crosshair", "Small cross mid-screen.", 4},
    {"grid", "Screen Grid", "Lines that split the screen in thirds.", 4},
    {"top-bar", "Teal Progress", "Teal progress line on top.", 4},
    {"bottom-bar", "Bottom Progress", "Progress line at the bottom.", 4},
    {"side-bar", "Side Progress", "Progress line on the left.", 4},
    {"icon-teal", "Teal Icon", "Teal main color.", 0},
    {"icon-white", "White Icon", "White main color.", 0},
    {"icon-black", "Black Icon", "Black main color.", 0},
    {"trim-teal", "Teal Trim", "Teal second color.", 0},
    {"trim-white", "White Trim", "White second color.", 0},
    {"pulse", "Pulse Icon", "Icon fades in and out.", 0},
    {"paint", "Icon Paint", "Tap to cycle a color. Off is one of the steps.", 0},
    {"hide-p2", "Hide Player 2", "Hides the second icon. Size stays the same.", 0},
    {"wave-pulse", "Wave Pulse", "The wave trail fades in and out.", 0},
    {"crumbs", "Path Trail", "Draws where you have been.", 1},
    {"height-line", "Height Line", "Flat line at your height.", 1},
    {"date", "Date", "Today's date.", 2},
    {"creator", "Creator", "Who made the level.", 2},
    {"stars", "Stars", "Star value of the level.", 2},
    {"practice-best", "Practice Best", "Best practice percent.", 2},
    {"mode", "Gamemode", "Your current gamemode.", 2},
    {"gravity", "Gravity", "Normal or flipped.", 2},
    {"pos-x", "X Position", "How far along you are.", 2},
    {"pos-y", "Y Position", "Your height.", 2},
    {"y-speed", "Y Velocity", "Vertical speed.", 2},
    {"remaining", "Percent Left", "Percent still to go.", 2},
    {"objects", "Object Count", "Objects in the level.", 2},
    {"peak-cps", "Peak CPS", "Highest CPS this session.", 2},
    {"total-clicks", "Total Clicks", "Clicks this session.", 2},
    {"run-best", "Session Best", "Furthest percent this session.", 2},
    {"startpos", "StartPos Switcher", "Q and E switch start positions.", 1},
    {"stepper", "Frame Stepper", "Freezes the level. V moves one step.", 4},
    {"indicator", "Cheat Indicator", "Green is clean, red means cheats.", 2},
    {"death-boxes", "Hitboxes On Death", "Shows hitboxes when you die.", 1},
    {"acc-limit", "Accuracy Limit", "Restarts noclip below your accuracy.", 6},
    {"death-limit", "Death Limit", "Restarts noclip after too many deaths.", 6},
    {"solid-wave", "Solid Wave Trail", "Makes the wave trail solid.", 1},
    {"instant-mirror", "Instant Mirror", "Mirror portals flip instantly.", 1},
    {"hit-tint", "Hit Tint", "Screen stays red while inside an obstacle.", 6},
    {"hit-red", "Red Icon On Hit", "Icon turns red while inside an obstacle.", 6},
    {"nc-best", "Best Accuracy", "Best noclip accuracy this session.", 6},
    {"nc-grade", "Accuracy Grade", "Letter grade for your run.", 6},
    {"nc-first", "First Death", "Where your run would have ended.", 6},
    {"nc-last", "Last Death", "Percent of your latest would-be death.", 6},
    {"nc-clean", "Clean Streak", "Seconds since you last hit something.", 6},
    {"nc-frames", "Hit Frames", "Frames spent inside obstacles.", 6},
    {"p1-dies", "Player 1 Can Die", "Noclip skips player 1.", 6},
    {"p2-dies", "Player 2 Can Die", "Noclip skips player 2.", 6},
    {"nc-from", "Noclip From Percent", "Noclip starts at the percent in its gear.", 6},
    {"autoclicker", "Autoclicker", "Clicks for you. Set hold and release times.", 4},
    {"auto-practice", "Auto Practice", "Levels start in practice mode.", 4},
    {"flash", "Noclip Flash", "Red flash on a would-be death.", 6},
    {"level-name", "Level Name", "Shows the level name.", 2},
    {"level-id", "Level ID", "Shows the level ID.", 2},
    {"frames", "Step Counter", "Physics steps this attempt.", 2},
    {"hitboxes", "Show Hitboxes", "Draws collision boxes.", 1},
    {"no-shake", "No Camera Shake", "Stops screen shake.", 1},
    {"no-mirror", "No Mirror", "Mirror portals do nothing.", 1},
    {"hide-attempts", "Hide Attempts", "Hides the attempt text.", 1},
    {"hide-bar", "Hide Progress Bar", "Hides the bar at the top.", 1},
    {"hide-percent", "Hide Percent", "Hides the percentage.", 1},
    {"accurate", "Accurate Percent", "Percent with two decimals.", 1},
    {"death-map", "Death Map", "Marks the spot when you die.", 1},
    {"rainbow-wave", "Rainbow Wave", "Colors the wave trail.", 1},
    {"spike-radar", "Spike Radar", "Marks spikes just ahead of you.", 1},
    {"follow-pct", "Follow Percent", "A percent that sits above your icon.", 1},
    {"click-flash", "Click Flash", "A short flash when you jump.", 1},
    {"kill", "Kill", "Die right now.", 1},
    {"retry", "Retry", "Restart this attempt.", 1},
    {"practice-now", "Practice", "Turn practice mode on or off.", 1},
    {"dual-click", "Dual Click", "Your click also presses player 2.", 1},
    {"r-restart", "Restart Key", "Press your restart key to retry.", 4},
    {"guide", "Guide Line", "A line straight ahead of you.", 1},
    {"momentum", "Momentum Dots", "Dots along your current arc.", 1},
    {"fps", "FPS", "Frames per second.", 2},
    {"cps", "CPS", "Clicks this second.", 2},
    {"attempts", "Attempts", "Attempts on this level.", 2},
    {"best", "Best Percent", "Your saved best percent.", 2},
    {"clock", "Clock", "The clock on your computer.", 2},
    {"session", "Session Time", "Time since Cerium opened.", 2},
    {"attempt-time", "Attempt Time", "Seconds in this attempt.", 2},
    {"hits", "Noclip Deaths", "Times you would have died.", 6},
    {"accuracy", "Noclip Accuracy", "How clean the noclip run is.", 6},
    {"jumps", "Jumps", "Jumps this attempt.", 2},
    {"deaths", "Deaths", "Deaths this session.", 2},
    {"show-speed", "Speed", "Shows the speed multiplier.", 2},
    {"show-bot", "Bot Status", "Recording, playing, or solving.", 2},
    {"run-percent", "Run Percent", "Current percent in the corner.", 2},
    {"best-gap", "From Best", "How far this attempt is from your saved best.", 2},
    {"run-clicks", "Run Clicks", "How many clicks are in the loaded run.", 2},
    {"straight-fly", "Straight Fly", "Holds a ship, wave, or swing in the gap ahead.", 3},
    {"bot-record", "Record", "Records this attempt. Stop or finish and it saves.", 3},
    {"auto-bot", "Autobot", "Tries routes, then saves a clear if it finds one.", 3},
    {"bot-play", "Play Run", "Plays this level's saved run.", 3},
    {"bot-export", "Save File", "Saves this run to a .cerun file you pick.", 3},
    {"bot-import", "Load File", "Loads a .cerun file onto this level.", 3},
    {"bot-folder", "Run Folder", "Opens the folder with saved runs.", 3},
    {"bot-delete", "Delete Run", "Deletes only this level's saved run.", 3},
    {"fast-respawn", "Fast Respawn", "Restarts the moment you die.", 4},
    {"hide-hud", "Hide HUD Text", "Hides Cerium's corner text.", 4},
    {"game-speed", "Game Speed", "0.25x to 2x. Tap to step up. Gear sets the number.", 5},
    {"menu-key", "Menu Key", "Tap, then press the key that opens Cerium.", 5},
    {"retry-key", "Retry Key", "Tap, then press the key that restarts.", 5},
    {"safe-pick", "Safe Mode", "Cycles Auto, Always, and Off.", 5},
    {"theme-pick", "Theme", "Cycles teal, purple, blue, and red.", 5},
    {"text-size", "HUD Size", "Cycles the corner text size.", 5},
    {"hud-corner", "HUD Corner", "Cycles which corner the text uses.", 5},
    {"open-tedit", "T-Edit", "Search a texture, then paint or upload.", 5},
    {"restore-icons", "Restore Icons", "Clears painted textures. Restart the game after.", 5},
};

static int theme() { return Mod::get()->getSavedValue<int>("theme"); }
static ccColor4F accent(float v, float a) {
    float c[4][3] = {{.18f, .92f, .84f}, {.66f, .42f, 1}, {.25f, .56f, 1}, {1, .32f, .42f}};
    int i = theme() % 4;
    return {c[i][0] * v, c[i][1] * v, c[i][2] * v, a};
}
static bool s_stepNow = false;

static CCDrawNode* rounded(CCSize s, float r, ccColor4F fill, float bw = 0, ccColor4F border = {0, 0, 0, 0}) {
    std::vector<CCPoint> p;
    CCPoint c[4] = {{s.width - r, s.height - r}, {r, s.height - r}, {r, r}, {s.width - r, r}};
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j <= 8; j++) {
            float a = (i * 90 + j * 11.25f) * 0.0174533f;
            p.push_back({c[i].x + cosf(a) * r, c[i].y + sinf(a) * r});
        }
    }
    auto d = CCDrawNode::create();
    d->drawPolygon(p.data(), (unsigned)p.size(), fill, bw, border);
    d->setContentSize(s);
    return d;
}

static CCNode* glassPanel(CCSize s) {
    auto n = CCNode::create();
    n->setContentSize(s);
    n->setAnchorPoint({0, 0});
    auto add = [&](CCNode* child, float x, float y) {
        child->setAnchorPoint({0, 0});
        child->setPosition({x, y});
        n->addChild(child);
    };
    add(rounded(s, 18, {0, 0, 0, 0.22f}), 0, -4);
    add(rounded(s, 18, accent(.18f, .86f), 1.2f, accent(1, .7f)), 0, 0);
    add(rounded({s.width - 2, s.height * 0.42f}, 16, {0.3f, 0.95f, 0.85f, 0.08f}), 1, s.height * 0.52f);
    add(rounded({s.width - 36, 8}, 4, {0.8f, 1, 0.97f, 0.16f}), 18, s.height - 12);
    return n;
}

static CCNode* pill(std::string const& text, float w, float h, bool active) {
    auto n = rounded({w, h}, h / 2.2f, {0, 0, 0, 0});
    auto shade = rounded({w, h}, h / 2.2f, {0, 0, 0, 0.16f});
    shade->setPosition({0, -1});
    n->addChild(shade);
    n->addChild(rounded(
        {w, h},
        h / 2.2f,
        active ? accent(.65f, .8f) : ccColor4F{0.3f, 0.9f, 0.82f, 0.14f},
        0.9f,
        {1, 1, 1, 0.62f}
    ));
    auto shine = rounded({w - 10, h * 0.34f}, h * 0.16f, {1, 1, 1, 0.16f});
    shine->setPosition({5, h * 0.58f});
    n->addChild(shine);
    auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
    l->setID("text");
    l->limitLabelWidth(w - 12, 0.38f, 0.12f);
    l->setPosition({w / 2, h / 2 + 1});
    n->addChild(l);
    return n;
}

class GlassPopup : public geode::Popup {
protected:
    bool glass(float w, float h, char const* title) {
        if (!Popup::init(w, h)) return false;
        if (m_bgSprite) m_bgSprite->setVisible(false);
        auto panel = glassPanel({w, h});
        panel->setPosition({0, 0});
        m_mainLayer->addChild(panel, -2);
        this->setTitle(title);
        if (m_closeBtn) m_closeBtn->setVisible(false);
        button(pill("X", 26, 26, false), w - 18, h - 18, [this] { this->onClose(nullptr); });
        return true;
    }
    void button(CCNode* face, float x, float y, std::function<void()> fn) {
        auto b = CCMenuItemExt::createSpriteExtra(face, [fn](auto) { fn(); });
        b->setPosition({x, y});
        m_buttonMenu->addChild(b);
    }
};

using Pixels = std::vector<uint8_t>;
static std::map<std::string, Pixels> s_originals;
static std::set<std::string> s_applied;

static CCDictionary* frames() {
    struct A : CCSpriteFrameCache {
        using CCSpriteFrameCache::m_pSpriteFrames;
    };
    return static_cast<A*>(CCSpriteFrameCache::get())->*(&A::m_pSpriteFrames);
}
static CCSpriteFrame* frameFor(std::string const& name) {
    return static_cast<CCSpriteFrame*>(frames()->objectForKey(name));
}
static CCRect region(CCSpriteFrame* f) {
    auto r = f->getRectInPixels();
    if (f->isRotated()) std::swap(r.size.width, r.size.height);
    return r;
}
static void unbindGL() { ccGLBindTexture2D(0); }

static Pixels readRegion(CCSpriteFrame* f) {
    auto r = region(f);
    auto tex = f->getTexture();
    if (!tex) return {};
    int x = (int)r.origin.x, y = (int)r.origin.y, w = (int)r.size.width, h = (int)r.size.height;
    int tw = tex->getPixelsWide(), th = tex->getPixelsHigh();
    if (w < 1 || h < 1 || x < 0 || y < 0 || x + w > tw || y + h > th) return {};
#ifdef GEODE_IS_WINDOWS
    std::vector<uint8_t> full((size_t)tw * th * 4);
    ccGLBindTexture2D(tex->getName());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, full.data());
    unbindGL();
    Pixels out((size_t)w * h * 4);
    for (int row = 0; row < h; row++) {
        std::memcpy(out.data() + (size_t)row * w * 4, full.data() + ((size_t)(y + row) * tw + x) * 4, (size_t)w * 4);
    }
    return out;
#else
    float k = CCDirector::get()->getContentScaleFactor();
    auto spr = CCSprite::createWithTexture(tex, CCRect(x / k, y / k, w / k, h / k));
    if (!spr) return {};
    spr->setAnchorPoint({0, 0});
    spr->setBlendFunc({GL_ONE, GL_ZERO});
    GLint fbo = 0;
    GLint vp[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, vp);
    auto proj = CCDirector::get()->getProjection();
    auto rt = CCRenderTexture::create(std::max(1, (int)ceilf(w / k)), std::max(1, (int)ceilf(h / k)));
    if (!rt) return {};
    rt->begin();
    spr->visit();
    rt->end();
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    CCDirector::get()->setProjection(proj);
    unbindGL();
    auto img = rt->newCCImage();
    Pixels out;
    if (img && img->getWidth() >= w && img->getHeight() >= h) {
        for (int row = img->getHeight() - h; row < img->getHeight(); row++) {
            auto src = img->getData() + (size_t)row * img->getWidth() * 4;
            out.insert(out.end(), src, src + w * 4);
        }
    }
    CC_SAFE_RELEASE(img);
    return out;
#endif
}
static bool writeRegion(CCSpriteFrame* f, Pixels const& px) {
    auto r = region(f);
    auto tex = f->getTexture();
    if (!tex) return false;
    if (px.size() != (size_t)r.size.width * (size_t)r.size.height * 4) return false;
    if (r.origin.x < 0 || r.origin.y < 0) return false;
    if (r.origin.x + r.size.width > tex->getPixelsWide()) return false;
    if (r.origin.y + r.size.height > tex->getPixelsHigh()) return false;
#ifndef GEODE_IS_WINDOWS
    if (tex->getPixelFormat() != kCCTexture2DPixelFormat_RGBA8888) return false;
#endif
    ccGLBindTexture2D(tex->getName());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(
        GL_TEXTURE_2D, 0, (int)r.origin.x, (int)r.origin.y, (int)r.size.width, (int)r.size.height,
        GL_RGBA, GL_UNSIGNED_BYTE, px.data()
    );
    unbindGL();
    return true;
}
static auto savePath(std::string name) {
    std::replace(name.begin(), name.end(), '/', '_');
    return Mod::get()->getSaveDir() / (name + ".cer");
}
static void applySaved() {
    std::error_code ec;
    auto dir = toStd(std::string(Mod::get()->getSaveDir().string()));
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".cer") continue;
        auto u = e.path().stem().u8string();
        std::string name(u.begin(), u.end());
        if (s_applied.contains(name)) continue;
        auto f = frameFor(name);
        auto data = file::readBinary(savePath(name));
        if (!f || !data) continue;
        auto bytes = data.unwrap();
        if (bytes.empty()) {
            s_applied.insert(name);
            continue;
        }
        if (writeRegion(f, bytes)) s_applied.insert(name);
    }
}

static void clearIconEdits() {
    std::error_code ec;
    auto dir = toStd(std::string(Mod::get()->getSaveDir().string()));
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().extension() == ".cer") std::filesystem::remove(e.path(), ec);
    }
    s_originals.clear();
    s_applied.clear();
    say("Icon edits cleared. Restart Geometry Dash.");
}

class Editor : public GlassPopup {
    std::string m_name;
    Pixels m_px, m_undo;
    int m_w = 0, m_h = 0, m_color = 1, m_brush = 2;
    CCTexture2D* m_tex = nullptr;
    CCSprite* m_canvas = nullptr;

    void refresh() {
        ccGLBindTexture2D(m_tex->getName());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_w, m_h, GL_RGBA, GL_UNSIGNED_BYTE, m_px.data());
        unbindGL();
    }
    bool paint(CCTouch* t) {
        auto p = m_canvas->convertToNodeSpace(t->getLocation());
        auto s = m_canvas->getContentSize();
        if (p.x < 0 || p.y < 0 || p.x >= s.width || p.y >= s.height) return false;
        int cx = (int)(p.x / s.width * m_w);
        int cy = (int)((1 - p.y / s.height) * m_h);
        static constexpr uint8_t C[7][4] = {
            {0, 0, 0, 0}, {255, 255, 255, 255}, {0, 0, 0, 255}, {255, 70, 70, 255},
            {60, 210, 120, 255}, {70, 140, 255, 255}, {255, 210, 60, 255},
        };
        int rad = m_brush * std::max(1, std::max(m_w, m_h) / 96);
        for (int y = std::max(0, cy - rad); y <= std::min(m_h - 1, cy + rad); y++) {
            for (int x = std::max(0, cx - rad); x <= std::min(m_w - 1, cx + rad); x++) {
                auto dst = &m_px[(y * m_w + x) * 4];
                float a = C[m_color][3] / 255.f;
                dst[0] = (uint8_t)(C[m_color][0] * a);
                dst[1] = (uint8_t)(C[m_color][1] * a);
                dst[2] = (uint8_t)(C[m_color][2] * a);
                dst[3] = C[m_color][3];
            }
        }
        refresh();
        return true;
    }
    bool ccTouchBegan(CCTouch* t, CCEvent* e) override {
        auto before = m_px;
        if (paint(t)) {
            m_undo = std::move(before);
            return true;
        }
        return Popup::ccTouchBegan(t, e);
    }
    void ccTouchMoved(CCTouch* t, CCEvent*) override { paint(t); }

    void load(asp::fs::Path const& path) {
        auto f = frameFor(m_name);
        auto bytesRes = file::readBinary(path);
        auto img = new CCImage();
        bool ok = false;
        if (f && bytesRes) {
            auto bytes = bytesRes.unwrap();
            if (!bytes.empty() && img->initWithImageData(bytes.data(), (int)bytes.size()) && img->getData()) {
                m_undo = m_px;
                bool rot = f->isRotated();
                int w = rot ? m_h : m_w, h = rot ? m_w : m_h;
                int iw = img->getWidth(), ih = img->getHeight(), n = img->hasAlpha() ? 4 : 3;
                for (int y = 0; y < h; y++) {
                    for (int x = 0; x < w; x++) {
                        auto src = img->getData() + ((size_t)(y * ih / h) * iw + (size_t)(x * iw / w)) * n;
                        int ax = rot ? h - 1 - y : x, ay = rot ? x : y;
                        auto dst = &m_px[(ay * m_w + ax) * 4];
                        uint8_t a = n == 4 ? src[3] : 255;
                        float af = a / 255.f;
                        dst[0] = (uint8_t)(src[0] * af);
                        dst[1] = (uint8_t)(src[1] * af);
                        dst[2] = (uint8_t)(src[2] * af);
                        dst[3] = a;
                    }
                }
                refresh();
                ok = writeRegion(f, m_px) && (bool)file::writeBinary(savePath(m_name), m_px);
            }
        }
        img->release();
        say(ok ? "Picture saved onto this texture" : "Couldn't use that picture");
    }

    bool init(std::string const& name) {
        if (!glass(420, 280, "T-Edit")) return false;
        m_name = name;
        auto f = frameFor(name);
        if (!f) return false;
        m_px = readRegion(f);
        if (m_px.empty()) return false;
        if (!s_originals.contains(name) || s_originals[name].empty()) s_originals[name] = m_px;
        m_undo = m_px;
        m_w = (int)region(f).size.width;
        m_h = (int)region(f).size.height;
        m_tex = new CCTexture2D();
        m_tex->initWithData(m_px.data(), kCCTexture2DPixelFormat_RGBA8888, m_w, m_h, CCSizeMake(m_w, m_h));
        m_tex->setAliasTexParameters();
        m_canvas = CCSprite::createWithTexture(m_tex);
        m_tex->release();
        m_canvas->setBlendFunc({GL_ONE, GL_ONE_MINUS_SRC_ALPHA});
        float fit = 168.f / std::max(m_canvas->getContentWidth(), m_canvas->getContentHeight());
        m_canvas->setScale(fit);
        if (f->isRotated()) m_canvas->setRotation(-90);
        m_canvas->setPosition({118, 132});
        auto back = rounded({188, 188}, 14, {0.35f, 0.4f, 0.48f, 0.45f});
        back->setPosition({24, 38});
        m_mainLayer->addChild(back);
        m_mainLayer->addChild(m_canvas);
        char const* colors[7] = {"Erase", "White", "Black", "Red", "Green", "Blue", "Yellow"};
        for (int i = 0; i < 7; i++) {
            button(pill(colors[i], 70, 22, i == m_color), 250, 230 - i * 26, [this, i] { m_color = i; });
        }
        for (int i = 0; i < 3; i++) {
            int size = 1 << i;
            button(pill(fmt::format("Brush {}", size), 78, 22, false), 340, 230 - i * 26, [this, size] {
                m_brush = size;
            });
        }
        button(pill("Upload", 78, 22, true), 340, 140, [self = Ref(this)] {
            async::spawn(file::pick(file::PickMode::OpenFile, file::FilePickOptions{}), [self](file::PickResult res) {
                if (!res) return;
                auto path = res.unwrap();
                if (!path) return;
                auto copy = *path;
                queueInMainThread([self, copy] {
                    if (self->getParent()) self->load(copy);
                });
            });
        });
        button(pill("Undo", 78, 22, false), 340, 112, [this] {
            std::swap(m_px, m_undo);
            refresh();
        });
        button(pill("Save", 78, 22, true), 340, 84, [this] {
            auto f = frameFor(m_name);
            if (!f) return;
            bool ok = writeRegion(f, m_px) && (bool)file::writeBinary(savePath(m_name), m_px);
            say(ok ? "Saved" : "Save failed");
        });
        button(pill("Reset", 78, 22, false), 340, 56, [this] {
            if (!s_originals.contains(m_name)) return;
            m_px = s_originals[m_name];
            if (auto f = frameFor(m_name)) writeRegion(f, m_px);
            (void)file::writeBinary(savePath(m_name), Pixels{});
            s_applied.erase(m_name);
            refresh();
            say("Original restored");
        });
        return true;
    }

public:
    static void open(std::string const& name) {
        auto p = new Editor();
        if (p->init(name)) {
            p->autorelease();
            p->show();
        } else {
            delete p;
            say("That texture can't be edited");
        }
    }
};

class Browser : public GlassPopup {
    CCMenu* m_list = nullptr;
    int m_skip = 0;
    int m_filter = 0;
    std::string m_query;
    static int kind(std::string const& name) {
        auto s = string::toLower(name);
        if (s.find("spike") != std::string::npos || s.find("hazard") != std::string::npos) return 1;
        if (s.find("portal") != std::string::npos) return 2;
        if (s.find("player") != std::string::npos || s.find("ship") != std::string::npos ||
            s.find("bird") != std::string::npos || s.find("ball") != std::string::npos ||
            s.find("robot") != std::string::npos || s.find("spider") != std::string::npos ||
            s.find("swing") != std::string::npos || s.find("dart") != std::string::npos)
            return 3;
        if (s.find("square") != std::string::npos || s.find("block") != std::string::npos) return 4;
        return 5;
    }
    void search(std::string const& q) {
        m_list->removeAllChildren();
        std::vector<std::pair<std::string, CCSpriteFrame*>> found;
        auto query = string::toLower(q);
        for (auto [name, f] : CCDictionaryExt<std::string, CCSpriteFrame*>(frames())) {
            if (!query.empty() && string::toLower(name).find(query) == std::string::npos) continue;
            if (m_filter && kind(name) != m_filter) continue;
            found.push_back({std::string(name), f});
        }
        std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
        int n = 0;
        for (int i = m_skip; i < (int)found.size() && n < 6; i++, n++) {
            auto& name = found[i].first;
            auto b = CCMenuItemExt::createSpriteExtra(pill(name, 250, 26, false), [name](auto) {
                Editor::open(name);
            });
            b->setPosition({250, 188.f - n * 28});
            m_list->addChild(b);
            if (auto icon = CCSprite::createWithSpriteFrame(found[i].second)) {
                icon->setScale(20.f / std::max({icon->getContentWidth(), icon->getContentHeight(), 1.f}));
                icon->setPosition({-14, 13});
                b->addChild(icon);
            }
        }
    }
    bool init() override {
        if (!glass(400, 280, "Textures")) return false;
        auto input = TextInput::create(220, "search spike, block, icon");
        input->setPosition({230, 232});
        input->setCallback([this](std::string const& s) {
            m_query = s;
            m_skip = 0;
            search(s);
        });
        input->hideBG();
        auto field = pill("", 230, 28, false);
        field->setPosition({115, 218});
        m_mainLayer->addChild(field);
        m_mainLayer->addChild(input);
        char const* chips[6] = {"All", "Spike", "Portal", "Icon", "Block", "Other"};
        for (int i = 0; i < 6; i++) {
            button(pill(chips[i], 58, 22, i == 0), 40, 196 - i * 26, [this, i] {
                m_filter = i;
                m_skip = 0;
                search(m_query);
            });
        }
        button(pill("Back", 70, 22, false), 160, 18, [this] {
            m_skip = std::max(0, m_skip - 6);
            search(m_query);
        });
        button(pill("Next", 70, 22, false), 250, 18, [this] {
            m_skip += 6;
            search(m_query);
        });
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        search("");
        return true;
    }

public:
    static void open() {
        applySaved();
        auto p = new Browser();
        if (p->init()) {
            p->autorelease();
            p->show();
        } else delete p;
    }
};

static void botAction(int i);
static void exportRun();
static void importRun();
static void killPlayer();
static void retryNow();
static void practiceNow();
static std::string s_bindId;
static CCSprite* logo(float size) {
    auto s = CCSprite::create("cerium-logo.png"_spr);
    if (!s) s = CCSprite::create();
    s->setScale(size / std::max(1.f, s->getContentWidth()));
    return s;
}
static char const* frameForHack(std::string const& id) {
    if (id == "noclip") return "spike_01_001.png";
    if (id == "accuracy" || id == "nc-best") return "GJ_starsIcon_001.png";
    if (id == "nc-grade" || id == "best") return "GJ_starBtn_001.png";
    if (id == "hits" || id == "deaths" || id == "no-death" || id == "death-map" || id == "nc-last") return "miniSkull_001.png";
    if (id == "death-limit") return "GJ_deleteBtn_001.png";
    if (id == "acc-limit" || id == "hide-player") return "GJ_lock_001.png";
    if (id == "flash" || id == "hit-tint") return "GJ_fxOnBtn_001.png";
    if (id == "hit-red") return "GJ_closeBtn_001.png";
    if (id == "nc-first" || id == "guide") return "GJ_arrow_01_001.png";
    if (id == "momentum" || id == "y-speed") return "GJ_arrow_02_001.png";
    if (id == "nc-clean" || id == "indicator") return "GJ_checkOn_001.png";
    if (id == "nc-frames" || id == "fps" || id == "clock" || id == "attempt-time" || id == "session") return "GJ_timeIcon_001.png";
    if (id == "p1-dies" || id == "icon-white" || id == "rainbow") return "player_01_001.png";
    if (id == "p2-dies" || id == "icon-teal") return "ship_01_001.png";
    if (id == "nc-from" || id == "instant-mirror" || id == "no-mirror") return "portal_01_front_001.png";
    if (id == "no-trail" || id == "icon-black") return "player_ball_01_001.png";
    if (id == "no-wave" || id == "rainbow-wave" || id == "solid-wave") return "dart_01_001.png";
    if (id == "ghost" || id == "trim-teal") return "bird_01_001.png";
    if (id == "rainbow2" || id == "trim-white") return "swing_01_001.png";
    if (id == "pulse" || id == "paint") return "robot_01_001.png";
    if (id == "hide-p2") return "player_02_001.png";
    if (id == "wave-pulse") return "dart_02_001.png";
    if (id == "hitboxes" || id == "death-boxes") return "spike_02_001.png";
    if (id == "no-shake") return "GJ_pauseBtn_001.png";
    if (id == "hide-attempts" || id == "attempts") return "GJ_infoIcon_001.png";
    if (id == "hide-bar" || id == "hide-percent" || id == "accurate") return "GJ_completesIcon_001.png";
    if (id == "startpos") return "checkpoint_01_001.png";
    if (id == "stepper") return "GJ_pauseBtn_001.png";
    if (id == "autoclicker" || id == "cps" || id == "peak-cps" || id == "total-clicks" || id == "jumps") return "GJ_playBtn2_001.png";
    if (id == "auto-practice" || id == "practice-best" || id == "r-restart") return "GJ_practiceBtn_001.png";
    if (id == "straight-fly") return "ship_01_001.png";
    if (id == "bot-record") return "GJ_playBtn_001.png";
    if (id == "auto-bot") return "robot_01_001.png";
    if (id == "bot-play") return "GJ_replayBtn_001.png";
    if (id == "bot-export") return "GJ_downloadsIcon_001.png";
    if (id == "bot-import") return "GJ_square02.png";
    if (id == "bot-folder") return "GJ_infoIcon_001.png";
    if (id == "kill") return "miniSkull_001.png";
    if (id == "retry") return "GJ_replayBtn_001.png";
    if (id == "practice-now") return "GJ_practiceBtn_001.png";
    if (id == "spike-radar") return "spike_01_001.png";
    if (id == "follow-pct") return "GJ_completesIcon_001.png";
    if (id == "click-flash") return "GJ_fxOnBtn_001.png";
    if (id == "best-gap") return "GJ_starsIcon_001.png";
    if (id == "run-clicks") return "GJ_playBtn2_001.png";
    if (id == "dual-click") return "player_ball_02_001.png";
    if (id == "bot-delete" || id == "restore-icons") return "GJ_deleteBtn_001.png";
    if (id == "fast-respawn") return "GJ_replayBtn_001.png";
    if (id == "game-speed" || id == "show-speed") return "portal_02_front_001.png";
    if (id == "menu-key" || id == "retry-key") return "GJ_optionsBtn_001.png";
    if (id == "safe-pick") return "GJ_lockGray_001.png";
    if (id == "theme-pick" || id == "night" || id == "teal-tint" || id == "warm" || id == "red-tint") return "GJ_paintBtn_001.png";
    if (id == "text-size" || id == "hide-hud") return "GJ_editBtn_001.png";
    if (id == "hud-corner") return "GJ_arrow_03_001.png";
    if (id == "open-tedit") return "GJ_editBtn_001.png";
    if (id == "show-bot" || id == "run-percent" || id == "remaining") return "GJ_sMagicIcon_001.png";
    if (id == "level-name" || id == "level-id" || id == "creator") return "GJ_infoIcon_001.png";
    if (id == "stars") return "GJ_starsIcon_001.png";
    if (id == "mode" || id == "gravity") return "swing_01_001.png";
    if (id == "pos-x" || id == "pos-y") return "GJ_arrow_01_001.png";
    if (id == "objects" || id == "frames") return "GJ_hammerIcon_001.png";
    if (id == "date") return "GJ_timeIcon_001.png";
    if (id == "crumbs" || id == "height-line") return "GJ_downloadsIcon_001.png";
    if (id == "cinema" || id == "center-line" || id == "crosshair" || id == "grid") return "GJ_square01.png";
    if (id == "top-bar" || id == "bottom-bar" || id == "side-bar") return "GJ_longBtn01_001.png";
    return "GJ_infoIcon_001.png";
}
static CCNode* icon(std::string const& id, int) {
    char const* frame = frameForHack(id);
    auto s = CCSpriteFrameCache::get()->spriteFrameByName(frame) ? CCSprite::createWithSpriteFrameName(frame) : logo(28);
    if (!s) s = logo(28);
    s->setScale(28.f / std::max({1.f, s->getContentWidth(), s->getContentHeight()}));
    return s;
}

class HackPopup : public GlassPopup {
    Hack m_h;
    CCNode* m_body = nullptr;
    void redraw() {
        if (m_body) m_body->removeFromParent();
        m_body = CCMenu::create();
        m_body->setPosition({0, 0});
        m_mainLayer->addChild(m_body);
        auto add = [&](std::string const& t, float x, float y, float w, std::function<void()> fn) {
            auto b = CCMenuItemExt::createSpriteExtra(pill(t, w, 24, false), [self = Ref(this), fn](auto) {
                fn();
                queueInMainThread([self] { self->redraw(); });
            });
            b->setPosition({x, y});
            m_body->addChild(b);
        };
        int key = Mod::get()->getSavedValue<int>(std::string("key-") + m_h.id);
        bool waiting = s_bindId == m_h.id;
        add(waiting ? "Press a key..." : fmt::format("Hotkey: {}", key ? keyLabel(key) : "none"), 130, 100, 200, [this] { s_bindId = m_h.id; });
        add("Clear hotkey", 130, 70, 200, [this] { s_bindId.clear(); Mod::get()->setSavedValue<int>(std::string("key-") + m_h.id, 0); });
        std::string hid = m_h.id;
        if (hid == "acc-limit" || hid == "death-limit") {
            char const* k = hid == "acc-limit" ? "min-acc" : "max-deaths";
            int v = Mod::get()->getSavedValue<int>(k, hid == "acc-limit" ? 90 : 10);
            add("-", 40, 30, 30, [k, v] { Mod::get()->setSavedValue<int>(k, std::max(1, v - 1)); });
            add(fmt::format("Limit {}", v), 130, 30, 130, [] {});
            add("+", 220, 30, 30, [k, v] { Mod::get()->setSavedValue<int>(k, std::min(100, v + 1)); });
        }
        if (hid == "nc-from") {
            int v = Mod::get()->getSavedValue<int>("nc-start", 50);
            add("-", 40, 30, 30, [v] { Mod::get()->setSavedValue<int>("nc-start", std::max(0, v - 5)); });
            add(fmt::format("From {}%", v), 130, 30, 130, [] {});
            add("+", 220, 30, 30, [v] { Mod::get()->setSavedValue<int>("nc-start", std::min(95, v + 5)); });
        }
        if (hid == "game-speed") {
            add("-", 48, 30, 36, [] { setSpeed(speed() - 0.05f); });
            add(fmt::format("{:.2f}x", speed()), 130, 30, 90, [] { setSpeed(1.f); });
            add("+", 212, 30, 36, [] { setSpeed(speed() + 0.05f); });
        }
        if (hid != "autoclicker") return;
        int i = 0;
        for (auto k : {"ac-hold", "ac-release"}) {
            float y = 40 - 28 * i;
            int v = Mod::get()->getSavedValue<int>(k, 100);
            add("-", 40, y, 30, [k, v] { Mod::get()->setSavedValue<int>(k, std::max(10, v - 10)); });
            add(fmt::format("{} {} ms", i ? "Release" : "Hold", v), 130, y, 130, [] {});
            add("+", 220, y, 30, [k, v] { Mod::get()->setSavedValue<int>(k, v + 10); });
            i++;
        }
    }
public:
    static inline HackPopup* s_open = nullptr;
    ~HackPopup() override { if (s_open == this) { s_open = nullptr; s_bindId.clear(); } }
    void refresh() { redraw(); }
    static void open(Hack const& h) {
        auto p = new HackPopup();
        p->m_h = h;
        if (!p->glass(260, 180, h.name)) { delete p; return; }
        p->autorelease();
        auto l = CCLabelBMFont::create(h.hint, "chatFont.fnt");
        l->limitLabelWidth(240, .7f, .2f);
        l->setPosition({130, 135});
        p->m_mainLayer->addChild(l);
        p->redraw();
        s_open = p;
        p->show();
    }
};

static std::string actionLabel(std::string const& id) {
    if (id == "bot-delete") return "Delete";
    if (id == "bot-export") return "Save";
    if (id == "bot-import") return "Load";
    if (id == "bot-folder") return "Open";
    if (id == "kill") return "Kill";
    if (id == "retry") return "Retry";
    if (id == "practice-now") return "Go";
    if (id == "paint") {
        char const* names[] = {"Off", "White", "Black", "Teal", "Red", "Gold", "Pink", "Green", "Blue"};
        int i = Mod::get()->getSavedValue<int>("paint-i");
        if (i < 0 || i > 8) i = 0;
        return names[i];
    }
    if (id == "open-tedit") return "Open";
    if (id == "restore-icons") return "Clear";
    if (id == "game-speed") return fmt::format("{:.2f}x", speed());
    if (id == "menu-key") return s_rebind == 1 ? "Press" : keyLabel(menuKey());
    if (id == "retry-key") return s_rebind == 2 ? "Press" : keyLabel(restartKey());
    if (id == "safe-pick") return safeMode() == 0 ? "Auto" : safeMode() == 1 ? "Always" : "Off";
    if (id == "theme-pick") {
        char const* names[4] = {"Teal", "Purple", "Blue", "Red"};
        return names[theme() % 4];
    }
    if (id == "text-size") return std::to_string(Mod::get()->getSavedValue<int>("label-size", 32));
    if (id == "hud-corner") {
        char const* names[4] = {"Top L", "Top R", "Low L", "Low R"};
        return names[Mod::get()->getSavedValue<int>("label-corner") % 4];
    }
    if (id == "bot-record") return on("bot-record") ? "On" : "Off";
    if (id == "auto-bot") return on("auto-bot") ? "On" : "Off";
    if (id == "bot-play") return on("bot-play") ? "On" : "Off";
    return on(id) ? "On" : "Off";
}
static void pressHack(std::string const& id) {
    if (id == "bot-record") return botAction(0);
    if (id == "auto-bot") return botAction(1);
    if (id == "bot-play") return botAction(3);
    if (id == "bot-delete") return botAction(4);
    if (id == "bot-export") return exportRun();
    if (id == "bot-import") return importRun();
    if (id == "bot-folder") {
        file::openFolder(Mod::get()->getSaveDir());
        return;
    }
    if (id == "kill") return killPlayer();
    if (id == "retry") return retryNow();
    if (id == "practice-now") return practiceNow();
    if (id == "paint") {
        int i = Mod::get()->getSavedValue<int>("paint-i");
        if (i < 0 || i > 8) i = 0;
        Mod::get()->setSavedValue<int>("paint-i", (i + 1) % 9);
        return;
    }
    if (id == "game-speed") {
        float n = speed() + 0.05f;
        if (n > 2.01f) n = 0.25f;
        return setSpeed(n);
    }
    if (id == "menu-key") {
        s_rebind = 1;
        return;
    }
    if (id == "retry-key") {
        s_rebind = 2;
        return;
    }
    if (id == "safe-pick") {
        Mod::get()->setSavedValue<int>("safe", (safeMode() + 1) % 3);
        return;
    }
    if (id == "theme-pick") {
        Mod::get()->setSavedValue<int>("theme", (theme() + 1) % 4);
        return;
    }
    if (id == "text-size") {
        int size = Mod::get()->getSavedValue<int>("label-size", 32);
        Mod::get()->setSavedValue<int>("label-size", size >= 56 ? 24 : size + 8);
        return;
    }
    if (id == "hud-corner") {
        int corner = Mod::get()->getSavedValue<int>("label-corner");
        Mod::get()->setSavedValue<int>("label-corner", (corner + 1) % 4);
        return;
    }
    if (id == "open-tedit") {
        Browser::open();
        return;
    }
    if (id == "restore-icons") {
        clearIconEdits();
        return;
    }
    Mod::get()->setSavedValue<bool>(id, !on(id));
    if (id == "straight-fly") s_held = false;
    if (cheating()) s_cheated = true;
}

class Cerium : public GlassPopup {
    CCMenu* m_page = nullptr;
    int m_tab = -1;
    int m_skip = 0;
    std::string m_query;

    void add(CCNode* face, float x, float y, std::function<void()> fn) {
        auto b = CCMenuItemExt::createSpriteExtra(face, [self = Ref(this), fn](auto) {
            queueInMainThread([self, fn] { fn(); self->page(self->m_tab); });
        });
        b->setPosition({x, y});
        m_page->addChild(b);
    }
    void text(char const* t, float x, float y) {
        auto l = CCLabelBMFont::create(t, "bigFont.fnt");
        l->limitLabelWidth(300, .35f, .1f);
        l->setPosition({x, y});
        m_page->addChild(l);
    }
    void card(Hack const& h, int n) {
        float x = 130.f + (n % 4) * 88, y = 184.f - (n / 4) * 108;
        auto bg = rounded({82, 102}, 10, accent(.9f, .1f), .8f, {0.6f, 1, 0.95f, 0.45f});
        bg->setPosition({x - 41, y - 51});
        m_page->addChild(bg);
        auto pic = icon(h.id, h.tab);
        pic->setPosition({x, y + 27});
        m_page->addChild(pic);
        auto name = CCLabelBMFont::create(h.name, "bigFont.fnt");
        name->limitLabelWidth(76, .33f, .1f);
        name->setPosition({x, y - 6});
        m_page->addChild(name);
        bool pinned = on(std::string("pin-") + h.id);
        std::string id = h.id;
        add(pill("PIN", 26, 15, pinned), x + 25, y + 40, [id, pinned] { Mod::get()->setSavedValue<bool>("pin-" + id, !pinned); });
        auto gear = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        if (gear) {
            gear->setScale(20.f / std::max(1.f, gear->getContentWidth()));
            add(gear, x - 27, y - 33, [h] { HackPopup::open(h); });
        }
        bool lit = on(id);
        if (id == "game-speed") lit = std::abs(speed() - 1.f) > 0.01f;
        if (id == "safe-pick") lit = safeMode() != 2;
        if (id == "bot-delete" || id == "open-tedit" || id == "restore-icons" || id == "bot-export" || id == "bot-import" || id == "bot-folder" || id == "kill" || id == "retry" || id == "practice-now") lit = false;
        if (id == "paint") lit = Mod::get()->getSavedValue<int>("paint-i") != 0;
        add(pill(actionLabel(id), 52, 20, lit), x + 12, y - 33, [id] { pressHack(id); });
    }
    void settings() {
        float list[] = {.5f, .75f, 1.f, 1.25f, 1.5f, 2.f}, next = .5f;
        for (float v : list) if (v > speed() + .01f) { next = v; break; }
        add(pill(fmt::format("Speed {}x", speed()), 220, 26, false), 262, 196, [next] {
            Mod::get()->setSavedValue<float>("speed", next);
            if (cheating()) s_cheated = true;
        });
        add(pill(s_rebind == 1 ? "Press a key..." : fmt::format("Menu key: {}", keyLabel(menuKey())), 220, 26, false), 262, 164, [] { s_rebind = 1; });
        add(pill(s_rebind == 2 ? "Press a key..." : fmt::format("Retry key: {}", keyLabel(restartKey())), 220, 26, false), 262, 132, [] { s_rebind = 2; });
        char const* safe[3] = {"Safe mode: Auto", "Safe mode: Always", "Safe mode: Off"};
        add(pill(safe[safeMode()], 220, 26, safeMode() != 2), 262, 100, [] { Mod::get()->setSavedValue<int>("safe", (safeMode() + 1) % 3); });
        add(pill("T-Edit textures", 220, 26, false), 262, 68, [] { Browser::open(); });
        add(pill("Restore icons", 220, 26, false), 262, 36, [] { clearIconEdits(); });
        char const* themes[4] = {"Teal", "Purple", "Blue", "Red"};
        add(pill(themes[theme() % 4], 64, 26, true), 410, 196, [] {
            Mod::get()->setSavedValue<int>("theme", (theme() + 1) % 4);
            say("Reopen the menu to see the whole theme");
        });
        int size = Mod::get()->getSavedValue<int>("label-size", 32);
        add(pill(fmt::format("Text {}", size), 64, 26, false), 410, 164, [size] {
            Mod::get()->setSavedValue<int>("label-size", size >= 56 ? 24 : size + 8);
        });
        char const* corners[4] = {"Top L", "Top R", "Low L", "Low R"};
        int corner = Mod::get()->getSavedValue<int>("label-corner");
        add(pill(corners[corner % 4], 64, 26, false), 410, 132, [corner] {
            Mod::get()->setSavedValue<int>("label-corner", (corner + 1) % 4);
        });
    }
    void page(int tab) {
        if (tab != m_tab) m_skip = 0;
        m_tab = tab;
        m_page->removeAllChildren();
        char const* tabs[8] = {"Home", "Noclip", "Player", "Level", "HUD", "Bot", "Misc", "Settings"};
        int ids[8] = {-1, 6, 0, 1, 2, 3, 4, 5};
        for (int i = 0; i < 8; i++) {
            int t = ids[i];
            add(pill(tabs[i], 66, 22, t == tab && m_query.empty()), 44, 208.f - i * 26, [this, t] { m_query.clear(); m_tab = t; m_skip = 0; });
        }
        std::vector<Hack const*> list;
        auto q = string::toLower(m_query);
        auto listed = [&](char const* id) {
            for (auto* h : list)
                if (std::string(h->id) == id) return true;
            return false;
        };
        if (tab == -1 && q.empty()) {
            for (auto const& h : HACKS)
                if (on(std::string("pin-") + h.id)) list.push_back(&h);
            char const* quick[] = {
                "noclip", "game-speed", "bot-record", "bot-play", "bot-export", "bot-import", "straight-fly", "fast-respawn",
                "hitboxes", "rainbow-wave", "safe-pick", "kill", "retry", "practice-now", "spike-radar", "open-tedit",
                "auto-bot", "bot-folder", "paint", "click-flash"
            };
            for (auto id : quick) {
                if (listed(id)) continue;
                for (auto const& h : HACKS)
                    if (std::string(h.id) == id) list.push_back(&h);
            }
        } else {
            for (auto const& h : HACKS) {
                bool match = !q.empty() ? string::toLower(fmt::format("{} {}", h.name, h.hint)).find(q) != std::string::npos : h.tab == tab;
                if (match) list.push_back(&h);
            }
        }
        if (list.empty()) return text(q.empty() ? "Press PIN on any mod to put it here" : "No mods found", 262, 130);
        if (m_skip >= (int)list.size()) m_skip = 0;
        for (int n = 0; n < 8 && m_skip + n < (int)list.size(); n++) card(*list[m_skip + n], n);
        if (list.size() > 8) {
            add(pill("<", 30, 18, false), 232, 14, [this] { m_skip = std::max(0, m_skip - 8); });
            add(pill(">", 30, 18, false), 292, 14, [this, count = (int)list.size()] { if (m_skip + 8 < count) m_skip += 8; });
        }
    }
    bool init() override {
        if (!glass(470, 270, "")) return false;
        auto mark = logo(26);
        mark->setPosition({24, 246});
        m_mainLayer->addChild(mark);
        auto title = CCLabelBMFont::create("Cerium", "bigFont.fnt");
        title->setScale(.5f);
        title->setAnchorPoint({0, .5f});
        title->setPosition({42, 246});
        m_mainLayer->addChild(title);
        auto ver = CCLabelBMFont::create("v1.2", "bigFont.fnt");
        ver->setScale(.28f);
        ver->setAnchorPoint({0, .5f});
        ver->setPosition({112, 246});
        m_mainLayer->addChild(ver);
        auto field = pill("", 200, 24, false);
        field->setPosition({162, 234});
        m_mainLayer->addChild(field);
        auto input = TextInput::create(190, "Search mods");
        input->hideBG();
        input->setScale(.8f);
        input->setPosition({262, 246});
        input->setCallback([this](std::string const& s) { m_query = s; m_skip = 0; page(m_tab); });
        m_mainLayer->addChild(input);
        m_page = CCMenu::create();
        m_page->setPosition({0, 0});
        m_mainLayer->addChild(m_page);
        page(-1);
        return true;
    }

public:
    static inline Cerium* s_open = nullptr;
    ~Cerium() override { if (s_open == this) s_open = nullptr; }
    void rebuild() { page(m_tab); }
    static void open() {
        if (s_open && s_open->getParent()) { s_open->removeFromParent(); return; }
        auto p = new Cerium();
        if (p->init()) { p->autorelease(); s_open = p; p->show(); } else delete p;
    }
};

static auto macroPath(int id) { return Mod::get()->getSaveDir() / fmt::format("macro{}.bin", id); }
static Pixels encodeMacro() {
    Pixels bytes = {'C', 'E', '0', '7'};
    if (!s_macro.empty()) {
        auto p = reinterpret_cast<uint8_t const*>(s_macro.data());
        bytes.insert(bytes.end(), p, p + s_macro.size() * sizeof(Ev));
    }
    return bytes;
}
static bool decodeMacro(Pixels const& bytes) {
    s_macro.clear();
    if (bytes.size() < 8 || bytes[0] != 'C' || bytes[1] != 'E' || bytes[2] != '0' || bytes[3] != '7') return false;
    if ((bytes.size() - 4) % sizeof(Ev) != 0) return false;
    size_t n = (bytes.size() - 4) / sizeof(Ev);
    s_macro.resize(n);
    std::memcpy(s_macro.data(), bytes.data() + 4, n * sizeof(Ev));
    s_next = 0;
    return !s_macro.empty();
}
static void setMode(char const* mode) {
    for (auto k : {"bot-record", "auto-bot", "bot-play"})
        Mod::get()->setSavedValue<bool>(k, std::string(k) == mode);
}
static bool saveMacro(int id) {
    if (s_macro.empty()) return false;
    return (bool)file::writeBinary(macroPath(id), encodeMacro());
}
static bool loadMacro(int id) {
    auto d = file::readBinary(macroPath(id));
    if (!d) {
        s_macro.clear();
        return false;
    }
    return decodeMacro(d.unwrap());
}
static void sayStr(std::string text) {
    static std::string keep;
    keep = std::move(text);
    say(keep.c_str());
}
static int macroClicks() {
    int n = 0;
    for (auto const& e : s_macro)
        if (e.down) n++;
    return n;
}
static void exportRun() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level) return say("Open a level first");
    int id = pl->m_level->m_levelID.value();
    if (s_macro.empty() && !loadMacro(id)) return say("Nothing to save yet. Record a run first.");
    auto bytes = encodeMacro();
    file::FilePickOptions opt;
    file::FilePickOptions::Filter filter;
    filter.description = "Cerium run";
    filter.files.insert("*.cerun");
    opt.filters.push_back(std::move(filter));
    opt.defaultPath = Mod::get()->getSaveDir() / "cerium-run.cerun";
    async::spawn(file::pick(file::PickMode::SaveFile, opt), [bytes](file::PickResult res) {
        if (!res) return say("Could not open the file picker");
        auto path = res.unwrap();
        if (!path) return;
        auto copy = *path;
        queueInMainThread([bytes, copy] {
            bool ok = (bool)file::writeBinary(copy, bytes);
            say(ok ? "Saved the run to that file." : "Could not write that file.");
        });
    });
}
static void importRun() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level) return say("Open a level first");
    int id = pl->m_level->m_levelID.value();
    file::FilePickOptions opt;
    file::FilePickOptions::Filter filter;
    filter.description = "Cerium run";
    filter.files.insert("*.cerun");
    filter.files.insert("*.bin");
    opt.filters.push_back(std::move(filter));
    async::spawn(file::pick(file::PickMode::OpenFile, opt), [id](file::PickResult res) {
        if (!res) return say("Could not open the file picker");
        auto path = res.unwrap();
        if (!path) return;
        auto copy = *path;
        queueInMainThread([id, copy] {
            auto data = file::readBinary(copy);
            if (!data || !decodeMacro(data.unwrap())) return say("That file is not a Cerium run.");
            int clicks = macroClicks();
            bool ok = saveMacro(id);
            setMode("");
            if (Cerium::s_open) Cerium::s_open->rebuild();
            if (!ok) return say("Loaded, but this level could not store it.");
            sayStr(fmt::format("Loaded {} clicks. Press Play Run.", clicks));
        });
    });
}
static void restartLevel(PlayLayer* pl) {
    if (Cerium::s_open && Cerium::s_open->getParent()) Cerium::s_open->removeFromParent();
    auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0);
    if (pause) pause->onRestart(nullptr);
    else pl->resetLevel();
}
static void killPlayer() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_player1 || pl->m_player1->m_isDead) return say("Open a level first");
    s_cheated = true;
    pl->destroyPlayer(pl->m_player1, pl->m_anticheatSpike);
}
static void retryNow() {
    auto pl = PlayLayer::get();
    if (!pl) return say("Open a level first");
    restartLevel(pl);
}
static void practiceNow() {
    auto pl = PlayLayer::get();
    if (!pl) return say("Open a level first");
    bool next = !pl->m_isPracticeMode;
    pl->togglePracticeMode(next);
    say(next ? "Practice is on." : "Practice is off.");
}
static void botAction(int i) {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level) return say("Open a level first");
    int id = pl->m_level->m_levelID.value();
    if (i == 2) return say(saveMacro(id) ? "Saved for this level" : "Nothing to save yet");
    if (i == 4) {
        std::error_code ec;
        std::filesystem::remove(toStd(std::string(macroPath(id).string())), ec);
        s_macro.clear();
        setMode("");
        if (Cerium::s_open) Cerium::s_open->rebuild();
        return say("Deleted this level's run");
    }
    if (i == 0) {
        bool next = !on("bot-record");
        if (next) {
            s_macro.clear();
            s_savedClear = false;
            s_held = false;
            setMode("bot-record");
            say("Recording. It saves when you stop or beat the level.");
        } else {
            bool ok = !s_macro.empty() && saveMacro(id);
            setMode("");
            say(ok ? "Saved this level." : "Stopped. The last saved run is still there.");
        }
        s_cheated = cheating();
        if (Cerium::s_open && Cerium::s_open->getParent()) Cerium::s_open->removeFromParent();
        return;
    }
    if (i == 3 && !loadMacro(id)) return say("No saved run for this level");
    if (i == 1) {
        s_path.clear();
        s_dec = 0;
        s_tries = 0;
        s_bestBot = 0;
        s_held = false;
        s_failQueued = false;
        s_macro.clear();
    }
    setMode(i == 1 ? "auto-bot" : "bot-play");
    s_cheated = true;
    restartLevel(pl);
}

static bool dangerAhead(PlayLayer* pl, PlayerObject* p, bool flying) {
    auto pos = p->getPosition();
    float up = p->m_isUpsideDown ? -1.f : 1.f;
    if (!pl->m_objects) return false;
    for (auto o : CCArrayExt<GameObject*>(pl->m_objects)) {
        float dx = o->getPositionX() - pos.x;
        if (dx < 0 || dx > 100) continue;
        float dy = (o->getPositionY() - pos.y) * up;
        bool spike = o->m_objectType == GameObjectType::Hazard || o->m_objectType == GameObjectType::AnimatedHazard;
        bool wall = o->m_objectType == GameObjectType::Solid && dy > -12 && dy < 28;
        if (flying) {
            if ((spike || wall) && dy <= 4 && dy > -70) return true;
        } else if ((spike && std::abs(dy) < 36) || (wall && dx > 28 && std::abs(dy) < 30)) {
            return true;
        }
    }
    return false;
}
static void serviceBot(PlayLayer* pl) {
    auto p = pl->m_player1;
    if (!p || p->m_isDead || s_botDied) return;
    s_step++;
    float x = p->getPositionX();
    if (on("bot-play") && !on("auto-bot") && !on("bot-record")) {
        if (x < s_lastX - 8.f) s_next = 0;
        while (s_next < s_macro.size() && s_macro[s_next].x <= x + 1.f) {
            auto e = s_macro[s_next++];
            s_botPress = true;
            pl->handleButton(e.down, e.button, e.p1);
            s_botPress = false;
        }
    }
    if (on("auto-bot") && s_step % 2 == 0) {
        bool flying = p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing;
        bool choose = flying || p->m_isOnGround || (p->m_touchingRings && p->m_touchingRings->count() > 0);
        if (choose) {
            if (s_dec >= (int)s_path.size()) s_path.push_back(dangerAhead(pl, p, flying) ? 1 : 0);
            bool want = s_path[s_dec] & 1;
            s_dec++;
            if (want != s_held) {
                s_held = want;
                s_macro.push_back({x, want ? 1 : 0, 1, 1});
                s_botPress = true;
                pl->handleButton(want, 1, true);
                s_botPress = false;
            }
        }
    }
    if (on("straight-fly") && !on("auto-bot") && !on("bot-play") && s_step % 2 == 0) {
        bool flying = p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing;
        if (flying && pl->m_objects) {
            auto pos = p->getPosition();
            float up = p->m_isUpsideDown ? -1.f : 1.f;
            float above = 240.f, below = 240.f;
            for (auto o : CCArrayExt<GameObject*>(pl->m_objects)) {
                float dx = o->getPositionX() - pos.x;
                if (dx < -20.f || dx > 110.f) continue;
                bool block = o->m_objectType == GameObjectType::Hazard || o->m_objectType == GameObjectType::AnimatedHazard ||
                    o->m_objectType == GameObjectType::Solid;
                if (!block) continue;
                float dy = (o->getPositionY() - pos.y) * up;
                if (dy > 10.f && dy < above) above = dy;
                if (dy < -10.f && -dy < below) below = -dy;
            }
            if (above < 220.f || below < 220.f) {
                float center = (above - below) * 0.5f;
                if (p->m_isBird) {
                    if (center > 14.f && s_step % 8 == 0) {
                        s_botPress = true;
                        pl->handleButton(true, 1, true);
                        pl->handleButton(false, 1, true);
                        s_botPress = false;
                    }
                } else if ((center > 0.f) != s_held) {
                    s_held = center > 0.f;
                    s_botPress = true;
                    pl->handleButton(s_held, 1, true);
                    s_botPress = false;
                }
            }
        }
    }
    s_lastX = x;
}
static void botFail(PlayLayer* pl) {
    if (s_failQueued) return;
    s_failQueued = true;
    s_bestBot = std::max(s_bestBot, (float)pl->getCurrentPercent());
    if (s_dec < (int)s_path.size()) s_path.resize(s_dec);
    while (!s_path.empty() && (s_path.back() & 2)) s_path.pop_back();
    bool giveUp = s_path.empty() ? s_tries > 12 : s_tries > 400;
    if (giveUp) {
        setMode("");
        say("Autobot stopped. Use Straight Fly, or record this part.");
    } else if (!s_path.empty()) {
        s_path.back() = (char)((s_path.back() ^ 1) | 2);
    }
    queueInMainThread([pl = Ref(pl), giveUp] {
        s_failQueued = false;
        s_botDied = false;
        if (!giveUp && pl->getParent() && on("auto-bot")) pl->resetLevel();
    });
}

static async::TaskHolder<web::WebResponse> s_update;
static async::TaskHolder<web::WebResponse> s_updateGet;
static bool zipOk(Pixels const& data) { return data.size() > 1000 && data[0] == 'P' && data[1] == 'K'; }
static void downloadUpdate() {
    auto req = web::WebRequest();
    s_updateGet.spawn(req.get(kPackageUrl), [](web::WebResponse res) {
        if (!res.ok()) return;
        auto data = res.data();
        if (!zipOk(data)) return;
        auto pending = Mod::get()->getSaveDir() / "pending-update.geode";
        if (file::writeBinary(pending, data)) say("Update downloaded. Restart Geometry Dash.");
    });
}
static std::tuple<int, int, int> parseVer(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\n' || s[b] == '\r')) b++;
    if (b && b < s.size() && (s[b] == 'v' || s[b] == 'V')) b++;
    else if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) b = 1;
    int a = 0, c = 0, d = 0, idx = 0, cur = 0;
    bool any = false;
    int* parts[3] = {&a, &c, &d};
    for (size_t i = b; i < s.size() && idx < 3; i++) {
        char ch = s[i];
        if (ch >= '0' && ch <= '9') {
            cur = cur * 10 + (ch - '0');
            any = true;
        } else if (ch == '.' && any) {
            *parts[idx++] = cur;
            cur = 0;
            any = false;
        }
    }
    if (any && idx < 3) *parts[idx] = cur;
    return {a, c, d};
}
static void checkUpdate() {
#ifdef GEODE_IS_WINDOWS
    static bool done = false;
    if (done) return;
    done = true;
    auto pending = Mod::get()->getSaveDir() / "pending-update.geode";
    if (auto staged = file::readBinary(pending)) {
        auto bytes = staged.unwrap();
        if (zipOk(bytes) && file::writeBinary(Mod::get()->getPackagePath(), bytes)) {
            std::error_code ec;
            std::filesystem::remove(toStd(std::string(pending.string())), ec);
            say("Cerium updated. Restart once more.");
            return;
        }
    }
    auto req = web::WebRequest();
    s_update.spawn(req.get(kVersionUrl), [](web::WebResponse res) {
        if (!res.ok()) return;
        auto data = res.data();
        std::string body(data.begin(), data.end());
        if (body.size() > 24 || body.find('<') != std::string::npos || body.find('v') == std::string::npos) return;
        if (parseVer(body) <= parseVer(kVersion)) return;
        downloadUpdate();
    });
#endif
}


static void addCeButton(CCNode* menu, float s) {
    if (!menu) return;
    menu->addChild(CCMenuItemExt::createSpriteExtra(logo(s), [](auto) { Cerium::open(); }));
    menu->updateLayout();
}
class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applySaved();
        checkUpdate();
        addCeButton(this->getChildByID("bottom-menu"), 34);
        return true;
    }
};
class $modify(GJGarageLayer) {
    bool init() {
        if (!GJGarageLayer::init()) return false;
        applySaved();
        return true;
    }
};
class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        addCeButton(this->getChildByID("right-button-menu"), 30);
    }
};

class $modify(CePlay, PlayLayer) {
    struct Fields {
        CCLabelBMFont* hud = nullptr;
        CCLabelBMFont* badge = nullptr;
        CCDrawNode* map = nullptr;
        CCDrawNode* fx = nullptr;
        CCDrawNode* crumbs = nullptr;
        CCLabelBMFont* follow = nullptr;
        int look2 = 0;
        bool wavePulsed = false;
        int tick = 0;
        float lastHit = 0;
        ccColor3B first = {255, 255, 255}, second = {255, 255, 255};
        bool painted = false, barHidden = false, pctHidden = false;
        std::vector<GameObject*> starts;
        int startIndex = -1;
        bool limitHit = false;
        CCDrawNode* guide = nullptr;
        CCLayerColor* flash = nullptr;
        CCDrawNode* panel = nullptr;
        CCPoint prev;
        std::vector<int> at;
        int hits = 0, frames = 0, bad = 0;
        float attempt = 0, hue = 0;
        bool was = false, hit = false, waveForced = false, hitForced = false;
        int look = 0;
        bool done = false;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        applySaved();
        auto win = CCDirector::get()->getWinSize();
        auto l = CCLabelBMFont::create("", "bigFont.fnt");
        l->setScale(0.32f);
        l->setOpacity(210);
        l->setAnchorPoint({0, 1});
        l->setPosition({8, win.height - 8});
        this->addChild(l, 1000);
        m_fields->hud = l;
        m_fields->panel = rounded({100, 100}, 8, {0.08f, 0.12f, 0.18f, 0.38f}, 0.6f, {1, 1, 1, 0.35f});
        this->addChild(m_fields->panel, 999);
        m_fields->flash = CCLayerColor::create({255, 50, 70, 0});
        this->addChild(m_fields->flash, 500);
        m_fields->map = CCDrawNode::create();
        m_fields->fx = CCDrawNode::create();
        this->addChild(m_fields->fx, 400);
        m_fields->crumbs = CCDrawNode::create();
        if (m_objectLayer) m_objectLayer->addChild(m_fields->crumbs, 899);
        m_fields->guide = CCDrawNode::create();
        if (m_objectLayer) {
            m_objectLayer->addChild(m_fields->map, 900);
            m_objectLayer->addChild(m_fields->guide, 901);
        }
        auto badge = CCLabelBMFont::create("", "bigFont.fnt");
        badge->setScale(0.4f);
        badge->setPosition({win.width / 2, win.height - 16});
        this->addChild(badge, 1001);
        m_fields->badge = badge;
        auto follow = CCLabelBMFont::create("", "bigFont.fnt");
        follow->setScale(0.35f);
        follow->setVisible(false);
        if (m_objectLayer) m_objectLayer->addChild(follow, 950);
        m_fields->follow = follow;
        if (level) loadMacro(level->m_levelID.value());
        if (m_player1) {
            m_fields->first = m_player1->getColor();
            m_fields->second = m_player1->m_playerColor2;
        }
        if (on("auto-practice")) queueInMainThread([self = Ref(this)] { if (self->getParent()) self->togglePracticeMode(true); });
        return true;
    }
    void resetLevel() {
        bool recording = on("bot-record");
        bool solving = on("auto-bot");
        noteAccuracy(m_fields->frames, m_fields->bad);
        PlayLayer::resetLevel();
        float x = m_player1 ? m_player1->getPositionX() : 0.f;
        float pct = this->getCurrentPercent();
        bool practiceKeep = recording && !solving && pct > 0.8f;
        if (practiceKeep) {
            std::erase_if(s_macro, [&](Ev const& e) { return e.x >= x - 1.f; });
        } else if (recording && !solving) {
            if (!s_savedClear && !s_macro.empty() && m_level) saveMacro(m_level->m_levelID.value());
            s_macro.clear();
            s_dec = 0;
            s_held = false;
        } else if (solving) {
            s_macro.clear();
            s_dec = 0;
            s_held = false;
        }
        s_next = 0;
        s_lastX = x;
        s_botDied = false;
        s_step = 0;
        s_jumps = 0;
        if (solving) s_tries++;
        s_cheated = cheating() || safeMode() == 1;
        auto f = m_fields.self();
        f->hits = f->frames = f->bad = 0;
        f->attempt = 0;
        f->at.clear();
        f->was = f->hit = false;
        if (f->map) f->map->clear();
        if (f->crumbs) f->crumbs->clear();
        f->limitHit = false;
        f->lastHit = 0;
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("hide-attempts"));
        f->look = 0;
        f->look2 = 0;
        f->done = false;
    }
    void update(float dt) {
        if (s_inPlayUpdate) return;
        s_inPlayUpdate = true;
        serviceBot(this);
        if (m_player1 && !m_player1->m_isDead) {
            static int wait = 0;
            static bool held = false;
            if (on("autoclicker") && !on("auto-bot") && !on("bot-play") && !on("straight-fly")) {
                if (--wait <= 0) {
                    held = !held;
                    int ms = Mod::get()->getSavedValue<int>(held ? "ac-hold" : "ac-release", 100);
                    wait = std::max(1, ms * 240 / 1000);
                    s_botPress = true;
                    this->handleButton(held, 1, true);
                    s_botPress = false;
                }
            } else if (held) {
                held = false;
                s_botPress = true;
                this->handleButton(false, 1, true);
                s_botPress = false;
            }
        }
        PlayLayer::update(dt);
        s_inPlayUpdate = false;
    }
    void addObject(GameObject* object) {
        PlayLayer::addObject(object);
        if (object->m_objectID == 31) m_fields->starts.push_back(object);
    }
    void switchStart(int dir) {
        auto f = m_fields.self();
        int n = (int)f->starts.size();
        if (!n) return say("This level has no start positions");
        std::sort(f->starts.begin(), f->starts.end(), [](GameObject* a, GameObject* b) { return a->getPositionX() < b->getPositionX(); });
        f->startIndex = (f->startIndex + dir + n + 1) % (n + 1);
        // index n means the real start of the level
        this->setActiveStartPosObject(f->startIndex < n ? static_cast<StartPosObject*>(f->starts[f->startIndex]) : nullptr);
        s_cheated = true;
        if (m_isPracticeMode) this->removeAllCheckpoints();
        this->resetLevelFromStart();
        this->startMusic();
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        f->attempt += dt;
        if (f->hit && !f->was) {
            f->hits++;
            f->at.push_back((int)this->getCurrentPercent());
            if (f->flash && on("flash")) {
                f->flash->stopAllActions();
                f->flash->setOpacity(80);
                f->flash->runAction(CCFadeTo::create(0.28f, 0));
            }
            if (f->map && m_player1) f->map->drawDot(m_player1->getPosition(), 4.5f, {1, 0.15f, 0.2f, 0.85f});
        }
        bool live = dt > 0.f && m_player1 && !m_player1->m_isDead && !f->done && this->getCurrentPercent() < 100.f;
        if (live) {
            f->frames++;
            if (f->hit) f->bad++;
        }
        f->was = f->hit;
        f->hit = false;
        if (m_player1 && !m_player1->m_isDead) {
            int look = on("hide-player") ? 1 : on("ghost") ? 2 : 0;
            if (look != f->look) {
                if (look == 0 && f->look != 0) {
                    m_player1->setVisible(true);
                    m_player1->setOpacity(255);
                } else if (look != 0) {
                    m_player1->setVisible(look != 1);
                    m_player1->setOpacity(look == 2 ? 80 : 255);
                }
                f->look = look;
            }
            if (on("rainbow") || on("rainbow2") || on("rainbow-wave")) f->hue += dt;
            if (on("rainbow") || on("rainbow2")) {
                auto c = [&](float o) {
                    return (GLubyte)(127 + 127 * sinf(f->hue * 3.f + o));
                };
                ccColor3B col = {c(0), c(2.1f), c(4.2f)};
                if (on("rainbow")) m_player1->setColor(col);
                if (on("rainbow2")) m_player1->setSecondColor(col);
            }
            if (m_player1->m_waveTrail) {
                if (on("no-wave")) m_player1->m_waveTrail->setVisible(false);
                else if (f->waveForced) m_player1->m_waveTrail->setVisible(true);
                f->waveForced = on("no-wave");
                if (on("rainbow-wave")) {
                    float h = f->hue * 3.f;
                    m_player1->m_waveTrail->setColor(
                        {(GLubyte)(127 + 127 * sinf(h)), (GLubyte)(127 + 127 * sinf(h + 2.f)),
                         (GLubyte)(127 + 127 * sinf(h + 4.f))}
                    );
                }
            }
        }
        if (f->guide) {
            f->guide->clear();
            if (m_player1 && on("guide")) {
                auto p = m_player1->getPosition();
                f->guide->drawSegment(p, p + CCPoint{160, 0}, 0.7f, {0.2f, 0.95f, 0.85f, 0.75f});
            }
            if (m_player1 && on("spike-radar") && m_objects) {
                auto pos = m_player1->getPosition();
                int drawn = 0;
                for (auto o : CCArrayExt<GameObject*>(m_objects)) {
                    if (drawn >= 24) break;
                    float dx = o->getPositionX() - pos.x;
                    if (dx < -30.f || dx > 210.f) continue;
                    auto kind = o->m_objectType;
                    if (kind != GameObjectType::Hazard && kind != GameObjectType::AnimatedHazard) continue;
                    if (std::abs(o->getPositionY() - pos.y) > 150.f) continue;
                    f->guide->drawDot(o->getPosition(), 6.f, {1.f, 0.28f, 0.32f, 0.85f});
                    drawn++;
                }
            }
            if (m_player1 && on("momentum")) {
                auto p = m_player1->getPosition();
                float vx = p.x - f->prev.x, vy = p.y - f->prev.y;
                for (int i = 1; i <= 8; i++)
                    f->guide->drawDot(p + CCPoint{vx * i * 2.2f, vy * i * 2.2f}, 2.f, {1, 1, 1, 0.4f});
            }
            if (m_player1) f->prev = m_player1->getPosition();
        }
        if (f->map) f->map->setVisible(on("death-map") || on("noclip"));
        if (m_debugDrawNode) {
            if (on("hitboxes")) {
                m_debugDrawNode->setVisible(true);
                this->updateDebugDraw();
            } else if (f->hitForced) m_debugDrawNode->setVisible(false);
            f->hitForced = on("hitboxes");
        }
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("hide-attempts"));
        if (m_progressBar && on("hide-bar")) m_progressBar->setVisible(false);
        if (m_percentageLabel) {
            if (on("hide-percent")) m_percentageLabel->setVisible(false);
            else if (on("accurate"))
                m_percentageLabel->setString(fmt::format("{:.2f}%", this->getCurrentPercent()).c_str());
        }
        auto now = std::chrono::steady_clock::now();
        std::erase_if(s_clicks, [&](float t) {
            return std::chrono::duration<float>(now - s_booted).count() - t > 1.f;
        });
        std::string s;
        if (on("fps")) s += fmt::format("FPS {}\n", s_fps);
        if (on("cps")) s += fmt::format("CPS {}\n", s_clicks.size());
        if (on("attempts") && m_level) s += fmt::format("Attempts {}\n", m_level->m_attempts.value());
        if (on("best") && m_level) s += fmt::format("Best {}%\n", m_level->m_normalPercent.value());
        if (on("clock")) {
            char buf[16] = {};
            auto t = std::time(nullptr);
            std::tm tm{};
#ifdef GEODE_IS_WINDOWS
            localtime_s(&tm, &t);
#else
            localtime_r(&t, &tm);
#endif
            std::strftime(buf, sizeof buf, "%H:%M", &tm);
            s += fmt::format("{}\n", buf);
        }
        if (on("session")) {
            int sec = (int)std::chrono::duration<float>(now - s_booted).count();
            s += fmt::format("Session {}:{:02d}\n", sec / 60, sec % 60);
        }
        if (on("attempt-time")) s += fmt::format("Attempt {:.1f}s\n", f->attempt);
        if (on("hits")) {
            s += fmt::format("Would die {}\n", f->hits);
            for (size_t i = f->at.size() > 4 ? f->at.size() - 4 : 0; i < f->at.size(); i++)
                s += fmt::format("  at {}%\n", f->at[i]);
        }
        if (on("accuracy"))
            s += fmt::format("Accuracy {:.2f}%\n", 100.f * (1.f - (float)f->bad / std::max(1, f->frames)));
        if (on("jumps")) s += fmt::format("Jumps {}\n", s_jumps);
        if (on("deaths")) s += fmt::format("Deaths {}\n", s_deaths);
        if (on("show-speed")) s += fmt::format("Speed {}x\n", speed());
        if (on("run-percent")) s += fmt::format("{:.2f}%\n", this->getCurrentPercent());
        if (on("best-gap") && m_level) {
            float here = this->getCurrentPercent();
            s += fmt::format("From best {:+.1f}\n", here - (float)m_level->m_normalPercent.value());
        }
        if (on("run-clicks")) s += fmt::format("Run clicks {}\n", macroClicks());
        if (on("show-bot") || on("auto-bot") || on("bot-record") || on("bot-play")) {
            if (on("bot-record")) s += "Recording\n";
            else if (on("auto-bot")) s += fmt::format("Solving try {}  best {:.0f}%\n", s_tries, s_bestBot);
            else if (on("bot-play")) s += "Playing run\n";
        }
        if (on("level-name") && m_level) s += fmt::format("{}\n", std::string(m_level->m_levelName));
        if (on("level-id") && m_level) s += fmt::format("ID {}\n", m_level->m_levelID.value());
        if (on("frames")) s += fmt::format("Step {}\n", s_step);
        static size_t peak = 0;
        static float runBest = 0;
        static int totalBase = 0, lastJumps = 0;
        if (s_jumps < lastJumps) totalBase += lastJumps;
        lastJumps = s_jumps;
        peak = std::max(peak, s_clicks.size());
        float pct = this->getCurrentPercent();
        runBest = std::max(runBest, pct);
        if (on("date")) {
            char buf[24] = {};
            auto t = std::time(nullptr);
            std::tm tm{};
#ifdef GEODE_IS_WINDOWS
            localtime_s(&tm, &t);
#else
            localtime_r(&t, &tm);
#endif
            std::strftime(buf, sizeof buf, "%b %d %Y", &tm);
            s += fmt::format("{}\n", buf);
        }
        if (on("creator") && m_level) s += fmt::format("By {}\n", std::string(m_level->m_creatorName));
        if (on("stars") && m_level) s += fmt::format("Stars {}\n", m_level->m_stars.value());
        if (on("practice-best") && m_level) s += fmt::format("Practice {}%\n", m_level->m_practicePercent);
        if (on("remaining")) s += fmt::format("Left {:.1f}%\n", std::max(0.f, 100.f - pct));
        if (on("objects") && m_objects) s += fmt::format("Objects {}\n", m_objects->count());
        if (on("peak-cps")) s += fmt::format("Peak CPS {}\n", peak);
        if (on("total-clicks")) s += fmt::format("Clicks {}\n", totalBase + s_jumps);
        if (on("run-best")) s += fmt::format("Session best {:.1f}%\n", runBest);
        if (auto p = m_player1) {
            if (on("mode")) s += fmt::format("{}\n", p->m_isShip ? "Ship" : p->m_isBall ? "Ball" : p->m_isBird ? "UFO" : p->m_isDart ? "Wave" : p->m_isRobot ? "Robot" : p->m_isSpider ? "Spider" : p->m_isSwing ? "Swing" : "Cube");
            if (on("gravity")) s += fmt::format("Gravity {}\n", p->m_isUpsideDown ? "flipped" : "normal");
            if (on("pos-x")) s += fmt::format("X {:.0f}\n", p->getPositionX());
            if (on("pos-y")) s += fmt::format("Y {:.0f}\n", p->getPositionY());
            if (on("y-speed")) s += fmt::format("Y speed {:.2f}\n", (float)p->m_yVelocity);
            if (on("icon-teal")) p->setColor({46, 224, 197});
            if (on("icon-white")) p->setColor({255, 255, 255});
            if (on("icon-black")) p->setColor({0, 0, 0});
            int paint = Mod::get()->getSavedValue<int>("paint-i");
            if (paint > 0 && paint <= 8 && !on("rainbow") && !on("icon-teal") && !on("icon-white") && !on("icon-black")) {
                ccColor3B cols[] = {
                    {255, 255, 255}, {0, 0, 0}, {46, 224, 197}, {255, 70, 90},
                    {255, 196, 40}, {255, 120, 200}, {80, 220, 120}, {80, 140, 255}
                };
                p->setColor(cols[paint - 1]);
            }
            if (on("trim-teal")) p->setSecondColor({46, 224, 197});
            if (on("trim-white")) p->setSecondColor({255, 255, 255});
            static bool pulsed = false;
            if (on("pulse")) p->setOpacity((GLubyte)(160 + 95 * sinf(f->attempt * 5.f)));
            else if (pulsed) p->setOpacity(255);
            pulsed = on("pulse");
            if (f->crumbs && on("crumbs") && ++f->tick % 4 == 0 && !p->m_isDead) f->crumbs->drawDot(p->getPosition(), 2.f, {0.2f, 0.95f, 0.85f, 0.6f});
            if (f->guide && on("height-line")) f->guide->drawSegment(p->getPosition() - CCPoint{300, 0}, p->getPosition() + CCPoint{400, 0}, 0.5f, {1, 1, 1, 0.45f});
        }
        if (f->crumbs) f->crumbs->setVisible(on("crumbs"));
        if (m_player1) {
            if (on("solid-wave") && m_player1->m_waveTrail) m_player1->m_waveTrail->m_isSolid = true;
            if (m_player1->m_waveTrail) {
                if (on("wave-pulse")) {
                    m_player1->m_waveTrail->setOpacity((GLubyte)(110 + 140 * (0.5f + 0.5f * sinf(f->attempt * 8.f))));
                    f->wavePulsed = true;
                } else if (f->wavePulsed) {
                    m_player1->m_waveTrail->setOpacity(255);
                    f->wavePulsed = false;
                }
            }
            if (m_player2) {
                int want = on("hide-p2") ? 1 : 0;
                if (want != f->look2) {
                    m_player2->setVisible(want == 0);
                    if (want == 0) m_player2->setOpacity(255);
                    f->look2 = want;
                }
            }
            if (f->follow) {
                f->follow->setVisible(on("follow-pct") && !m_player1->m_isDead);
                f->follow->setString(fmt::format("{:.0f}%", pct).c_str());
                f->follow->setPosition(m_player1->getPosition() + CCPoint{18.f, 22.f});
            }
            if (on("death-boxes") && !on("hitboxes") && m_debugDrawNode) {
                m_debugDrawNode->setVisible(m_player1->m_isDead);
                if (m_player1->m_isDead) this->updateDebugDraw();
            }
        }
        float acc100 = 100.f * (1.f - (float)f->bad / std::max(1, f->frames));
        bool tooLow = on("acc-limit") && f->frames > 60 && acc100 < Mod::get()->getSavedValue<int>("min-acc", 90);
        bool tooMany = on("death-limit") && f->hits >= Mod::get()->getSavedValue<int>("max-deaths", 10);
        if (on("noclip") && (tooLow || tooMany) && !f->limitHit) {
            f->limitHit = true;
            queueInMainThread([self = Ref(this)] { if (self->getParent()) self->resetLevel(); });
        }
        bool paintOn = on("rainbow") || on("rainbow2") || on("icon-teal") || on("icon-white") || on("icon-black") || on("trim-teal") || on("trim-white") || Mod::get()->getSavedValue<int>("paint-i") > 0;
        if (m_player1 && !paintOn && f->painted) {
            m_player1->setColor(f->first);
            m_player1->setSecondColor(f->second);
        }
        f->painted = paintOn;
        if (m_progressBar && !on("hide-bar") && f->barHidden) m_progressBar->setVisible(true);
        f->barHidden = on("hide-bar");
        if (m_percentageLabel && !on("hide-percent") && f->pctHidden) m_percentageLabel->setVisible(true);
        f->pctHidden = on("hide-percent");
        if (f->fx) {
            f->fx->clear();
            auto win = CCDirector::get()->getWinSize();
            auto box = [&](float x, float y, float w, float h, ccColor4F c) {
                CCPoint v[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
                f->fx->drawPolygon(v, 4, c, 0, c);
            };
            auto full = [&](ccColor4F c) { box(0, 0, win.width, win.height, c); };
            if (on("hit-tint") && f->was) full({1, 0, 0.1f, 0.28f});
            float age = std::chrono::duration<float>(now - s_booted).count() - s_clickAt;
            if (on("click-flash") && age >= 0.f && age < 0.08f) full({1, 1, 1, 0.2f});
            if (on("night")) full({0, 0, 0, 0.45f});
            if (on("teal-tint")) full({0, 0.6f, 0.55f, 0.18f});
            if (on("warm")) full({0.9f, 0.45f, 0, 0.16f});
            if (on("red-tint")) full({0.8f, 0, 0, 0.18f});
            if (on("cinema")) { box(0, 0, win.width, 24, {0, 0, 0, 1}); box(0, win.height - 24, win.width, 24, {0, 0, 0, 1}); }
            ccColor4F line = {1, 1, 1, 0.35f}, teal = {0.18f, 0.88f, 0.77f, 0.95f};
            if (on("center-line")) box(win.width / 2, 0, 1, win.height, line);
            if (on("crosshair")) { box(win.width / 2 - 6, win.height / 2, 12, 1, line); box(win.width / 2, win.height / 2 - 6, 1, 12, line); }
            if (on("grid")) for (int i = 1; i < 3; i++) { box(win.width * i / 3, 0, 1, win.height, line); box(0, win.height * i / 3, win.width, 1, line); }
            float part = std::clamp(pct / 100.f, 0.f, 1.f);
            if (on("top-bar")) box(0, win.height - 3, win.width * part, 3, teal);
            if (on("bottom-bar")) box(0, 0, win.width * part, 3, teal);
            if (on("side-bar")) box(0, 0, 3, win.height * part, teal);
            if (on("indicator")) box(win.width - 14, win.height - 14, 8, 8, cheating() || s_cheated ? ccColor4F{1, .2f, .25f, 1} : ccColor4F{.2f, 1, .4f, 1});
        }
        if (f->was) f->lastHit = f->attempt;
        if (on("noclip")) {
            float clean = 100.f * (1.f - (float)f->bad / std::max(1, f->frames));
            float best = Mod::get()->getSavedValue<float>("best-acc");
            if (on("nc-best")) s += fmt::format("Best accuracy {:.2f}%\n", best);
            if (on("nc-grade")) s += fmt::format("Grade {}\n", clean >= 99.9f ? "S" : clean >= 97 ? "A" : clean >= 92 ? "B" : clean >= 85 ? "C" : "D");
            if (on("nc-first") && !f->at.empty()) s += fmt::format("First death {}%\n", f->at.front());
            if (on("nc-last") && !f->at.empty()) s += fmt::format("Last death {}%\n", f->at.back());
            if (on("nc-clean")) s += fmt::format("Clean {:.1f}s\n", f->attempt - f->lastHit);
            if (on("nc-frames")) s += fmt::format("Hit frames {}\n", f->bad);
        }
        if (m_player1) {
            static bool wasRed = false;
            bool red = on("hit-red") && f->was;
            if (red) m_player1->setColor({255, 40, 60});
            else if (wasRed) m_player1->setColor(f->first);
            wasRed = red;
        }
        if (blockSave() && !on("hide-hud")) s += "Safe mode\n";
        if (on("hide-hud")) s.clear();
        int corner = Mod::get()->getSavedValue<int>("label-corner") % 4;
        float cx = corner % 2, cy = corner < 2 ? 1.f : 0.f;
        auto area = CCDirector::get()->getWinSize();
        CCPoint at = {cx ? area.width - 8 : 8, cy ? area.height - 8 : 8};
        if (f->hud) {
            f->hud->setString(s.c_str());
            f->hud->setScale(Mod::get()->getSavedValue<int>("label-size", 32) / 100.f);
            f->hud->setAnchorPoint({cx, cy});
            f->hud->setPosition(at);
        }
        if (f->hud && f->panel) {
            f->panel->setVisible(!s.empty());
            auto sz = f->hud->getScaledContentSize();
            f->panel->setScaleX((sz.width + 12) / 100.f);
            f->panel->setScaleY((sz.height + 8) / 100.f);
            f->panel->setPosition({at.x - cx * sz.width - 6, at.y - cy * sz.height - 4});
        }
        if (f->badge) {
            std::string mark = on("bot-record") ? "REC" : on("auto-bot") ? "SOLVE" : on("bot-play") ? "PLAY" : on("straight-fly") ? "FLY" : on("noclip") ? "NCLP" : "";
            if (mark.empty() && std::abs(speed() - 1.f) > 0.01f) mark = fmt::format("{:.2f}x", speed());
            f->badge->setString(mark.c_str());
            f->badge->setVisible(!mark.empty());
            f->badge->setColor(on("bot-record") ? ccColor3B{255, 70, 90} : ccColor3B{120, 255, 220});
            f->badge->setOpacity((GLubyte)(180 + 70 * sinf(f->attempt * 6.f)));
        }
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (on("auto-bot") && object != m_anticheatSpike) {
            if (!s_botDied) {
                s_botDied = true;
                botFail(this);
            }
            return;
        }
        bool canDie = (on("p1-dies") && player == m_player1) || (on("p2-dies") && player == m_player2) ||
            (on("nc-from") && this->getCurrentPercent() < Mod::get()->getSavedValue<int>("nc-start", 50));
        if (on("noclip") && !canDie && object != m_anticheatSpike) {
            m_fields->hit = true;
            return;
        }
        if (object != m_anticheatSpike && player && !player->m_isDead) {
            s_deaths++;
            if (on("death-map") && m_fields->map) m_fields->map->drawDot(player->getPosition(), 4, {1, 0.25f, 0.35f, 0.8f});
        }
        bool old = m_isTestMode;
        if (blockSave()) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = old;
        if (on("fast-respawn") && !on("auto-bot") && object != m_anticheatSpike && !m_fields->done) {
            queueInMainThread([self = Ref(this)] {
                if (self->getParent() && !self->m_fields->done) self->resetLevel();
            });
        }
    }
    void levelComplete() {
        m_fields->done = true;
        noteAccuracy(m_fields->frames, m_fields->bad);
        bool old = m_isTestMode;
        if (blockSave()) m_isTestMode = true;
        bool recorded = on("bot-record") || on("auto-bot");
        if (recorded && m_level && saveMacro(m_level->m_levelID.value())) s_savedClear = true;
        bool solved = on("auto-bot");
        PlayLayer::levelComplete();
        if (solved) {
            setMode("bot-play");
            say("Solved and saved. Play run watches it.");
        } else if (recorded) say("Run saved for this level.");
        m_isTestMode = old;
    }
};

class $modify(PlayerObject) {
    void playDeathEffect() {
        if (!on("no-death")) PlayerObject::playDeathEffect();
    }
    void activateStreak() {
        if (!on("no-trail")) PlayerObject::activateStreak();
    }
    bool pushButton(PlayerButton b) {
        if (b == PlayerButton::Jump) {
            s_jumps++;
            s_clicks.push_back(std::chrono::duration<float>(std::chrono::steady_clock::now() - s_booted).count());
            if (!s_botPress) s_clickAt = s_clicks.back();
        }
        return PlayerObject::pushButton(b);
    }
};
class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get() && on("bot-record") && !s_botPress && !on("bot-play")) {
            float x = m_player1 ? m_player1->getPositionX() : 0.f;
            s_macro.push_back({x, down ? 1 : 0, button, p1 ? 1 : 0});
        }
        GJBaseGameLayer::handleButton(down, button, p1);
        if (on("dual-click") && p1 && !s_botPress && m_player2 && m_player2->isVisible() && !m_player2->m_isDead) {
            s_botPress = true;
            GJBaseGameLayer::handleButton(down, button, false);
            s_botPress = false;
        }
    }
    void shakeCamera(float a, float b, float c) {
        if (!on("no-shake")) GJBaseGameLayer::shakeCamera(a, b, c);
    }
    void toggleFlipped(bool flip, bool instant) {
        if (on("no-mirror")) flip = false;
        if (on("instant-mirror")) instant = true;
        GJBaseGameLayer::toggleFlipped(flip, instant);
    }
};
class $modify(CCScheduler) {
    void update(float dt) {
        static float acc = 0;
        static int frames = 0;
        acc += dt;
        frames++;
        if (acc >= 0.5f) {
            s_fps = (int)(frames / acc);
            acc = 0;
            frames = 0;
        }
        auto pl = PlayLayer::get();
        bool menu = Cerium::s_open && Cerium::s_open->getParent();
        if (pl && !pl->m_isPaused && !menu) {
            if (on("stepper")) {
                dt = s_stepNow ? 1.f / 240.f : 0.f;
                s_stepNow = false;
            } else if (std::abs(speed() - 1.f) > 0.01f) dt *= speed();
        }
        CCScheduler::update(dt);
    }
};
$execute {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action != KeyboardInputData::Action::Press) return ListenerResult::Propagate;
        auto key = data.key;
        if (s_rebind) {
            if (key != KEY_Escape && key != KEY_None) {
                if (s_rebind == 1) Mod::get()->setSavedValue<int>("menu-key", (int)key);
                else Mod::get()->setSavedValue<int>("restart-key", (int)key);
            }
            s_rebind = 0;
            queueInMainThread([] {
                if (Cerium::s_open) Cerium::s_open->rebuild();
            });
            return ListenerResult::Stop;
        }
        if (!s_bindId.empty()) {
            if (key != KEY_Escape && key != KEY_None) Mod::get()->setSavedValue<int>("key-" + s_bindId, (int)key);
            s_bindId.clear();
            queueInMainThread([] { if (HackPopup::s_open) HackPopup::s_open->refresh(); });
            return ListenerResult::Stop;
        }
        bool menuOpen = Cerium::s_open && Cerium::s_open->getParent();
        if (auto pl = PlayLayer::get(); pl && !menuOpen && !pl->m_isPaused) {
            if (key == KEY_V) s_stepNow = true;
            if (on("startpos") && (key == KEY_Q || key == KEY_E)) static_cast<CePlay*>(pl)->switchStart(key == KEY_E ? 1 : -1);
        }
        if (!menuOpen) {
            for (auto const& h : HACKS) {
                if ((int)key != Mod::get()->getSavedValue<int>(std::string("key-") + h.id)) continue;
                pressHack(h.id);
            }
        }
        if ((int)key == menuKey()) Cerium::open();
        else if (!menuOpen && (int)key == restartKey() && on("r-restart")) {
            auto pl = PlayLayer::get();
            if (pl && !pl->m_isPaused) pl->resetLevel();
        }
        return ListenerResult::Propagate;
    }).leak();
}
