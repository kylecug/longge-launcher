// Drives the real Longge DS UI code (ui::, UiList, pages::, dialogs) with a
// scripted key sequence and records every frame as the DS would show it.
#include "common.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vector>
#include "gui/font/nitroFont2.h"
#include "Ui.h"
#include "UiList.h"
#include "UiDialogs.h"
#include "GbaPages.h"
using namespace ui;

// ------------------------------------------------------------ host side
static u16 sScreens[2][256 * 192];
static int sTopLevel = 16, sBottomLevel = 16, sOffset = 0;
static int sFrame = 0;
static FILE* sVideo;
struct Ev { int frame, len; u16 keys; int tx, ty; };
static std::vector<Ev> sScript;
struct Snd { int frame; const s8* data; int len; };
static std::vector<Snd> sSounds;
static int sMaxFrames = 60 * 60;

static const Ev* active()
{
    for (auto& e : sScript) if (sFrame >= e.frame && sFrame < e.frame + e.len) return &e;
    return nullptr;
}
u16 uiHost_keys() { const Ev* e = active(); return e && e->keys ? e->keys : 0; }
bool uiHost_touch(int& x, int& y) { const Ev* e = active(); if (e && !e->keys && e->tx >= 0) { x = e->tx; y = e->ty; return true; } return false; }
void uiHost_present(bool top, const u16* px) { memcpy(sScreens[top ? 0 : 1], px, sizeof(sScreens[0])); }
void uiHost_clock(int& h, int& m) { h = 19; m = 16 + sFrame / 3600; }
void uiHost_brightness(int level) { sTopLevel = sBottomLevel = level; }
void uiHost_bottomBrightness(int level) { sBottomLevel = level; }
void uiHost_bottomOffset(int x) { sOffset = x; }
void uiHost_sound(const s8* d, int len, int) { sSounds.push_back({ sFrame, d, len }); }

static void put(u8* rgb, u16 c, int level)
{
    int r = (c & 31) * level / 16, g = ((c >> 5) & 31) * level / 16, b = ((c >> 10) & 31) * level / 16;
    rgb[0] = r * 255 / 31; rgb[1] = g * 255 / 31; rgb[2] = b * 255 / 31;
}
// one frame: top screen, the hinge, bottom screen (with the slide and the pen)
void uiHost_waitFrame()
{
    static u8 img[256 * (192 * 2 + 12) * 3];
    u8* p = img;
    for (int i = 0; i < 256 * 192; i++, p += 3) put(p, sScreens[0][i], sTopLevel);
    for (int i = 0; i < 256 * 12; i++, p += 3) { p[0] = 40; p[1] = 40; p[2] = 44; }
    const Ev* e = active();
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++, p += 3)
        {
            int sx = x + sOffset;
            u16 c = sx >= 0 && sx < 256 ? sScreens[1][y * 256 + sx] : gTheme.bgBottom;
            put(p, c, sBottomLevel);
            if (e && !e->keys && e->tx >= 0)
            {
                int dx = x - e->tx, dy = y - e->ty, d = dx * dx + dy * dy;
                if (d <= 30) { p[0] = 255; p[1] = 255; p[2] = 255; if (d <= 12) { p[0] = 240; p[1] = 80; p[2] = 60; } }
            }
        }
    fwrite(img, 1, sizeof(img), sVideo);
    sFrame++;
    if (sFrame > sMaxFrames) { fprintf(stderr, "script ran too long\n"); exit(2); }
}

static nft2_header_t* loadFont(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "no font %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    nft2_header_t* font = (nft2_header_t*)memalign(32, n);
    fread(font, 1, n, f); fclose(f);
    nft2_unpack(font);
    return font;
}

// ------------------------------------------------------------ the script
static int sAt = 0; // the next event's frame
static void press(u16 k, int wait = 14, int len = 2) { sScript.push_back({ sAt, len, k, -1, -1 }); sAt += len + wait; }
static void hold(u16 k, int frames, int wait = 20) { sScript.push_back({ sAt, frames, k, -1, -1 }); sAt += frames + wait; }
static void tap(int x, int y, int wait = 20) { sScript.push_back({ sAt, 6, 0, x, y }); sAt += 6 + wait; }
static void pause(int frames) { sAt += frames; }
static bool done() { return sFrame > sAt; }

// ------------------------------------------------------------ the pages, as the program runs them
static const char* kGames[] = {
    "pokemon", "口袋妖怪 叶绿 Long V0.032.gba", "口袋妖怪 火红 Long V0.032.gba", "口袋妖怪 绿宝石 Long V0.032.gba",
    "Advance Wars 2.gba", "Castlevania - Aria of Sorrow.gba", "Fire Emblem.gba", "F-Zero Maximum Velocity.gba",
    "Golden Sun.gba", "Golden Sun - The Lost Age.gba", "Kirby - Nightmare in Dream Land.gba", "Mario Kart Super Circuit.gba",
    "Metroid Fusion.gba", "Metroid Zero Mission.gba", "Mother 3.gba", "Final Fantasy Tactics Advance.gba",
    "Super Mario Advance 4.gba", "Wario Land 4.gba", "Zelda - The Minish Cap.gba", "Tetris DX.gbc", "Pokemon Crystal.gbc" };
static const int kAll = sizeof(kGames) / sizeof(kGames[0]);
static const int kRecent[] = { 1, 12, 5, 18, 14 };
static bool sFav[kAll] = { false, true, false, false, false, false, false, false, false, false, false, false, true };
static int sTab = 0;

static int itemAt(int i)
{
    if (sTab == 0) return i;
    if (sTab == 1) return kRecent[i];
    int n = 0; for (int g = 0; g < kAll; g++) if (sFav[g] && n++ == i) return g;
    return 0;
}
static int count()
{
    if (sTab == 0) return kAll;
    if (sTab == 1) return 5;
    int n = 0; for (int g = 0; g < kAll; g++) n += sFav[g]; return n;
}
static const char* badgeOf(const char* n) { const char* e = strrchr(n, '.'); return e && !strcmp(e, ".gbc") ? "GBC" : nullptr; }
static void row(void*, int i, pages::Row& r)
{
    int g = itemAt(i);
    r.name = kGames[g];
    r.icon = g == 0 ? UiIcon::Folder : UiIcon::Game;
    r.badge = g == 0 ? nullptr : badgeOf(kGames[g]);
    r.star = sFav[g];
}

static void pickTop(UiList& list)
{
    int g = itemAt(list.Cursor());
    if (g == 0) { pages::DrawFolderTop(Top(), "pokemon", 3, "按 A 打开文件夹"); Invalidate(true); return; }
    static const char* titles[] = { "", "POKEMON LEAF", "POKEMON FIRE", "POKEMON EMER", "ADVANCEWARS2", "CASTLEVANIA3", "FIREEMBLEME",
        "F-ZERO", "Golden_Sun_A", "GOLDEN_SUN_B", "KIRBY&AMAZIN", "MARIOKART", "METROID4USA", "ZEROMISSIONE", "MOTHER3", "FFTA_USVER.",
        "SUPERMARIOA4", "WARIOLAND4", "GBAZELDA MC", "", "" };
    static const char* codes[] = { "", "BPGE", "BPRE", "BPEE", "AW2E", "A2CE", "AE7E", "AFZE", "AGSE", "AGFE", "B8KE", "AMKE", "AMTE",
        "BMXE", "A3UJ", "AFXE", "AX4E", "RWZE", "BZME", "", "" };
    static const char* sizes[] = { "", "16.0 M", "16.0 M", "16.0 M", "8.0 M", "8.0 M", "16.0 M", "4.0 M", "8.0 M", "16.0 M", "8.0 M",
        "8.0 M", "8.0 M", "8.0 M", "32.0 M", "16.0 M", "16.0 M", "8.0 M", "16.0 M", "1.0 M", "2.0 M" };
    pages::GameInfo info = {};
    info.name = kGames[g]; info.folder = "GBA 卡 › roms"; info.title = titles[g][0] ? titles[g] : nullptr;
    info.code = codes[g][0] ? codes[g] : nullptr; info.size = sizes[g]; info.shots = g == 1 ? 4 : g == 5 ? 2 : 0;
    info.favorite = sFav[g]; info.system = badgeOf(kGames[g]) ? "GBC" : "GBA";
    pages::DrawGameTop(Top(), info);
    Invalidate(true);
}

static void picker()
{
    UiList list; pages::ListView(list);
    sTab = 0; list.Reset(count(), 1);
    int tab16 = -1, topWait = 2; bool redraw = true;
    Transition(1);
    while (true)
    {
        bool moving = list.Animate() != 0;
        pages::ListCursor(list);
        int target = pages::TabX(3, sTab) << 4;
        if (tab16 < 0) tab16 = target;
        int next = Ease(tab16, target, 4); moving |= next != tab16; tab16 = next;
        if (moving || redraw || ToastShowing())
        {
            UiCanvas& c = Bottom();
            Background(c);
            const char* tabs[3] = { "全部", "最近", "收藏" };
            pages::TabBar(c, tabs, 3, sTab, tab16);
            char n[8]; snprintf(n, sizeof n, "%d", count());
            pages::PathLine(c, sTab == 0 ? "GBA 卡 › roms" : sTab == 1 ? "在 GBA 卡上最近玩过的" : "GBA 卡上的收藏", n, false);
            pages::ListModel m = { &list, row, nullptr, "这里没有游戏", nullptr, false };
            pages::DrawRows(c, m);
            bool dir = itemAt(list.Cursor()) == 0;
            Hint h[4]; int k = 0;
            h[k++] = { "B", "返回", 1, false, false };
            if (!dir) h[k++] = { "X", "收藏", 2, false, false };
            h[k++] = { "A", dir ? "打开" : "选定", 3, false, true };
            if (!dir) h[k++] = { "START", "启动", 4, true, true };
            HintBar(c, h, k);
            DrawToast(c);
            Invalidate(false);
            redraw = false;
        }
        if (topWait > 0 && --topWait == 0) pickTop(list);
        Frame();
        if (Pressed(ui::key::L) || Pressed(ui::key::R))
        {
            sTab = (sTab + (Pressed(ui::key::L) ? 2 : 1)) % 3;
            list.Reset(count(), 0);
            Play(Sfx::Tab); topWait = 4; redraw = true;
            continue;
        }
        if (Pressed(ui::key::B)) { Play(Sfx::Back); Transition(-1); return; }
        if (Pressed(ui::key::X))
        {
            int g = itemAt(list.Cursor());
            Busy("正在存收藏");
            for (int i = 0; i < 12; i++) Frame(); // the SD write
            EndPanel();
            sFav[g] = !sFav[g];
            Play(Sfx::Toggle);
            Toast(sFav[g] ? "已经加入收藏" : "已经从收藏去掉");
            redraw = true; topWait = 2;
            continue;
        }
        if (list.HandleInput() == UiList::MOVED) topWait = 8;
    }
}

struct Settings { bool bottom = true; int level = 2; bool border = true, info = true, backup = true, sounds = true; } S;

static void settings()
{
    pages::SettingsModel m = {};
    int x, y, w, h;
    pages::SettingRect(0, x, y, w, h); m.hy16 = y << 4;
    auto values = [&] { m.bottom = S.bottom; m.level = S.level; m.hasLevels = true; m.border = S.border; m.borderInfo = S.info;
        m.saveBackup = S.backup; m.sounds = S.sounds; m.gbaCard = true; };
    auto on = [&](int r) { switch (r) { case pages::SET_BORDER: return m.border; case pages::SET_BORDER_INFO: return m.border && m.borderInfo;
        case pages::SET_SAVE_BACKUP: return m.saveBackup; case pages::SET_SOUNDS: return m.sounds; } return false; };
    values();
    for (int r = 0; r < pages::SET_COUNT; r++) m.toggle16[r] = on(r) ? 16 : 0;
    m.seg16[0] = pages::SettingSegX(pages::SET_SCREEN, 1) << 4; m.seg16[1] = pages::SettingSegX(pages::SET_BRIGHTNESS, S.level) << 4;
    auto change = [&](int r, int how) {
        switch (r) {
            case pages::SET_SCREEN: S.bottom = how >= 10 ? how == 11 : how == 2 ? !S.bottom : how > 0; break;
            case pages::SET_BRIGHTNESS: { int l = how >= 10 ? how - 10 : how == 2 ? (S.level + 1) & 3 : S.level + how;
                if (l < 0 || l > 3) { Play(Sfx::Error); return; } S.level = l; break; }
            case pages::SET_BORDER: S.border = how == 2 ? !S.border : how > 0; break;
            case pages::SET_BORDER_INFO: if (!S.border) { Play(Sfx::Error); Toast("先把边框打开", true); return; }
                S.info = how == 2 ? !S.info : how > 0; break;
            case pages::SET_SAVE_BACKUP: S.backup = how == 2 ? !S.backup : how > 0; break;
            case pages::SET_SOUNDS: S.sounds = how == 2 ? !S.sounds : how > 0; break;
        }
        Play(r <= pages::SET_BRIGHTNESS ? Sfx::Move : Sfx::Toggle);
    };
    bool redraw = true, redrawTop = true;
    Transition(1);
    while (true)
    {
        values();
        bool moving = false;
        pages::SettingRect(m.focus, x, y, w, h);
        int n = Ease(m.hy16, y << 4, 3); moving |= n != m.hy16; m.hy16 = n;
        for (int r = 0; r < pages::SET_COUNT; r++) { n = Ease(m.toggle16[r], on(r) ? 16 : 0, 3); moving |= n != m.toggle16[r]; m.toggle16[r] = n; }
        int seg[2] = { pages::SettingSegX(pages::SET_SCREEN, m.bottom ? 1 : 0) << 4, pages::SettingSegX(pages::SET_BRIGHTNESS, m.level) << 4 };
        for (int i = 0; i < 2; i++) { n = Ease(m.seg16[i], seg[i], 3); moving |= n != m.seg16[i]; m.seg16[i] = n; }
        bool toast = ToastShowing();
        pages::SettingsCursor(m);
        if (moving || redraw || toast) { pages::DrawSettings(Bottom(), m); Invalidate(false); redraw = toast; }
        if (redrawTop) { pages::DrawSettingsTop(Top(), m); Invalidate(true); redrawTop = false; }
        Frame();
        const Input& in = In();
        if (in.penDown || in.penUp) redraw = true;
        if (Pressed(ui::key::B)) { Play(Sfx::Back); break; }
        int focus = m.focus;
        if (Repeat(ui::key::Up)) focus = (m.focus + pages::SET_COUNT - 1) % pages::SET_COUNT;
        else if (Repeat(ui::key::Down)) focus = (m.focus + 1) % pages::SET_COUNT;
        else if (Repeat(ui::key::Left) || Repeat(ui::key::Right)) { change(m.focus, Repeat(ui::key::Left) ? -1 : 1); redrawTop = true; }
        else if (Pressed(ui::key::A)) { change(m.focus, 2); redrawTop = true; }
        else if (in.penDown)
        {
            int r = pages::SettingHit(in.x, in.y);
            if (r >= 0)
            {
                focus = r;
                int sg = r <= pages::SET_BRIGHTNESS ? pages::SettingSegHit(r, in.x, in.y) : -1;
                if (sg >= 0) change(r, 10 + sg); else if (r > pages::SET_BRIGHTNESS) change(r, 2);
                m.focus = r; redrawTop = true;
            }
        }
        if (focus != m.focus) { m.focus = focus; Play(Sfx::Move); redrawTop = true; }
    }
    Transition(-1);
}

int main(int argc, char** argv)
{
    sVideo = fopen(argv[1], "wb");
    const char* dir = "arm9/data";
    char p[512];
    snprintf(p, sizeof p, "%s/NotoSansJP-Medium-10.nft2", dir); auto* body = loadFont(p);
    snprintf(p, sizeof p, "%s/NotoSansJP-Medium-11.nft2", dir); auto* title = loadFont(p);
    snprintf(p, sizeof p, "%s/NotoSansJP-Medium-7_5.nft2", dir); auto* small = loadFont(p);
    nft2_setFallbackFont(loadFont(argc > 3 ? argv[3] : "cjk.nft2"));
    Init(body, title, small, UiRgb(6, 22, 30), true);
    SetSounds(true);

    // the script: what my thumbs do
    pause(70);                                   // the fade in, a look
    press(ui::key::Down, 22); press(ui::key::Right, 18); press(ui::key::Right, 18); press(ui::key::Right, 22);
    press(ui::key::Left, 18); press(ui::key::Left, 18); press(ui::key::Left, 26);
    press(ui::key::A, 30);                             // open the game list
    press(ui::key::Down, 12); press(ui::key::Down, 12); press(ui::key::Down, 40);
    hold(ui::key::Down, 70, 40);                     // hold: repeat scrolling
    press(ui::key::Right, 40);                         // a page down
    press(ui::key::Up, 10); press(ui::key::Up, 40);
    press(ui::key::X, 110);                            // favourite
    press(ui::key::R, 50); press(ui::key::R, 60); press(ui::key::L, 30); press(ui::key::L, 40);
    press(ui::key::B, 30);                             // back home
    press(ui::key::Down, 16); press(ui::key::Right, 16); press(ui::key::Right, 22);
    press(ui::key::A, 40);                             // settings
    press(ui::key::Down, 26); press(ui::key::Left, 30); press(ui::key::Right, 30);
    press(ui::key::Down, 16); press(ui::key::A, 30); press(ui::key::A, 30);
    tap(150, 150, 40);                           // the pen on a row
    press(ui::key::Up, 12); press(ui::key::Up, 12); press(ui::key::Up, 12); press(ui::key::Up, 30);
    press(ui::key::B, 30);
    press(ui::key::Up, 20);
    press(ui::key::B, 50);                             // power off? 
    press(ui::key::B, 40);                             // no

    // the home page, as MainLoop runs it
    int focus = pages::HOME_PLAY, lastTile = pages::HOME_GAMES;
    int h16[4] = { -1, -1, -1, -1 };
    bool redraw = true, redrawTop = true;
    auto drawHome = [&] {
        pages::HomeModel m = {};
        m.game = "口袋妖怪 叶绿 Long V0.032.gba"; m.cart = "Longge SC v0.66"; m.canLaunch = true; m.gbaCard = true; m.powerOff = true;
        char quick[96]; snprintf(quick, sizeof quick, "%s · 亮度 %d · %s", S.bottom ? "下屏" : "上屏", S.level + 1, S.border ? "有边框" : "无边框");
        m.quick = quick; m.focus = focus;
        pages::DrawHome(Bottom(), m); Invalidate(false);
    };
    auto drawTop = [&] {
        pages::HomeTopModel t = {};
        char lv[16]; snprintf(lv, sizeof lv, "%d / 4", S.level + 1);
        t.date = "2026年12月14日 周一"; t.name = "龙哥"; t.model = "DS Lite"; t.cart = "Longge SC v0.66 · SD 卡正常";
        t.screen = S.bottom ? "下屏" : "上屏"; t.brightness = lv; t.border = S.border; t.focus = focus; t.gbaCard = true; t.version = "Longge DS 0.14";
        pages::DrawHomeTop(Top(), t); Invalidate(true);
    };
    { int x, y, w, hh; pages::HomeFocusRect(focus, x, y, w, hh); h16[0] = x << 4; h16[1] = y << 4; h16[2] = w << 4; h16[3] = hh << 4; }
    SetBrightness(0);
    drawHome(); drawTop(); Frame();
    FadeTo(16, 10);
    while (!done())
    {
        int x, y, w, hh;
        pages::HomeFocusRect(focus, x, y, w, hh);
        int target[4] = { x << 4, y << 4, w << 4, hh << 4 };
        bool moving = false;
        for (int i = 0; i < 4; i++) { int n = Ease(h16[i], target[i], 4); moving |= n != h16[i]; h16[i] = n; }
        SetCursor(Px(h16[0]), Px(h16[1]), Px(h16[2]), Px(h16[3]), pages::HomeCursorRadius(focus));
        if (redraw || ToastShowing() || ToastDirty()) { drawHome(); redraw = ToastShowing(); }
        if (redrawTop) { drawTop(); redrawTop = false; }
        Frame();
        int f = focus;
        if (Pressed(ui::key::B))
        {
            Play(Sfx::Back);
            if (Confirm("关机吗？", "设置会保存", "关机", "取消", true)) { FadeTo(0, 10); break; }
            redraw = true; continue;
        }
        if (Pressed(ui::key::A))
        {
            if (focus != pages::HOME_PLAY) Play(Sfx::Open);
            if (focus == pages::HOME_GAMES) picker(); else if (focus == pages::HOME_SETTINGS) settings();
            redraw = redrawTop = true; continue;
        }
        if (Repeat(ui::key::Down) && focus == pages::HOME_PLAY) f = lastTile;
        else if (Repeat(ui::key::Up) && focus != pages::HOME_PLAY) f = pages::HOME_PLAY;
        else if (Repeat(ui::key::Left) && focus > pages::HOME_GAMES) f = focus - 1;
        else if (Repeat(ui::key::Right) && focus != pages::HOME_PLAY && focus < pages::HOME_TOOLS) f = focus + 1;
        if (f != focus) { focus = f; if (f != pages::HOME_PLAY) lastTile = f; Play(Sfx::Move); redraw = redrawTop = true; }
    }
    for (int i = 0; i < 20; i++) Frame();
    fclose(sVideo);

    // the sounds, as one track at 16384 Hz (60 frames a second)
    FILE* a = fopen(argv[2], "wb");
    int samples = sFrame * 16384 / 60;
    std::vector<int> mix(samples, 0);
    for (auto& s : sSounds) { int at = s.frame * 16384 / 60; for (int i = 0; i < s.len && at + i < samples; i++) mix[at + i] += s.data[i]; }
    for (int i = 0; i < samples; i++) { int v = mix[i] * 200; s16 o = v > 32767 ? 32767 : v < -32767 ? -32767 : v; fwrite(&o, 2, 1, a); }
    fclose(a);
    fprintf(stderr, "%d frames, %zu sounds\n", sFrame, sSounds.size());
    return 0;
}
