#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <ctime>
using namespace geode::prelude;

static bool on(std::string const& k) { return Mod::get()->getSavedValue<bool>(k); }
static float speed() { float s = Mod::get()->getSavedValue<float>("speed"); return s > 0 ? s : 1.f; }
static bool cheating() { return on("noclip") || on("hitboxes") || on("no-mirror") || speed() != 1.f; }
static bool s_cheated = false;
static int s_fps = 0;
static std::vector<float> s_clicks;
static float s_time = 0;

// ---------- glass ----------
static CCDrawNode* rounded(CCSize s, float r, ccColor4F fill, float bw = 0, ccColor4F border = {0,0,0,0}) {
    std::vector<CCPoint> p;
    CCPoint c[4] = {{s.width-r, s.height-r}, {r, s.height-r}, {r, r}, {s.width-r, r}};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j <= 8; j++) {
            float a = (i * 90 + j * 11.25f) * 0.0174533f;
            p.push_back({c[i].x + cosf(a) * r, c[i].y + sinf(a) * r});
        }
    auto d = CCDrawNode::create();
    d->drawPolygon(p.data(), p.size(), fill, bw, border);
    d->setContentSize(s);
    return d;
}

// frosted background: the scene, shrunk in steps, then stretched back
static CCNode* frost(CCSize size, CCPoint bottomLeft) {
    auto win = CCDirector::get()->getWinSize();
    auto full = CCRenderTexture::create(win.width, win.height);
    full->begin();
    CCDirector::get()->getRunningScene()->visit();
    full->end();
    auto tex = full->getSprite()->getTexture();
    float scale = 1.f;
    for (int i = 0; i < 3; i++) {
        scale /= 2;
        auto rt = CCRenderTexture::create(win.width * scale, win.height * scale);
        auto s = CCSprite::createWithTexture(tex);
        s->setFlipY(true);
        s->setAnchorPoint({0, 0});
        s->setScaleX(win.width * scale / s->getContentWidth());
        s->setScaleY(win.height * scale / s->getContentHeight());
        rt->begin(); s->visit(); rt->end();
        tex = rt->getSprite()->getTexture();
        tex->setAntiAliasTexParameters();
    }
    auto blur = CCSprite::createWithTexture(tex);
    blur->setFlipY(true);
    blur->setAnchorPoint({0, 0});
    blur->setScaleX(win.width / blur->getContentWidth());
    blur->setScaleY(win.height / blur->getContentHeight());
    blur->setPosition(ccp(-bottomLeft.x, -bottomLeft.y));
    auto clip = CCClippingNode::create(rounded(size, 18, {1,1,1,1}));
    clip->addChild(blur);
    clip->addChild(rounded(size, 18, {.08f,.1f,.18f,.4f}));
    return clip;
}

static CCNode* pill(std::string const& text, float w, float h, bool active) {
    auto n = rounded({w, h}, h / 2.2f,
        active ? ccColor4F{.25f,.65f,1,.65f} : ccColor4F{1,1,1,.12f}, .6f, {1,1,1,.45f});
    auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
    l->limitLabelWidth(w - 10, .4f, .1f);
    l->setPosition({w / 2, h / 2 + 1});
    n->addChild(l);
    return n;
}

class GlassPopup : public geode::Popup {
protected:
    bool glass(float w, float h, char const* title) {
        if (!Popup::init(w, h)) return false;
        m_bgSprite->setVisible(false);
        auto win = CCDirector::get()->getWinSize();
        CCPoint bl = {(win.width - w) / 2, (win.height - h) / 2};
        m_mainLayer->addChild(frost({w, h}, bl), -2);
        m_mainLayer->addChild(rounded({w, h}, 18, {1,1,1,.04f}, 1, {1,1,1,.55f}), -1);
        this->setTitle(title);
        return true;
    }
    void button(CCNode* face, float x, float y, std::function<void()> fn) {
        auto b = CCMenuItemExt::createSpriteExtra(face, [fn](auto) { fn(); });
        b->setPosition({x, y});
        m_buttonMenu->addChild(b);
    }
};

// ---------- T-Edit ----------
using Pixels = std::vector<uint8_t>;
static std::map<std::string, Pixels> s_originals;

static CCDictionary* frames() {
    struct A : CCSpriteFrameCache { using CCSpriteFrameCache::m_pSpriteFrames; };
    return static_cast<A*>(CCSpriteFrameCache::get())->*(&A::m_pSpriteFrames);
}
static CCSpriteFrame* frameFor(std::string const& name) {
    return static_cast<CCSpriteFrame*>(frames()->objectForKey(name));
}
// region of the sheet in pixels (width/height swap when stored rotated)
static CCRect region(CCSpriteFrame* f) {
    auto r = f->getRectInPixels();
    if (f->isRotated()) std::swap(r.size.width, r.size.height);
    return r;
}
static Pixels readRegion(CCSpriteFrame* f) {
    auto r = region(f);
    float k = CCDirector::get()->getContentScaleFactor();
    auto s = CCSprite::createWithTexture(f->getTexture(),
        CCRect(r.origin.x / k, r.origin.y / k, r.size.width / k, r.size.height / k));
    s->setAnchorPoint({0, 0});
    s->setBlendFunc({GL_ONE, GL_ZERO});
    auto rt = CCRenderTexture::create(r.size.width / k, r.size.height / k);
    rt->begin(); s->visit(); rt->end();
    auto img = rt->newCCImage();
    Pixels out;
    if (img && img->getWidth() == (int)r.size.width && img->getHeight() == (int)r.size.height)
        out.assign(img->getData(), img->getData() + (size_t)img->getWidth() * img->getHeight() * 4);
    CC_SAFE_RELEASE(img);
    return out;
}
static void writeRegion(CCSpriteFrame* f, Pixels const& px) {
    auto r = region(f);
    if (px.size() != (size_t)r.size.width * (size_t)r.size.height * 4) return;
    if (f->getTexture()->getPixelFormat() != kCCTexture2DPixelFormat_RGBA8888) return;
    ccGLBindTexture2D(f->getTexture()->getName());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, r.origin.x, r.origin.y, r.size.width, r.size.height,
        GL_RGBA, GL_UNSIGNED_BYTE, px.data());
}
static auto savePath(std::string name) {
    std::replace(name.begin(), name.end(), '/', '_');
    return Mod::get()->getSaveDir() / (name + ".cer");
}
static void applySaved() {
    for (auto [name, f] : CCDictionaryExt<std::string, CCSpriteFrame*>(frames())) {
        auto data = file::readBinary(savePath(name));
        if (!data) continue;
        if (!s_originals.contains(name)) s_originals[name] = readRegion(f);
        writeRegion(f, data.unwrap());
    }
}

class Editor : public GlassPopup {
    std::string m_name;
    Pixels m_px, m_undo;
    int m_w = 0, m_h = 0, m_color = 0, m_brush = 1;
    CCTexture2D* m_tex = nullptr;
    CCSprite* m_canvas = nullptr;

    void refresh() {
        ccGLBindTexture2D(m_tex->getName());
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_w, m_h, GL_RGBA, GL_UNSIGNED_BYTE, m_px.data());
    }
    bool paint(CCTouch* t) {
        auto p = m_canvas->convertToNodeSpace(t->getLocation());
        auto s = m_canvas->getContentSize();
        if (p.x < 0 || p.y < 0 || p.x >= s.width || p.y >= s.height) return false;
        int cx = p.x / s.width * m_w, cy = (1 - p.y / s.height) * m_h;
        static constexpr uint8_t C[7][4] = {{0,0,0,0},{255,255,255,255},{0,0,0,255},
            {255,60,60,255},{60,220,90,255},{60,140,255,255},{255,220,50,255}};
        int r = m_brush - 1;
        for (int y = std::max(0, cy - r); y <= std::min(m_h - 1, cy + r); y++)
            for (int x = std::max(0, cx - r); x <= std::min(m_w - 1, cx + r); x++)
                memcpy(&m_px[(y * m_w + x) * 4], C[m_color], 4);
        refresh();
        return true;
    }
    bool ccTouchBegan(CCTouch* t, CCEvent* e) override {
        auto before = m_px;
        if (paint(t)) { m_undo = before; return true; }
        return Popup::ccTouchBegan(t, e);
    }
    void ccTouchMoved(CCTouch* t, CCEvent*) override { paint(t); }

    void load(std::string const& path) {
        auto f = frameFor(m_name);
        auto img = new CCImage();
        if (f && img->initWithImageFile(path.c_str()) && img->getData()) {
            m_undo = m_px;
            bool rot = f->isRotated();
            int w = rot ? m_h : m_w, h = rot ? m_w : m_h;
            int iw = img->getWidth(), ih = img->getHeight(), n = img->hasAlpha() ? 4 : 3;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    auto src = img->getData() + ((y * ih / h) * iw + x * iw / w) * n;
                    int ax = rot ? h - 1 - y : x, ay = rot ? x : y;
                    auto dst = &m_px[(ay * m_w + ax) * 4];
                    memcpy(dst, src, 3);
                    dst[3] = n == 4 ? src[3] : 255;
                }
            refresh();
        } else Notification::create("Couldn't read that PNG")->show();
        img->release();
    }

    bool init(std::string const& name) {
        if (!glass(400, 270, "T-Edit")) return false;
        m_name = name;
        auto f = frameFor(name);
        if (!f) return false;
        m_px = readRegion(f);
        if (m_px.empty()) return false;
        if (!s_originals.contains(name)) s_originals[name] = m_px;
        m_undo = m_px;
        m_w = region(f).size.width; m_h = region(f).size.height;

        m_tex = new CCTexture2D();
        m_tex->initWithData(m_px.data(), kCCTexture2DPixelFormat_RGBA8888, m_w, m_h, CCSizeMake(m_w, m_h));
        m_tex->setAliasTexParameters();
        m_canvas = CCSprite::createWithTexture(m_tex);
        m_tex->release();
        m_canvas->setBlendFunc({GL_ONE, GL_ONE_MINUS_SRC_ALPHA});
        m_canvas->setScale(180 / std::max(m_canvas->getContentWidth(), m_canvas->getContentHeight()));
        if (f->isRotated()) m_canvas->setRotation(-90);
        m_canvas->setPosition({120, 135});
        auto back = rounded({196, 196}, 12, {.5f,.5f,.55f,.5f});
        back->setPosition({22, 37});
        m_mainLayer->addChild(back);
        m_mainLayer->addChild(m_canvas);

        char const* colors[7] = {"Erase","White","Black","Red","Green","Blue","Yellow"};
        for (int i = 0; i < 7; i++)
            button(pill(colors[i], 66, 20, false), 265, 220 - i * 24, [this, i, c = colors[i]] {
                m_color = i; Notification::create(c)->show();
            });
        for (int i = 0; i < 3; i++) {
            int size = 1 << i;
            button(pill(fmt::format("Brush {}", size), 66, 20, false), 345, 220 - i * 24,
                [this, size] { m_brush = size; });
        }
        button(pill("Upload PNG", 66, 20, false), 345, 140, [self = Ref(this)] {
            async::spawn(file::pick(file::PickMode::OpenFile, file::FilePickOptions{}),
                [self](file::PickResult res) {
                    if (!res) return;
                    auto path = res.unwrap();
                    if (path && self->getParent()) self->load(std::string(path->string()));
                });
        });
        button(pill("Undo", 66, 20, false), 345, 116, [this] { std::swap(m_px, m_undo); refresh(); });
        button(pill("Save", 66, 20, true), 345, 92, [this] {
            auto f = frameFor(m_name);
            if (!f) return;
            writeRegion(f, m_px);
            auto ok = file::writeBinary(savePath(m_name), m_px);
            Notification::create(ok ? "Saved" : "Save failed")->show();
        });
        button(pill("Reset", 66, 20, false), 345, 68, [this] {
            m_px = s_originals[m_name];
            if (auto f = frameFor(m_name)) writeRegion(f, m_px);
            // an empty save file is ignored on load
            (void)file::writeBinary(savePath(m_name), Pixels{});
            refresh();
        });
        return true;
    }
public:
    static void open(std::string const& name) {
        auto p = new Editor();
        if (p->init(name)) { p->autorelease(); p->show(); }
        else { delete p; Notification::create("Can't edit that texture")->show(); }
    }
};

class Browser : public GlassPopup {
    CCMenu* m_list = nullptr;
    void search(std::string const& q) {
        m_list->removeAllChildren();
        int n = 0;
        for (auto [name, f] : CCDictionaryExt<std::string, CCSpriteFrame*>(frames())) {
            if (!q.empty() && string::toLower(name).find(string::toLower(q)) == std::string::npos) continue;
            auto b = CCMenuItemExt::createSpriteExtra(pill(name, 270, 24, false),
                [name = std::string(name)](auto) { Editor::open(name); });
            b->setPosition({160, 165.f - n * 28});
            m_list->addChild(b);
            auto icon = CCSprite::createWithSpriteFrame(f);
            icon->setScale(22 / std::max({icon->getContentWidth(), icon->getContentHeight(), 1.f}));
            icon->setPosition({-16, 12});
            b->addChild(icon);
            if (++n == 6) break;
        }
    }
    bool init() override {
        if (!glass(320, 260, "Find a texture")) return false;
        auto input = TextInput::create(240, "e.g. spike, player_01");
        input->setPosition({160, 207});
        input->setCallback([this](std::string const& s) { search(s); });
        m_mainLayer->addChild(input);
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        search("");
        return true;
    }
public:
    static void open() {
        auto p = new Browser();
        if (p->init()) { p->autorelease(); p->show(); } else delete p;
    }
};

// ---------- menu ----------
struct Hack { char const* id; char const* name; int tab; };
static constexpr Hack HACKS[] = {
    {"noclip","Noclip",0}, {"no-death","No Death Effect",0}, {"no-trail","No Trail",0},
    {"no-wave","Hide Wave Trail",0}, {"hide-player","Hide Player",0}, {"ghost","Ghost Player",0},
    {"rainbow","Rainbow Icon",0},
    {"hitboxes","Show Hitboxes",1}, {"no-shake","No Camera Shake",1}, {"no-mirror","No Mirror",1},
    {"hide-attempts","Hide Attempts",1}, {"hide-bar","Hide Progress Bar",1},
    {"hide-percent","Hide Percent",1}, {"accurate","Accurate Percent",1},
    {"fps","FPS",2}, {"cps","CPS",2}, {"attempts","Total Attempts",2}, {"best","Best %",2},
    {"clock","Clock",2}, {"session","Session Timer",2}, {"hits","Noclip Hits",2},
};

class Cerium : public GlassPopup {
    CCMenu* m_page = nullptr;
    void page(int tab) {
        m_page->removeAllChildren();
        int n = 0;
        for (auto const& h : HACKS) {
            if (h.tab != tab) continue;
            auto b = CCMenuItemExt::createSpriteExtra(pill(h.name, 130, 28, on(h.id)),
                [this, id = std::string(h.id), tab](auto) {
                    Mod::get()->setSavedValue<bool>(id, !on(id));
                    if (cheating()) s_cheated = true;
                    // rebuild next frame, not while this button is still running
                    queueInMainThread([self = Ref(this), tab] { self->page(tab); });
                });
            b->setPosition({165.f + (n % 2) * 140, 190.f - (n / 2) * 36});
            m_page->addChild(b);
            n++;
        }
    }
    bool init() override {
        if (!glass(390, 260, "Cerium Client")) return false;
        m_page = CCMenu::create();
        m_page->setPosition({0, 0});
        m_mainLayer->addChild(m_page);
        char const* tabs[3] = {"Player", "Level", "HUD"};
        for (int i = 0; i < 3; i++)
            button(pill(tabs[i], 70, 28, false), 50, 190 - i * 36, [this, i] { page(i); });
        button(pill("T-Edit", 70, 28, true), 50, 75, [] { Browser::open(); });
        button(pill(fmt::format("Speed {}x", speed()), 130, 26, false), 235, 30, [this] {
            float list[] = {.5f, .75f, 1, 1.25f, 1.5f, 2}, next = .5f;
            for (float v : list) if (v > speed()) { next = v; break; }
            Mod::get()->setSavedValue<float>("speed", next);
            if (cheating()) s_cheated = true;
            Notification::create(fmt::format("Speed {}x (reopen to see)", next))->show();
        });
        page(0);
        return true;
    }
public:
    static void open() {
        auto p = new Cerium();
        if (p->init()) { p->autorelease(); p->show(); } else delete p;
    }
};

// ---------- hooks ----------
class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applySaved();
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(CCMenuItemExt::createSpriteExtra(pill("Ce", 34, 34, true), [](auto) { Cerium::open(); }));
            menu->updateLayout();
        }
        return true;
    }
};
class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (auto menu = this->getChildByID("right-button-menu")) {
            menu->addChild(CCMenuItemExt::createSpriteExtra(pill("Ce", 30, 30, true), [](auto) { Cerium::open(); }));
            menu->updateLayout();
        }
    }
};

class $modify(CePlay, PlayLayer) {
    struct Fields { CCLabelBMFont* hud = nullptr; int hits = 0; bool hit = false, was = false; float hue = 0; };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        applySaved();
        auto l = CCLabelBMFont::create("", "bigFont.fnt");
        l->setScale(.3f);
        l->setOpacity(180);
        l->setAnchorPoint({0, 1});
        l->setPosition({6, CCDirector::get()->getWinSize().height - 6});
        this->addChild(l, 1000);
        m_fields->hud = l;
        return true;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        s_cheated = cheating();
        m_fields->hits = 0;
        if (m_player1) { m_player1->setVisible(true); m_player1->setOpacity(255); }
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("hide-attempts"));
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (f->hit && !f->was) f->hits++;
        f->was = f->hit; f->hit = false;
        if (m_player1) {
            if (on("hide-player")) m_player1->setVisible(false);
            if (on("ghost")) m_player1->setOpacity(90);
            if (on("no-wave") && m_player1->m_waveTrail) m_player1->m_waveTrail->setVisible(false);
            if (on("rainbow")) {
                f->hue += dt * .03f;
                auto c = [&](float o) { return (GLubyte)(127 + 127 * sinf(f->hue * 3 + o)); };
                m_player1->setColor({c(0), c(2.1f), c(4.2f)});
            }
        }
        if (on("hitboxes") && m_debugDrawNode) { m_debugDrawNode->setVisible(true); this->updateDebugDraw(); }
        if (m_progressBar && on("hide-bar")) m_progressBar->setVisible(false);
        if (m_percentageLabel) {
            if (on("hide-percent")) m_percentageLabel->setVisible(false);
            else if (on("accurate"))
                m_percentageLabel->setString(fmt::format("{:.2f}%", this->getCurrentPercent()).c_str());
        }
        std::erase_if(s_clicks, [](float t) { return s_time - t > 1; });
        std::string s;
        if (on("fps")) s += fmt::format("FPS {}\n", s_fps);
        if (on("cps")) s += fmt::format("CPS {}\n", s_clicks.size());
        if (on("attempts")) s += fmt::format("Attempts {}\n", m_level->m_attempts.value());
        if (on("best")) s += fmt::format("Best {}%\n", m_level->m_normalPercent.value());
        if (on("clock")) {
            char buf[16]; auto now = std::time(nullptr);
            std::strftime(buf, sizeof buf, "%H:%M", std::localtime(&now));
            s += fmt::format("{}\n", buf);
        }
        if (on("session")) s += fmt::format("Session {}m\n", (int)s_time / 60);
        if (on("hits")) s += fmt::format("Hits {}\n", f->hits);
        if (s_cheated) s += "Safe mode\n";
        if (f->hud) f->hud->setString(s.c_str());
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (on("noclip") && object != m_anticheatSpike) { m_fields->hit = true; return; }
        bool old = m_isTestMode;
        if (s_cheated) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = old;
    }
    void levelComplete() {
        bool old = m_isTestMode;
        if (s_cheated || cheating()) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = old;
    }
};

class $modify(PlayerObject) {
    void playDeathEffect() { if (!on("no-death")) PlayerObject::playDeathEffect(); }
    void activateStreak() { if (!on("no-trail")) PlayerObject::activateStreak(); }
    bool pushButton(PlayerButton b) {
        if (b == PlayerButton::Jump) s_clicks.push_back(s_time);
        return PlayerObject::pushButton(b);
    }
};
class $modify(GJBaseGameLayer) {
    void shakeCamera(float a, float b, float c) { if (!on("no-shake")) GJBaseGameLayer::shakeCamera(a, b, c); }
    void toggleFlipped(bool flip, bool instant) {
        GJBaseGameLayer::toggleFlipped(on("no-mirror") ? false : flip, instant);
    }
};
class $modify(CCScheduler) {
    void update(float dt) {
        static float acc = 0; static int frameCount = 0;
        s_time += dt; acc += dt; frameCount++;
        if (acc >= .5f) { s_fps = frameCount / acc; acc = 0; frameCount = 0; }
        if (PlayLayer::get()) {
            if (cheating()) s_cheated = true;
            dt *= speed();
        }
        CCScheduler::update(dt);
    }
};
