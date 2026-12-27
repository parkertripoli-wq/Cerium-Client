#define protected public
#include <Geode/Geode.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#undef protected
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGarageLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/ui/TextInput.hpp>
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

static char const* kVersion = "v0.7.0";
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
    if (s < 0.5f || s > 2.f) return 1.f;
    return s;
}
static int safeMode() {
    int m = Mod::get()->getSavedValue<int>("safe");
    return m < 0 || m > 2 ? 0 : m;
}
static bool cheating() {
    return on("auto-bot") || on("bot-play") || on("bot-record") || on("noclip") || on("hitboxes") ||
        on("no-mirror") || speed() != 1.f;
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
    {"noclip", "Noclip", "Pass through spikes. Safe mode turns on.", 0},
    {"no-death", "No Death Effect", "Hides the death explosion.", 0},
    {"no-trail", "No Trail", "Removes the icon trail.", 0},
    {"no-wave", "Hide Wave Trail", "Hides the wave line.", 0},
    {"hide-player", "Hide Player", "Hides your icon. Size stays the same.", 0},
    {"ghost", "Ghost Player", "See-through icon. Size stays the same.", 0},
    {"rainbow", "Rainbow Icon", "Cycles your main color.", 0},
    {"rainbow2", "Rainbow Trim", "Cycles your second color.", 0},
    {"hitboxes", "Show Hitboxes", "Draws collision boxes.", 1},
    {"no-shake", "No Camera Shake", "Stops screen shake.", 1},
    {"no-mirror", "No Mirror", "Mirror portals do nothing.", 1},
    {"hide-attempts", "Hide Attempts", "Hides the attempt text.", 1},
    {"hide-bar", "Hide Progress Bar", "Hides the bar at the top.", 1},
    {"hide-percent", "Hide Percent", "Hides the percentage.", 1},
    {"accurate", "Accurate Percent", "Percent with two decimals.", 1},
    {"death-map", "Death Map", "Marks the spot when you die.", 1},
    {"rainbow-wave", "Rainbow Wave", "Colors the wave trail.", 1},
    {"r-restart", "Restart Key", "Press your restart key to retry.", 1},
    {"guide", "Guide Line", "A line straight ahead of you.", 1},
    {"momentum", "Momentum Dots", "Dots along your current arc.", 1},
    {"fps", "FPS", "Frames per second.", 2},
    {"cps", "CPS", "Clicks this second.", 2},
    {"attempts", "Attempts", "Attempts on this level.", 2},
    {"best", "Best Percent", "Your saved best percent.", 2},
    {"clock", "Clock", "The clock on your computer.", 2},
    {"session", "Session Time", "Time since Cerium opened.", 2},
    {"attempt-time", "Attempt Time", "Seconds in this attempt.", 2},
    {"hits", "Noclip Deaths", "Times you would have died.", 2},
    {"accuracy", "Noclip Accuracy", "How clean the noclip run is.", 2},
    {"jumps", "Jumps", "Jumps this attempt.", 2},
    {"deaths", "Deaths", "Deaths this session.", 2},
    {"show-speed", "Speed", "Shows the speed multiplier.", 2},
    {"show-bot", "Bot Status", "Recording, playing, or solving.", 2},
    {"run-percent", "Run Percent", "Current percent in the corner.", 2},
};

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
    add(rounded(s, 18, {0.90f, 0.95f, 1.f, 0.42f}, 1.15f, {1, 1, 1, 0.82f}), 0, 0);
    add(rounded({s.width - 2, s.height * 0.42f}, 16, {0.45f, 0.85f, 0.82f, 0.16f}), 1, s.height * 0.52f);
    add(rounded({s.width - 36, 8}, 4, {1, 1, 1, 0.38f}), 18, s.height - 18);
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
        active ? ccColor4F{0.12f, 0.62f, 0.58f, 0.78f} : ccColor4F{1, 1, 1, 0.14f},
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
class Cerium : public GlassPopup {
    CCMenu* m_page = nullptr;
    CCLabelBMFont* m_hint = nullptr;
    CCLabelBMFont* m_speedText = nullptr;
    int m_tab = 0;
    int m_skip = 0;
    std::string m_query;

    void hint(char const* text) {
        if (m_hint) m_hint->setString(text);
    }
    void page(int tab) {
        m_tab = tab;
        m_page->removeAllChildren();
        char const* tabs[5] = {"Play", "Level", "HUD", "Bot", "Keys"};
        for (int i = 0; i < 5; i++) {
            auto b = CCMenuItemExt::createSpriteExtra(pill(tabs[i], 72, 24, i == tab && m_query.empty()), [this, i](auto) {
                m_query.clear();
                m_skip = 0;
                queueInMainThread([self = Ref(this), i] { self->page(i); });
            });
            b->setPosition({46, 198.f - i * 28});
            m_page->addChild(b);
        }
        if (!m_query.empty()) {
            hint("Search results. Clear the box to use tabs.");
            std::vector<Hack const*> hits;
            auto q = string::toLower(m_query);
            for (auto const& h : HACKS) {
                if (string::toLower(h.name).find(q) != std::string::npos ||
                    string::toLower(h.hint).find(q) != std::string::npos)
                    hits.push_back(&h);
            }
            int n = 0;
            for (int i = m_skip; i < (int)hits.size() && n < 8; i++, n++) addHack(*hits[i], n);
            return;
        }
        if (tab == 3) {
            hint("Record keeps practice checkpoints. Finishing saves the run.");
            auto pl = PlayLayer::get();
            std::string status = "Open a level to use the bot.";
            if (pl && pl->m_level) {
                int id = pl->m_level->m_levelID.value();
                auto data = file::readBinary(Mod::get()->getSaveDir() / fmt::format("macro{}.bin", id));
                bool saved = data && data.unwrap().size() > 8;
                status = saved ? "This level has a saved run." : "This level has no saved run.";
                if (on("bot-record")) status = "Recording now. REC is on screen.";
                else if (on("auto-bot")) status = "Solving now. It saves if it finishes.";
                else if (on("bot-play")) status = "Playing the saved run.";
            }
            auto label = CCLabelBMFont::create(status.c_str(), "chatFont.fnt");
            if (!label) label = CCLabelBMFont::create(status.c_str(), "bigFont.fnt");
            label->setScale(0.55f);
            label->setPosition({230, 206});
            m_page->addChild(label);
            char const* names[5] = {"Record", "Autobot", "Save run", "Play run", "Delete run"};
            bool lit[5] = {on("bot-record"), on("auto-bot"), false, on("bot-play"), false};
            char const* help[5] = {
                "Turn on, then play. Practice deaths keep earlier clicks.",
                "Looks ahead, retries in safe mode, saves a clear if it finds one.",
                "Save the clicks you have for this level.",
                "Restart and play this level's saved run.",
                "Delete this level's saved run.",
            };
            for (int i = 0; i < 5; i++) {
                auto b = CCMenuItemExt::createSpriteExtra(pill(names[i], 200, 26, lit[i]), [this, i, help](auto) {
                    hint(help[i]);
                    queueInMainThread([i] { botAction(i); });
                });
                b->setPosition({240, 176.f - i * 30});
                m_page->addChild(b);
            }
            return;
        }
        if (tab == 4) {
            hint(s_rebind ? "Press a key. Escape cancels." : "Pick a key, then press it.");
            auto mk = CCMenuItemExt::createSpriteExtra(
                pill(fmt::format("Menu key: {}", keyLabel(menuKey())), 220, 28, s_rebind == 1),
                [this](auto) {
                    s_rebind = 1;
                    queueInMainThread([self = Ref(this)] { self->page(4); });
                }
            );
            mk->setPosition({240, 170});
            m_page->addChild(mk);
            auto rk = CCMenuItemExt::createSpriteExtra(
                pill(fmt::format("Retry key: {}", keyLabel(restartKey())), 220, 28, s_rebind == 2),
                [this](auto) {
                    s_rebind = 2;
                    queueInMainThread([self = Ref(this)] { self->page(4); });
                }
            );
            rk->setPosition({240, 132});
            m_page->addChild(rk);
            char const* safeName[3] = {"Safe mode: Auto", "Safe mode: Always", "Safe mode: Off"};
            auto sb = CCMenuItemExt::createSpriteExtra(pill(safeName[safeMode()], 220, 28, safeMode() != 2), [this](auto) {
                Mod::get()->setSavedValue<int>("safe", (safeMode() + 1) % 3);
                queueInMainThread([self = Ref(this)] { self->page(4); });
            });
            sb->setPosition({240, 94});
            m_page->addChild(sb);
            auto fix = CCMenuItemExt::createSpriteExtra(pill("Restore icons", 220, 28, false), [](auto) {
                clearIconEdits();
            });
            fix->setPosition({240, 56});
            m_page->addChild(fix);
            return;
        }
        hint(tab == 0 ? "Player tools. None of these change your size."
              : tab == 1 ? "Level tools."
                         : "Corner readouts. Turn on only what you want.");
        int n = 0, seen = 0;
        for (auto const& h : HACKS) {
            if (h.tab != tab) continue;
            if (seen++ < m_skip) continue;
            if (n == 8) break;
            addHack(h, n++);
        }
    }
    void addHack(Hack const& h, int n) {
        auto b = CCMenuItemExt::createSpriteExtra(pill(h.name, 136, 26, on(h.id)), [this, h](auto) {
            Mod::get()->setSavedValue<bool>(h.id, !on(h.id));
            if (h.id == std::string("auto-bot")) {
                s_path.clear();
                s_tries = 0;
                s_bestBot = 0;
            }
            if (cheating()) s_cheated = true;
            hint(h.hint);
            queueInMainThread([self = Ref(this), tab = m_tab] { self->page(tab); });
        });
        b->setPosition({168.f + (n % 2) * 142, 196.f - (n / 2) * 30});
        m_page->addChild(b);
    }

    bool init() override {
        if (!glass(400, 270, "Cerium")) return false;
        auto input = TextInput::create(200, "search tools");
        input->setPosition({250, 228});
        input->hideBG();
        auto field = pill("", 210, 26, false);
        field->setPosition({145, 215});
        m_mainLayer->addChild(field);
        m_mainLayer->addChild(input);
        m_hint = CCLabelBMFont::create("", "chatFont.fnt");
        if (!m_hint) m_hint = CCLabelBMFont::create("", "bigFont.fnt");
        m_hint->setScale(0.48f);
        m_hint->setAnchorPoint({0, 0.5f});
        m_hint->setPosition({96, 44});
        m_mainLayer->addChild(m_hint);
        m_page = CCMenu::create();
        m_page->setPosition({0, 0});
        m_mainLayer->addChild(m_page);
        input->setCallback([this](std::string const& s) {
            m_query = s;
            m_skip = 0;
            page(m_tab);
        });
        button(pill("T-Edit", 72, 24, true), 46, 22, [] { Browser::open(); });
        auto face = pill(fmt::format("Speed {}x", speed()), 136, 24, false);
        m_speedText = static_cast<CCLabelBMFont*>(face->getChildByID("text"));
        button(face, 300, 18, [this] {
            float list[] = {.5f, .75f, 1.f, 1.25f, 1.5f, 2.f};
            float next = .5f;
            for (float v : list)
                if (v > speed() + 0.01f) {
                    next = v;
                    break;
                }
            Mod::get()->setSavedValue<float>("speed", next);
            if (cheating()) s_cheated = true;
            if (m_speedText) m_speedText->setString(fmt::format("Speed {}x", next).c_str());
            hint("Music stays at normal speed.");
        });
        page(0);
        return true;
    }

public:
    static inline Cerium* s_open = nullptr;
    ~Cerium() override {
        if (s_open == this) s_open = nullptr;
    }
    void rebuild() { page(m_tab); }
    static void open() {
        if (s_open && s_open->getParent()) {
            s_open->removeFromParent();
            return;
        }
        auto p = new Cerium();
        if (p->init()) {
            p->autorelease();
            s_open = p;
            p->show();
        } else delete p;
    }
};

static auto macroPath(int id) { return Mod::get()->getSaveDir() / fmt::format("macro{}.bin", id); }
static void setMode(char const* mode) {
    for (auto k : {"bot-record", "auto-bot", "bot-play"})
        Mod::get()->setSavedValue<bool>(k, std::string(k) == mode);
}
static bool saveMacro(int id) {
    if (s_macro.empty()) return false;
    Pixels bytes = {'C', 'E', '0', '7'};
    auto p = reinterpret_cast<uint8_t const*>(s_macro.data());
    bytes.insert(bytes.end(), p, p + s_macro.size() * sizeof(Ev));
    return (bool)file::writeBinary(macroPath(id), bytes);
}
static bool loadMacro(int id) {
    s_macro.clear();
    auto d = file::readBinary(macroPath(id));
    if (!d) return false;
    auto bytes = d.unwrap();
    if (bytes.size() < 8 || bytes[0] != 'C' || bytes[1] != 'E' || bytes[2] != '0' || bytes[3] != '7') return false;
    size_t n = (bytes.size() - 4) / sizeof(Ev);
    s_macro.resize(n);
    memcpy(s_macro.data(), bytes.data() + 4, n * sizeof(Ev));
    s_next = 0;
    return !s_macro.empty();
}
static void restartLevel(PlayLayer* pl) {
    if (Cerium::s_open && Cerium::s_open->getParent()) Cerium::s_open->removeFromParent();
    auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0);
    if (pause) pause->onRestart(nullptr);
    else pl->resetLevel();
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
        setMode(next ? "bot-record" : "");
        if (next) s_macro.clear();
        s_cheated = cheating();
        if (Cerium::s_open && Cerium::s_open->getParent()) Cerium::s_open->removeFromParent();
        return say(next ? "Recording. REC stays on screen." : "Recording stopped.");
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
    if (on("auto-bot") && s_step % 5 == 0) {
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
    s_lastX = x;
}
static void botFail(PlayLayer* pl) {
    if (s_failQueued) return;
    s_failQueued = true;
    s_bestBot = std::max(s_bestBot, (float)pl->getCurrentPercent());
    if (s_dec < (int)s_path.size()) s_path.resize(s_dec);
    while (!s_path.empty() && (s_path.back() & 2)) s_path.pop_back();
    bool giveUp = s_path.empty() || s_tries > 400;
    if (giveUp) {
        setMode("");
        say("Autobot stopped. Record this part yourself.");
    } else {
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
    menu->addChild(CCMenuItemExt::createSpriteExtra(pill("Ce", s, s, true), [](auto) { Cerium::open(); }));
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
        CCDrawNode* guide = nullptr;
        CCLayerColor* flash = nullptr;
        CCDrawNode* panel = nullptr;
        CCPoint prev;
        std::vector<int> at;
        int hits = 0, frames = 0, bad = 0;
        float attempt = 0, hue = 0;
        bool was = false, hit = false, waveForced = false, hitForced = false;
        int look = 0;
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
        if (level) loadMacro(level->m_levelID.value());
        return true;
    }
    void resetLevel() {
        bool recording = on("bot-record");
        bool solving = on("auto-bot");
        PlayLayer::resetLevel();
        float x = m_player1 ? m_player1->getPositionX() : 0.f;
        float pct = this->getCurrentPercent();
        bool practiceKeep = recording && !solving && pct > 0.8f;
        if (practiceKeep) {
            std::erase_if(s_macro, [&](Ev const& e) { return e.x >= x - 1.f; });
        } else if (recording || solving) {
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
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("hide-attempts"));
        f->look = 0;
    }
    void update(float dt) {
        if (s_inPlayUpdate) {
            PlayLayer::update(dt);
            return;
        }
        s_inPlayUpdate = true;
        serviceBot(this);
        float spd = speed();
        if (on("auto-bot")) spd = std::min(2.f, std::max(spd, 1.5f));
        PlayLayer::update(dt * spd);
        s_inPlayUpdate = false;
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        f->attempt += dt;
        static float acc = 0;
        static int frames = 0;
        acc += dt;
        frames++;
        if (acc >= 0.5f) {
            s_fps = (int)(frames / acc);
            acc = 0;
            frames = 0;
        }
        if (f->hit && !f->was) {
            f->hits++;
            f->at.push_back((int)this->getCurrentPercent());
            if (f->flash) {
                f->flash->stopAllActions();
                f->flash->setOpacity(80);
                f->flash->runAction(CCFadeTo::create(0.28f, 0));
            }
            if (f->map && m_player1) f->map->drawDot(m_player1->getPosition(), 4.5f, {1, 0.15f, 0.2f, 0.85f});
        }
        f->frames++;
        if (f->hit) f->bad++;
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
            if (on("rainbow") || on("rainbow2")) {
                f->hue += dt;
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
            s += fmt::format("Accuracy {:.1f}%\n", 100.f * (1.f - (float)f->bad / std::max(1, f->frames)));
        if (on("jumps")) s += fmt::format("Jumps {}\n", s_jumps);
        if (on("deaths")) s += fmt::format("Deaths {}\n", s_deaths);
        if (on("show-speed")) s += fmt::format("Speed {}x\n", speed());
        if (on("run-percent")) s += fmt::format("{:.2f}%\n", this->getCurrentPercent());
        if (on("show-bot") || on("auto-bot") || on("bot-record") || on("bot-play")) {
            if (on("bot-record")) s += "Recording\n";
            else if (on("auto-bot")) s += fmt::format("Solving try {}  best {:.0f}%\n", s_tries, s_bestBot);
            else if (on("bot-play")) s += "Playing run\n";
        }
        if (blockSave()) s += "Safe mode\n";
        if (f->hud) f->hud->setString(s.c_str());
        if (f->hud && f->panel) {
            f->panel->setVisible(!s.empty());
            auto sz = f->hud->getScaledContentSize();
            f->panel->setScaleX((sz.width + 12) / 100.f);
            f->panel->setScaleY((sz.height + 8) / 100.f);
            f->panel->setPosition({2, CCDirector::get()->getWinSize().height - 4 - sz.height - 8});
        }
        if (f->badge) {
            char const* mark = on("bot-record") ? "REC" : on("auto-bot") ? "SOLVE" : on("bot-play") ? "PLAY" : "";
            f->badge->setString(mark);
            f->badge->setVisible(mark[0]);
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
        if (on("noclip") && object != m_anticheatSpike) {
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
    }
    void levelComplete() {
        bool old = m_isTestMode;
        if (blockSave()) m_isTestMode = true;
        bool recorded = on("bot-record") || on("auto-bot");
        if (recorded && m_level) saveMacro(m_level->m_levelID.value());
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
    }
    void shakeCamera(float a, float b, float c) {
        if (!on("no-shake")) GJBaseGameLayer::shakeCamera(a, b, c);
    }
    void toggleFlipped(bool flip, bool instant) {
        if (on("no-mirror")) flip = false;
        GJBaseGameLayer::toggleFlipped(flip, instant);
    }
};
class $modify(CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down, bool repeat, double ts) {
        if (down && !repeat) {
            if (s_rebind) {
                if (key != KEY_Escape && key != KEY_None) {
                    if (s_rebind == 1) Mod::get()->setSavedValue<int>("menu-key", (int)key);
                    else Mod::get()->setSavedValue<int>("restart-key", (int)key);
                }
                s_rebind = 0;
                queueInMainThread([] {
                    if (Cerium::s_open) Cerium::s_open->rebuild();
                });
                return true;
            }
            bool menuOpen = Cerium::s_open && Cerium::s_open->getParent();
            if ((int)key == menuKey()) Cerium::open();
            else if (!menuOpen && (int)key == restartKey() && on("r-restart")) {
                auto pl = PlayLayer::get();
                if (pl && !pl->m_isPaused) pl->resetLevel();
            }
        }
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, ts);
    }
};
