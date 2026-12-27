#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/GJGarageLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <ctime>
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
using namespace geode::prelude;

static bool on(std::string const& k) { return Mod::get()->getSavedValue<bool>(k); }
static float speed() { float s = Mod::get()->getSavedValue<float>("speed"); return s > 0 ? s : 1.f; }
static bool cheating() { return on("auto-bot") || on("bot-play") || on("noclip") || on("hitboxes") || on("no-mirror") || speed() != 1.f; }
static bool s_cheated = false;
static int s_fps = 0;
static std::vector<float> s_clicks;
static float s_time = 0;
struct Ev { int step; int down; int button; int p1; };
static std::vector<Ev> s_macro;
static size_t s_next = 0;
static int s_step = 0, s_jumps = 0, s_deaths = 0;
static bool s_botPress = false;
static std::vector<char> s_path;
static size_t s_dec = 0;
static bool s_held = false, s_botDied = false;
static int s_tries = 0, s_gap = 4;
static float s_bestBot = 0;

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

static char const* VS = R"(
attribute vec4 a_position; attribute vec2 a_texCoord; attribute vec4 a_color;
#ifdef GL_ES
varying mediump vec2 v_uv;
#else
varying vec2 v_uv;
#endif
void main() { gl_Position = CC_MVPMatrix * a_position; v_uv = a_texCoord; })";
static char const* FS = R"(
#ifdef GL_ES
precision mediump float;
#endif
varying vec2 v_uv; uniform sampler2D CC_Texture0; uniform vec2 u_size;
void main() {
    vec2 p = (v_uv - 0.5) * u_size;
    vec2 q = abs(p) - u_size * 0.5 + 22.0;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 22.0;
    float edge = smoothstep(-28.0, 0.0, d);
    vec2 uv = v_uv - (p / u_size) * edge * edge * 0.22;
    vec3 c = vec3(0.0);
    for (int x = -3; x <= 3; x++) for (int y = -3; y <= 3; y++)
        c += texture2D(CC_Texture0, uv + vec2(float(x), float(y)) * 2.2 / u_size).rgb;
    c = c / 49.0 * 0.78 + vec3(0.07, 0.09, 0.15);
    float rim = smoothstep(-3.0, -0.5, d);
    c += rim * (0.25 + 0.5 * abs(v_uv.x + v_uv.y - 1.0)) + pow(v_uv.y, 5.0) * 0.16;
    gl_FragColor = vec4(c, 1.0 - smoothstep(-1.0, 0.5, d));
})";

static CCNode* frost(CCSize size, CCPoint bl) {
    auto win = CCDirector::get()->getWinSize();
    auto full = CCRenderTexture::create(win.width, win.height);
    full->begin();
    CCDirector::get()->getRunningScene()->visit();
    full->end();
    auto shot = CCSprite::createWithTexture(full->getSprite()->getTexture());
    shot->setFlipY(true);
    shot->setAnchorPoint({0, 0});
    shot->setScaleX(win.width / shot->getContentWidth());
    shot->setScaleY(win.height / shot->getContentHeight());
    shot->setPosition(ccp(-bl.x, -bl.y));
    auto part = CCRenderTexture::create(size.width, size.height);
    part->begin(); shot->visit(); part->end();
    auto glass = CCSprite::createWithTexture(part->getSprite()->getTexture());
    glass->setFlipY(true);
    glass->setAnchorPoint({0, 0});
    glass->setScaleX(size.width / glass->getContentWidth());
    glass->setScaleY(size.height / glass->getContentHeight());
    auto pr = new CCGLProgram();
    pr->initWithVertexShaderByteArray(VS, FS);
    pr->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
    pr->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
    pr->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
    if (pr->link()) {
        pr->updateUniforms();
        pr->use();
        pr->setUniformLocationWith2f(pr->getUniformLocationForName("u_size"), size.width, size.height);
        glass->setShaderProgram(pr);
    }
    pr->release();
    return glass;
}

static CCNode* pill(std::string const& text, float w, float h, bool active) {
    auto n = rounded({w, h}, h / 2.2f, {0,0,0,0});
    auto shade = rounded({w, h}, h / 2.2f, {0,0,0,.18f});
    shade->setPosition({0, -2});
    n->addChild(shade);
    auto body = rounded({w, h}, h / 2.2f,
        active ? ccColor4F{.25f,.65f,1,.65f} : ccColor4F{1,1,1,.12f}, .9f, {1,1,1,.55f});
    n->addChild(body);
    auto shine = rounded({w - 8, h * .38f}, h * .18f, {1,1,1,.13f});
    shine->setPosition({4, h * .56f});
    n->addChild(shine);
    auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
    l->setID("text");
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
        this->setTitle(title);
        if (m_closeBtn) m_closeBtn->setVisible(false);
        button(pill("X", 28, 28, false), 6, h - 6, [this] { this->onClose(nullptr); });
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
    int pw = ceilf(r.size.width / k), ph = ceilf(r.size.height / k);
    auto rt = CCRenderTexture::create(pw, ph);
    rt->begin(); s->visit(); rt->end();
    auto img = rt->newCCImage();
    Pixels out;
    int w = r.size.width, h = r.size.height;
    if (img && img->getWidth() >= w && img->getHeight() >= h)
        for (int y = img->getHeight() - h; y < img->getHeight(); y++) {
            auto row = img->getData() + (size_t)y * img->getWidth() * 4;
            out.insert(out.end(), row, row + w * 4);
        }
    CC_SAFE_RELEASE(img);
    return out;
}
static void writeRegion(CCSpriteFrame* f, Pixels const& px) {
    auto r = region(f);
    if (px.size() != (size_t)r.size.width * (size_t)r.size.height * 4) return;
#ifndef GEODE_IS_WINDOWS
    if (f->getTexture()->getPixelFormat() != kCCTexture2DPixelFormat_RGBA8888) return;
#endif
    ccGLBindTexture2D(f->getTexture()->getName());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, r.origin.x, r.origin.y, r.size.width, r.size.height,
        GL_RGBA, GL_UNSIGNED_BYTE, px.data());
}
static auto savePath(std::string name) {
    std::replace(name.begin(), name.end(), '/', '_');
    return Mod::get()->getSaveDir() / (name + ".cer");
}
static void loadAllSheets();
static std::filesystem::path toStd(std::string const& t) { return std::u8string(t.begin(), t.end()); }
static void applySaved() {
    std::error_code ec;
    std::vector<std::string> names;
    for (auto& e : std::filesystem::directory_iterator(toStd(std::string(Mod::get()->getSaveDir().string())), ec)) {
        if (e.path().extension() != ".cer") continue;
        auto u = e.path().stem().u8string();
        names.emplace_back(u.begin(), u.end());
    }
    if (names.empty()) return;
    loadAllSheets();  // icon sheets must exist before their edits can be applied
    for (auto& name : names) {
        auto f = frameFor(name);
        auto data = file::readBinary(savePath(name));
        if (!f || !data) continue;
        if (!s_originals.contains(name)) s_originals[name] = readRegion(f);
        writeRegion(f, data.unwrap());
    }
}

// loads every sprite sheet so T-Edit can list all textures
static void loadAllSheets() {
    static bool done = false;
    if (done) return;
    done = true;
    std::error_code ec;
    auto root = toStd(std::string(dirs::getGameDir().string())) / "Resources";
    for (auto dir : {std::string(""), std::string("icons/")}) {
        for (auto& e : std::filesystem::directory_iterator(root / dir, ec)) {
            auto u = e.path().filename().u8string();
            std::string n(u.begin(), u.end());
            auto dot = n.rfind('.');
            if (dot == std::string::npos || n.find("-hd") != std::string::npos || n.find("-uhd") != std::string::npos) continue;
            auto ext = n.substr(dot);
            if (ext == ".plist" && (!dir.empty() || n.find("Sheet") != std::string::npos))
                CCSpriteFrameCache::get()->addSpriteFramesWithFile((dir + n).c_str());
            else if (ext == ".png" && (n.starts_with("game_bg") || n.starts_with("groundSquare"))) {
                if (auto t = CCTextureCache::get()->addImage(n.c_str(), false))
                    CCSpriteFrameCache::get()->addSpriteFrame(CCSpriteFrame::createWithTexture(t, CCRect({0, 0}, t->getContentSize())), n.c_str());
            }
        }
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
        int r = m_brush * std::max(1, std::max(m_w, m_h) / 160) - 1;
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

    void load(asp::fs::Path const& path) {
        auto f = frameFor(m_name);
        auto img = new CCImage();
        auto bytes = file::readBinary(path);
        if (f && bytes && img->initWithImageData(bytes.unwrap().data(), bytes.unwrap().size()) && img->getData()) {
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
            writeRegion(f, m_px);
            (void)file::writeBinary(savePath(m_name), m_px);
            Notification::create("Uploaded and saved")->show();
        } else Notification::create("Couldn't read that image")->show();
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
                m_color = i;
                if (auto old = m_mainLayer->getChildByID("picked")) old->removeFromParent();
                auto tag = pill(c, 90, 20, true);
                tag->setID("picked");
                tag->setPosition({75, 10});
                m_mainLayer->addChild(tag);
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
                    if (path && self->getParent()) self->load(*path);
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
    int m_skip = 0;
    std::string m_query;
    void search(std::string const& q) {
        m_list->removeAllChildren();
        int n = 0, seen = 0;
        for (auto [name, f] : CCDictionaryExt<std::string, CCSpriteFrame*>(frames())) {
            if (!q.empty() && string::toLower(name).find(string::toLower(q)) == std::string::npos) continue;
            if (seen++ < m_skip) continue;
            auto b = CCMenuItemExt::createSpriteExtra(pill(name, 270, 24, false),
                [name = std::string(name)](auto) { Editor::open(name); });
            b->setPosition({160, 170.f - n * 27});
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
        input->setCallback([this](std::string const& s) { m_query = s; m_skip = 0; search(s); });
        button(pill("Back", 70, 22, false), 90, 16, [this] { m_skip = std::max(0, m_skip - 6); search(m_query); });
        button(pill("Next", 70, 22, false), 230, 16, [this] { m_skip += 6; search(m_query); });
        input->hideBG();
        auto field = pill("", 250, 30, false);
        field->setPosition({35, 192});
        m_mainLayer->addChild(field);
        m_mainLayer->addChild(input);
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        search("");
        return true;
    }
public:
    static void open() {
        loadAllSheets();
        applySaved();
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
    {"clock","Clock",2}, {"session","Session Timer",2}, {"hits","Noclip Deaths",2}, {"accuracy","Noclip Accuracy",2}, {"jumps","Jump Count",2}, {"deaths","Session Deaths",2},
    {"rainbow2","Rainbow Trim",0},
    {"rainbow-wave","Rainbow Wave",1}, {"death-map","Death Map",1},
    {"r-restart","R to Restart",1},
};

static void botAction(int i);

class Cerium : public GlassPopup {
    CCMenu* m_page = nullptr;
    void page(int tab) {
        m_page->removeAllChildren();
        int n = 0;
        if (tab == 3) {
            char const* names[5] = {"Record Level", "Autobot Level", "Save Botting", "Start Botting", "Delete Botting"};
            bool lit[5] = {on("bot-record"), on("auto-bot"), false, on("bot-play"), false};
            for (int i = 0; i < 5; i++) {
                auto b = CCMenuItemExt::createSpriteExtra(pill(names[i], 250, 28, lit[i]),
                    [i](auto) { queueInMainThread([i] { botAction(i); }); });
                b->setPosition({235, 190.f - i * 36});
                m_page->addChild(b);
            }
        }
        for (auto const& h : HACKS) {
            if (h.tab != tab) continue;
            auto b = CCMenuItemExt::createSpriteExtra(pill(h.name, 130, 28, on(h.id)),
                [this, id = std::string(h.id), tab](auto) {
                    Mod::get()->setSavedValue<bool>(id, !on(id));
                    if (id == "auto-bot") { s_path.clear(); s_tries = 0; s_bestBot = 0; }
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
        char const* tabs[4] = {"Player", "Level", "HUD", "Bot"};
        for (int i = 0; i < 4; i++)
            button(pill(tabs[i], 70, 28, false), 50, 190 - i * 36, [this, i] { page(i); });
        button(pill("T-Edit", 70, 28, true), 50, 46, [] { Browser::open(); });
        auto face = pill(fmt::format("Speed {}x", speed()), 130, 26, false);
        auto text = static_cast<CCLabelBMFont*>(face->getChildByID("text"));
        button(face, 235, 16, [text] {
            float list[] = {.5f, .75f, 1, 1.25f, 1.5f, 2}, next = .5f;
            for (float v : list) if (v > speed()) { next = v; break; }
            Mod::get()->setSavedValue<float>("speed", next);
            if (cheating()) s_cheated = true;
            text->setString(fmt::format("Speed {}x", next).c_str());
        });
        page(0);
        return true;
    }
public:
    static inline Cerium* s_open = nullptr;
    ~Cerium() override { if (s_open == this) s_open = nullptr; }
    static void open() {
        if (s_open && s_open->getParent()) { s_open->removeFromParent(); return; }
        auto p = new Cerium();
        if (p->init()) { p->autorelease(); s_open = p; p->show(); } else delete p;
    }
};

// ---------- updater ----------
static async::TaskHolder<web::WebResponse> s_update;
static void checkUpdate() {
#ifdef GEODE_IS_WINDOWS
    static bool done = false;
    if (done) return;
    done = true;
    auto req = web::WebRequest();
    s_update.spawn(req.get("https://github.com/parkertripoli-wq/Cerium-Client-Download/raw/refs/heads/main/parker.cerium.geode"),
        [](web::WebResponse res) {
            if (!res.ok()) return;
            auto data = res.data();
            if (data.size() < 1000 || data[0] != 'P' || data[1] != 'K') return;
            auto path = Mod::get()->getPackagePath();
            auto old = file::readBinary(path);
            if (!old || old.unwrap() == data) return;
            if (file::writeBinary(path, data))
                Notification::create("Cerium updated. Restart the game.")->show();
        });
#endif
}

static auto macroPath(int id) { return Mod::get()->getSaveDir() / fmt::format("macro{}.bin", id); }

static void setMode(char const* mode) {
    for (auto k : {"bot-record", "auto-bot", "bot-play"})
        Mod::get()->setSavedValue<bool>(k, std::string(k) == mode);
}
static bool saveMacro(int id) {
    if (s_macro.empty()) return false;
    auto p = reinterpret_cast<uint8_t const*>(s_macro.data());
    Pixels bytes(p, p + s_macro.size() * sizeof(Ev));
    return (bool)file::writeBinary(macroPath(id), bytes);
}
static bool loadMacro(int id) {
    s_macro.clear();
    if (auto d = file::readBinary(macroPath(id))) {
        auto bytes = d.unwrap();
        s_macro.resize(bytes.size() / sizeof(Ev));
        memcpy(s_macro.data(), bytes.data(), s_macro.size() * sizeof(Ev));
    }
    return !s_macro.empty();
}
static void say(char const* text) { Notification::create(text)->show(); }

static void botAction(int i) {
    auto pl = PlayLayer::get();
    if (!pl) return say("Open a level first");
    int id = pl->m_level->m_levelID.value();
    if (i == 2) return say(saveMacro(id) ? "Saved for this level" : "Nothing to save");
    if (i == 4) {
        std::error_code ec;
        std::filesystem::remove(toStd(std::string(macroPath(id).string())), ec);
        s_macro.clear();
        setMode("");
        return say("Deleted for this level");
    }
    if (i == 3 && !loadMacro(id)) return say("No saved bot for this level");
    setMode(i == 0 ? "bot-record" : i == 1 ? "auto-bot" : "bot-play");
    if (i == 1) { s_path.clear(); s_tries = 0; s_bestBot = 0; s_gap = 4; }
    s_cheated = cheating();
    if (Cerium::s_open && Cerium::s_open->getParent()) Cerium::s_open->removeFromParent();
    auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0);
    if (pause) pause->onRestart(nullptr);
    else pl->resetLevel();
}

// ---------- hooks ----------
class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applySaved();
        checkUpdate();
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(CCMenuItemExt::createSpriteExtra(pill("Ce", 34, 34, true), [](auto) { Cerium::open(); }));
            menu->updateLayout();
        }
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
        if (auto menu = this->getChildByID("right-button-menu")) {
            menu->addChild(CCMenuItemExt::createSpriteExtra(pill("Ce", 30, 30, true), [](auto) { Cerium::open(); }));
            menu->updateLayout();
        }
    }
};

class $modify(CePlay, PlayLayer) {
    struct Fields { CCLabelBMFont* hud = nullptr; int hits = 0; bool hit = false, was = false; float hue = 0; int frames = 0, bad = 0; CCDrawNode* map = nullptr; CCLayerColor* flash = nullptr; CCDrawNode* panel = nullptr; std::vector<int> at; };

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
        m_fields->panel = rounded({100, 100}, 8, {.1f,.14f,.25f,.35f}, .6f, {1,1,1,.4f});
        this->addChild(m_fields->panel, 999);
        m_fields->flash = CCLayerColor::create({255, 40, 60, 0});
        this->addChild(m_fields->flash, 998);
        m_fields->map = CCDrawNode::create();
        m_objectLayer->addChild(m_fields->map, 10000);
        setMode("");
        loadMacro(level->m_levelID.value());
        return true;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        s_cheated = cheating();
        m_fields->hits = m_fields->frames = m_fields->bad = 0;
        m_fields->at.clear();
        s_step = s_jumps = 0;
        s_next = 0;
        if (on("bot-record") || on("auto-bot")) s_macro.clear();
        s_dec = 0; s_held = false; s_botDied = false;
        if (on("auto-bot")) { s_tries++; this->handleButton(false, 1, true); }
        if (m_player1) { m_player1->setVisible(true); m_player1->setOpacity(255); }
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("hide-attempts"));
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (f->hit && !f->was) {
            f->hits++;
            f->at.push_back(this->getCurrentPercent());
            if (on("hits")) {
                if (f->flash) { f->flash->stopAllActions(); f->flash->setOpacity(90); f->flash->runAction(CCFadeTo::create(.3f, 0)); }
                if (f->map && m_player1) f->map->drawDot(m_player1->getPosition(), 5, {1, .1f, .1f, .8f});
            }
        }
        f->frames++; if (f->hit) f->bad++;
        f->was = f->hit; f->hit = false;
        if (m_player1) {
            float h = s_time * 2;
            ccColor3B c = {(GLubyte)(127 + 127 * sinf(h)), (GLubyte)(127 + 127 * sinf(h + 2.1f)), (GLubyte)(127 + 127 * sinf(h + 4.2f))};
            if (on("rainbow2")) m_player1->setSecondColor(c);
            if (on("rainbow-wave") && m_player1->m_waveTrail) m_player1->m_waveTrail->setColor(c);
        }
        if (f->map) f->map->setVisible(on("death-map") || on("hits"));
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
        if (on("hits")) {
            s += fmt::format("Noclip Deaths {}\n", f->hits);
            for (size_t i = f->at.size() > 5 ? f->at.size() - 5 : 0; i < f->at.size(); i++)
                s += fmt::format("  died at {}%\n", f->at[i]);
        }
        if (on("auto-bot")) s += fmt::format("Auto Bot try {} best {:.1f}%\n", s_tries, s_bestBot);
        if (on("accuracy")) s += fmt::format("Accuracy {:.2f}%\n", 100.f * (1 - (float)f->bad / std::max(1, f->frames)));
        if (on("jumps")) s += fmt::format("Jumps {}\n", s_jumps);
        if (on("deaths")) s += fmt::format("Deaths {}\n", s_deaths);
        if (s_cheated) s += "Safe mode\n";
        if (f->hud) f->hud->setString(s.c_str());
        if (f->hud && f->panel) {
            f->panel->setVisible(!s.empty());
            auto sz = f->hud->getScaledContentSize();
            f->panel->setScaleX((sz.width + 10) / 100);
            f->panel->setScaleY((sz.height + 8) / 100);
            f->panel->setPosition({1, CCDirector::get()->getWinSize().height - 2 - sz.height - 8});
        }
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (on("auto-bot") && object != m_anticheatSpike) {
            if (!s_botDied) { s_botDied = true; s_bestBot = std::max(s_bestBot, (float)this->getCurrentPercent()); }
            return;
        }
        if (on("noclip") && object != m_anticheatSpike) { m_fields->hit = true; return; }
        if (object != m_anticheatSpike && player && !player->m_isDead) {
            s_deaths++;
            if (m_fields->map) m_fields->map->drawDot(player->getPosition(), 4, {1, .2f, .3f, .7f});
        }
        bool old = m_isTestMode;
        if (s_cheated) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = old;
    }
    void levelComplete() {
        bool old = m_isTestMode;
        if (s_cheated || cheating()) m_isTestMode = true;
        if (on("bot-record") || on("auto-bot")) saveMacro(m_level->m_levelID.value());
        PlayLayer::levelComplete();
        if (on("auto-bot")) {
            setMode("bot-play");  // the replay button now plays the solution
            say("Solved and saved. Press replay to watch.");
        }
        m_isTestMode = old;
    }
};

// first guess for the auto bot: press if a spike or wall is just ahead
static bool dangerAhead(PlayLayer* pl, PlayerObject* p, bool flying) {
    auto pos = p->getPosition();
    float up = p->m_isUpsideDown ? -1.f : 1.f;
    for (auto o : CCArrayExt<GameObject*>(pl->m_objects)) {
        float dx = o->getPositionX() - pos.x, dy = (o->getPositionY() - pos.y) * up;
        if (dx < 0 || dx > 90) continue;
        bool spike = o->m_objectType == GameObjectType::Hazard || o->m_objectType == GameObjectType::AnimatedHazard;
        bool wall = o->m_objectType == GameObjectType::Solid && dy > -12 && dy < 25;
        if (flying) { if ((spike || wall) && dy <= 0 && dy > -60) return true; }
        else if ((spike && dx > 25 && std::abs(dy) < 30) || (wall && dx > 30)) return true;
    }
    return false;
}

class $modify(PlayerObject) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && pl->m_player1 == this && !m_isDead && !s_botDied) {
            s_step++;
            if (on("auto-bot") && (s_step - 1) % s_gap == 0) {
                bool flying = m_isShip || m_isBird || m_isDart || m_isSwing || m_isRobot;
                bool choose = flying || m_isOnGround || (m_touchingRings && m_touchingRings->count() > 0);
                bool want = false;
                if (choose) {
                    if (s_dec >= s_path.size()) s_path.push_back(dangerAhead(pl, this, flying));
                    want = s_path[s_dec++] & 1;  // bit 2 = other choice already tried
                }
                if (want != s_held) {
                    s_held = want;
                    s_macro.push_back({s_step, want, 1, 1});
                    s_botPress = true;
                    pl->handleButton(want, 1, true);
                    s_botPress = false;
                }
            }
            while (!on("auto-bot") && on("bot-play") && s_next < s_macro.size() && s_macro[s_next].step <= s_step) {
                auto e = s_macro[s_next++];
                s_botPress = true;
                pl->handleButton(e.down, e.button, e.p1);
                s_botPress = false;
            }
        }
        PlayerObject::update(dt);
    }
    void playDeathEffect() { if (!on("no-death")) PlayerObject::playDeathEffect(); }
    void activateStreak() { if (!on("no-trail")) PlayerObject::activateStreak(); }
    bool pushButton(PlayerButton b) {
        if (b == PlayerButton::Jump) { s_clicks.push_back(s_time); s_jumps++; }
        return PlayerObject::pushButton(b);
    }
};
class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get() && on("bot-record") && !s_botPress && !on("bot-play"))
            s_macro.push_back({s_step, down, button, p1});
        GJBaseGameLayer::handleButton(down, button, p1);
    }
    void shakeCamera(float a, float b, float c) { if (!on("no-shake")) GJBaseGameLayer::shakeCamera(a, b, c); }
    void toggleFlipped(bool flip, bool instant) {
        GJBaseGameLayer::toggleFlipped(on("no-mirror") ? false : flip, instant);
    }
};
// Windows hotkeys, checked once per frame
static void pollKeys() {
#ifdef GEODE_IS_WINDOWS
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    bool focused = pid == GetCurrentProcessId();
    static bool tabWas = false, rWas = false;
    bool tab = focused && (GetAsyncKeyState(VK_TAB) & 0x8000);
    bool r = focused && (GetAsyncKeyState('R') & 0x8000);
    if (tab && !tabWas) Cerium::open();
    auto pl = PlayLayer::get();
    if (r && !rWas && on("r-restart") && pl && !pl->m_isPaused) pl->resetLevel();
    tabWas = tab;
    rWas = r;
#endif
}

class $modify(CCScheduler) {
    void update(float dt) {
        static float acc = 0; static int frameCount = 0;
        pollKeys();
        s_time += dt; acc += dt; frameCount++;
        if (acc >= .5f) { s_fps = frameCount / acc; acc = 0; frameCount = 0; }
        if (PlayLayer::get()) {
            if (cheating()) s_cheated = true;
            dt *= speed();
        }
        auto pl = PlayLayer::get();
        if (!pl || !on("auto-bot") || pl->m_isPaused) { CCScheduler::update(dt); return; }
        // run several game frames per drawn frame so the search is faster
        for (int i = 0; i < 8 && on("auto-bot") && PlayLayer::get() == pl; i++) {
            CCScheduler::update(1.f / 60);
            if (!s_botDied) continue;
            s_path.resize(std::min(s_path.size(), s_dec));
            while (!s_path.empty() && (s_path.back() & 2)) s_path.pop_back();
            if (s_path.empty() && s_gap > 1) s_gap /= 2;  // search again with finer timing
            else if (s_path.empty()) {
                Mod::get()->setSavedValue<bool>("auto-bot", false);
                Notification::create("Auto Bot couldn't solve this level")->show();
            } else s_path.back() = (s_path.back() ^ 1) | 2;
            pl->resetLevel();
        }
    }
};
