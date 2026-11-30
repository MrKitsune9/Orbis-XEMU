/*
 * Orbis XEMU: the game library - the first screen at start (Settings: boot_launcher) and the quick
 * menu's "Games". A list with the box art of the picked game beside it, in the look of ps4-theme.h. The Xbox waits stopped (QEMU's -S) until a game is picked; then the disc goes in
 * and it starts (xemu-ps4.c ps4_launch_game), so the BIOS boots straight into the game.
 *
 * Each game in /data/xemu/games (.iso: redump images or XISO) is read for its default.xbe: the title
 * name and ID from the certificate, and the title image the Xbox dashboard shows (the "$$XTIMAGE"
 * section, an XPR texture: DXT1/3/5 or 32-bit). A picture of the user's own in /data/xemu/covers
 * (<iso name>.png or .jpg: box art) wins. Results are cached in /data/xemu/covers/cache.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "ps4-frontend.h"
#include "ps4-settings.h"
#include "ps4-theme.h"
#include "ui/xemu-settings.h"

#include "imgui.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO_SUPPORT_EXCEPT_FILE
#include "ui/thirdparty/stb_image/stb_image.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <orbis/Pad.h>

namespace
{
constexpr const char *kGames = "/data/xemu/games";
constexpr const char *kCovers = "/data/xemu/covers";
constexpr const char *kCache = "/data/xemu/covers/cache";

struct Game
{
    std::string path, file, stem, title, titleId;
    uint32_t titleIdRaw = 0;        // the certificate's title ID (the translated code's name)
    std::vector<uint8_t> rgba;      // the cover, until it is a texture
    int w = 0, h = 0;
    ImTextureID tex = 0;
    bool userCover = false;
};

std::mutex sLock;
std::vector<Game> sGames;           // guarded by sLock while the scan runs
std::atomic<bool> sScanning { false };
std::atomic<bool> sScanned { false };
int sSel = 0;                       // the picked game; sGames.size() is the "Settings" row
const char *sPick = nullptr;        // the game to start (ps4_hud_update takes it)
std::string sPickPath;
bool sOpenedInGame = false;         // opened from the quick menu over a running game

uint32_t rd32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

uint16_t rd16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}

bool ReadAt(int fd, uint64_t off, void *buf, size_t len)
{
    return pread(fd, buf, len, (off_t)off) == (ssize_t)len;
}

// --- XDVDFS: the game partition and a file in its root ----------------------------------------

// The partition's offset: 0 for an XISO, else the redump layouts (XGD1, XGD2, XGD3)
bool FindPartition(int fd, uint64_t *base)
{
    static const uint64_t offsets[] = { 0, 0x18300000ull, 0xFD90000ull, 0x2080000ull };
    for (uint64_t o : offsets) {
        char magic[20];
        if (ReadAt(fd, o + 0x10000, magic, sizeof(magic)) && memcmp(magic, "MICROSOFT*XBOX*MEDIA", 20) == 0) {
            *base = o;
            return true;
        }
    }
    return false;
}

// The directory is a binary tree of entries: left/right child offsets (in 4-byte units, 0 none),
// start sector, size, attributes, name length, name
bool FindInDir(const std::vector<uint8_t> &dir, size_t off, const char *name, uint32_t *sector,
               uint32_t *size, int depth)
{
    if (depth > 64 || off + 14 > dir.size()) {
        return false;
    }
    const uint8_t *e = dir.data() + off;
    const uint16_t left = rd16(e), right = rd16(e + 2);
    if (left == 0xFFFF) {
        return false;
    }
    const uint8_t len = e[13];
    if (off + 14 + len <= dir.size() && len == strlen(name) && strncasecmp((const char *)e + 14, name, len) == 0) {
        *sector = rd32(e + 4);
        *size = rd32(e + 8);
        return true;
    }
    return (left && FindInDir(dir, left * 4u, name, sector, size, depth + 1)) ||
           (right && FindInDir(dir, right * 4u, name, sector, size, depth + 1));
}

// --- XPR textures (the XBE's title image) ---------------------------------------------------------

void Rgb565(uint16_t c, uint8_t *o)
{
    o[0] = ((c >> 11) & 31) * 255 / 31;
    o[1] = ((c >> 5) & 63) * 255 / 63;
    o[2] = (c & 31) * 255 / 31;
}

// One 4x4 colour block of DXT1 (with its 1-bit alpha) or of DXT3/5 (always four colours)
void DxtColour(const uint8_t *b, bool dxt1, uint8_t out[16][4])
{
    const uint16_t c0 = rd16(b), c1 = rd16(b + 2);
    uint8_t pal[4][4] = {};
    Rgb565(c0, pal[0]);
    Rgb565(c1, pal[1]);
    pal[0][3] = pal[1][3] = 255;
    for (int i = 0; i < 3; i++) {
        if (!dxt1 || c0 > c1) {
            pal[2][i] = (2 * pal[0][i] + pal[1][i]) / 3;
            pal[3][i] = (pal[0][i] + 2 * pal[1][i]) / 3;
        } else {
            pal[2][i] = (pal[0][i] + pal[1][i]) / 2;
            pal[3][i] = 0;
        }
    }
    pal[2][3] = 255;
    pal[3][3] = (!dxt1 || c0 > c1) ? 255 : 0;
    const uint32_t idx = rd32(b + 4);
    for (int p = 0; p < 16; p++) {
        memcpy(out[p], pal[(idx >> (2 * p)) & 3], 4);
    }
}

void DxtAlpha5(const uint8_t *b, uint8_t out[16][4])
{
    uint8_t a[8] = { b[0], b[1] };
    if (a[0] > a[1]) {
        for (int i = 1; i < 7; i++) {
            a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
        }
    } else {
        for (int i = 1; i < 5; i++) {
            a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5;
        }
        a[6] = 0;
        a[7] = 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) {
        bits |= (uint64_t)b[2 + i] << (8 * i);
    }
    for (int p = 0; p < 16; p++) {
        out[p][3] = a[(bits >> (3 * p)) & 7];
    }
}

// The NV2A's swizzle (Morton order; the larger side's remaining bits follow): texel index of x, y
uint32_t Swizzle(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t out = 0, bit = 0;
    for (uint32_t m = 1; m < w || m < h; m <<= 1) {
        if (m < w) {
            out |= ((x & m) ? 1u : 0u) << bit++;
        }
        if (m < h) {
            out |= ((y & m) ? 1u : 0u) << bit++;
        }
    }
    return out;
}

bool DecodeXpr(const uint8_t *x, size_t n, Game &g)
{
    if (n < 32 || memcmp(x, "XPR0", 4) != 0) {
        return false;
    }
    const uint32_t hdr = rd32(x + 8);
    const uint32_t data = rd32(x + 16), format = rd32(x + 24), size = rd32(x + 28);
    const uint32_t fmt = (format >> 8) & 0xff;
    int w, h;
    if (size) {
        w = (size & 0xfff) + 1;
        h = ((size >> 12) & 0xfff) + 1;
    } else {
        w = 1 << ((format >> 20) & 0xf);
        h = 1 << ((format >> 24) & 0xf);
    }
    if (w > 1024 || h > 1024 || (uint64_t)hdr + data >= n) {
        return false;
    }
    const uint8_t *px = x + hdr + data;
    const size_t avail = n - hdr - data;
    std::vector<uint8_t> out((size_t)w * h * 4);
    switch (fmt) {
    case 0x0C: case 0x0E: case 0x0F: {   // DXT1, DXT2/3, DXT4/5
        const size_t blockBytes = fmt == 0x0C ? 8 : 16;
        if (avail < (size_t)(w / 4) * (h / 4) * blockBytes) {
            return false;
        }
        for (int by = 0; by < h / 4; by++) {
            for (int bx = 0; bx < w / 4; bx++) {
                const uint8_t *b = px + ((size_t)by * (w / 4) + bx) * blockBytes;
                uint8_t texel[16][4];
                if (fmt == 0x0C) {
                    DxtColour(b, true, texel);
                } else {
                    DxtColour(b + 8, false, texel);
                    if (fmt == 0x0E) {
                        for (int p = 0; p < 16; p++) {
                            texel[p][3] = ((b[p / 2] >> (4 * (p & 1))) & 15) * 17;
                        }
                    } else {
                        DxtAlpha5(b, texel);
                    }
                }
                for (int p = 0; p < 16; p++) {
                    memcpy(&out[(((size_t)by * 4 + p / 4) * w + bx * 4 + p % 4) * 4], texel[p], 4);
                }
            }
        }
        break;
    }
    case 0x06: case 0x07: case 0x12: case 0x1E: {   // A8R8G8B8 / X8R8G8B8, swizzled or linear
        if (avail < (size_t)w * h * 4) {
            return false;
        }
        const bool linear = fmt >= 0x10;
        for (int y = 0; y < h; y++) {
            for (int xx = 0; xx < w; xx++) {
                const uint8_t *s = px + (size_t)(linear ? y * w + xx : Swizzle(xx, y, w, h)) * 4;
                uint8_t *d = &out[((size_t)y * w + xx) * 4];
                d[0] = s[2];
                d[1] = s[1];
                d[2] = s[0];
                d[3] = (fmt == 0x07 || fmt == 0x1E) ? 255 : s[3];
            }
        }
        break;
    }
    default:
        return false;
    }
    g.rgba.swap(out);
    g.w = w;
    g.h = h;
    return true;
}

// --- default.xbe: title, title ID, title image ---------------------------------------------------

void ReadXbe(int fd, uint64_t xbeOff, uint32_t xbeSize, Game &g)
{
    std::vector<uint8_t> head(std::min<uint32_t>(xbeSize, 0x10000));
    if (head.size() < 0x180 || !ReadAt(fd, xbeOff, head.data(), head.size()) || memcmp(head.data(), "XBEH", 4) != 0) {
        return;
    }
    const uint32_t base = rd32(&head[0x104]);
    const uint32_t certAddr = rd32(&head[0x118]);
    const uint32_t numSections = rd32(&head[0x11C]);
    const uint32_t secAddr = rd32(&head[0x120]);
    const uint32_t cert = certAddr - base;
    if (cert + 0x5C <= head.size()) {
        char tid[16];
        const uint32_t id = rd32(&head[cert + 8]);
        g.titleIdRaw = id;
        snprintf(tid, sizeof(tid), "%c%c-%03u", (char)(id >> 24), (char)((id >> 16) & 0xff), id & 0xffff);
        g.titleId = tid;
        std::string name;
        for (int i = 0; i < 40; i++) {
            const uint16_t c = rd16(&head[cert + 0xC + i * 2]);
            if (c == 0) {
                break;
            }
            if (c < 0x80) {
                name += (char)c;
            } else if (c < 0x800) {
                name += (char)(0xC0 | (c >> 6));
                name += (char)(0x80 | (c & 0x3F));
            } else {
                name += (char)(0xE0 | (c >> 12));
                name += (char)(0x80 | ((c >> 6) & 0x3F));
                name += (char)(0x80 | (c & 0x3F));
            }
        }
        if (!name.empty()) {
            g.title = name;
        }
    }
    const uint32_t sec = secAddr - base;
    for (uint32_t i = 0; i < numSections && i < 128 && sec + (i + 1) * 0x38 <= head.size(); i++) {
        const uint8_t *s = &head[sec + i * 0x38];
        const uint32_t raw = rd32(s + 0xC), rawSize = rd32(s + 0x10), nameAddr = rd32(s + 0x14);
        const uint32_t nameOff = nameAddr - base;
        if (nameOff + 10 > head.size() || memcmp(&head[nameOff], "$$XTIMAGE", 10) != 0) {
            continue;
        }
        if (rawSize == 0 || rawSize > (4u << 20) || (uint64_t)raw + rawSize > xbeSize) {
            return;
        }
        std::vector<uint8_t> img(rawSize);
        if (ReadAt(fd, xbeOff + raw, img.data(), rawSize)) {
            DecodeXpr(img.data(), img.size(), g);
        }
        return;
    }
}

void ReadIso(Game &g)
{
    const int fd = open(g.path.c_str(), O_RDONLY);
    if (fd < 0) {
        return;
    }
    uint64_t base;
    uint8_t vd[28];
    if (FindPartition(fd, &base) && ReadAt(fd, base + 0x10000, vd, sizeof(vd))) {
        const uint32_t rootSector = rd32(vd + 20), rootSize = rd32(vd + 24);
        std::vector<uint8_t> dir(std::min<uint32_t>(rootSize, 1u << 20));
        uint32_t sector, size;
        if (!dir.empty() && ReadAt(fd, base + (uint64_t)rootSector * 2048, dir.data(), dir.size()) &&
            FindInDir(dir, 0, "default.xbe", &sector, &size, 0)) {
            ReadXbe(fd, base + (uint64_t)sector * 2048, size, g);
        }
    }
    close(fd);
}

// --- the cache: title, ID and the cover's pixels, valid for the ISO's size and time ---------------

std::string CachePath(const Game &g)
{
    return std::string(kCache) + "/" + g.stem + ".bin";
}

bool LoadCache(Game &g, const struct stat &st)
{
    FILE *f = fopen(CachePath(g).c_str(), "rb");
    if (!f) {
        return false;
    }
    uint32_t h[8];
    bool ok = fread(h, sizeof(h), 1, f) == 1 && h[0] == 0x31564358 /* XCV1 */ &&
              h[1] == (uint32_t)st.st_size && h[2] == (uint32_t)(st.st_size >> 32) &&
              h[3] == (uint32_t)st.st_mtime && h[6] < 256 && h[7] < 32 && h[4] <= 1024 && h[5] <= 1024;
    if (ok) {
        std::string title(h[6], '\0'), tid(h[7], '\0');
        ok = (h[6] == 0 || fread(&title[0], h[6], 1, f) == 1) && (h[7] == 0 || fread(&tid[0], h[7], 1, f) == 1);
        g.w = h[4];
        g.h = h[5];
        g.rgba.resize((size_t)g.w * g.h * 4);
        ok = ok && (g.rgba.empty() || fread(g.rgba.data(), g.rgba.size(), 1, f) == 1);
        if (ok) {
            if (!title.empty()) {
                g.title = title;
            }
            g.titleId = tid;
        }
    }
    fclose(f);
    if (!ok) {
        g.rgba.clear();
        g.w = g.h = 0;
    }
    return ok;
}

void SaveCache(const Game &g, const struct stat &st)
{
    mkdir(kCovers, 0777);
    mkdir(kCache, 0777);
    FILE *f = fopen(CachePath(g).c_str(), "wb");
    if (!f) {
        return;
    }
    const uint32_t h[8] = { 0x31564358, (uint32_t)st.st_size, (uint32_t)(st.st_size >> 32), (uint32_t)st.st_mtime,
                            (uint32_t)g.w, (uint32_t)g.h, (uint32_t)std::min<size_t>(g.title.size(), 255),
                            (uint32_t)std::min<size_t>(g.titleId.size(), 31) };
    fwrite(h, sizeof(h), 1, f);
    fwrite(g.title.data(), h[6], 1, f);
    fwrite(g.titleId.data(), h[7], 1, f);
    if (!g.rgba.empty()) {
        fwrite(g.rgba.data(), g.rgba.size(), 1, f);
    }
    fclose(f);
}

// The user's box art: /data/xemu/covers/<iso name>.png / .jpg
bool LoadUserCover(Game &g)
{
    static const char *const exts[] = { ".png", ".jpg", ".jpeg", ".PNG", ".JPG" };
    for (const char *e : exts) {
        const std::string p = std::string(kCovers) + "/" + g.stem + e;
        int w, h, n;
        stbi_uc *px = stbi_load(p.c_str(), &w, &h, &n, 4);
        if (px) {
            // large pictures shrink to at most 512 a side (point sampling: it is only a cover)
            int tw = w, th = h;
            while (tw > 512 || th > 512) {
                tw /= 2;
                th /= 2;
            }
            g.rgba.resize((size_t)tw * th * 4);
            for (int y = 0; y < th; y++) {
                for (int x = 0; x < tw; x++) {
                    memcpy(&g.rgba[((size_t)y * tw + x) * 4], px + ((size_t)(y * h / th) * w + x * w / tw) * 4, 4);
                }
            }
            g.w = tw;
            g.h = th;
            g.userCover = true;
            stbi_image_free(px);
            return true;
        }
    }
    return false;
}

void ScanGames()
{
    std::vector<std::string> files;
    if (DIR *d = opendir(kGames)) {
        while (dirent *e = readdir(d)) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot && (strcasecmp(dot, ".iso") == 0 || strcasecmp(dot, ".xiso") == 0)) {
                files.emplace_back(e->d_name);
            }
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end(), [](const std::string &a, const std::string &b) {
        return strcasecmp(a.c_str(), b.c_str()) < 0;
    });
    for (const std::string &f : files) {
        Game g;
        g.file = f;
        g.path = std::string(kGames) + "/" + f;
        g.stem = f.substr(0, f.rfind('.'));
        g.title = g.stem;
        struct stat st;
        if (stat(g.path.c_str(), &st) == 0) {
            if (!LoadCache(g, st)) {
                ReadIso(g);
                SaveCache(g, st);
            }
        }
        Game user = g;
        if (LoadUserCover(user)) {
            g.rgba.swap(user.rgba);
            g.w = user.w;
            g.h = user.h;
            g.userCover = true;
        }
        std::lock_guard<std::mutex> lock(sLock);
        sGames.push_back(std::move(g));
    }
}

void StartScan()
{
    if (sScanning.exchange(true)) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(sLock);
        sGames.clear();
    }
    sScanned = false;
    std::thread([] {
        ScanGames();
        sScanned = true;
        sScanning = false;
    }).detach();
}

// --- drawing ---------------------------------------------------------------------------------

constexpr ImU32 kLime = IM_COL32(155, 240, 11, 255);

void DrawCard(ImDrawList *dl, const Game &g, ImVec2 center, float scale, bool selected)
{
    const float cw = 300.0f * scale, ch = 420.0f * scale;
    const ImVec2 a(center.x - cw / 2, center.y - ch / 2), b(center.x + cw / 2, center.y + ch / 2);
    if (selected) {
        for (int i = 6; i >= 1; i--) {
            dl->AddRect(ImVec2(a.x - i * 3, a.y - i * 3), ImVec2(b.x + i * 3, b.y + i * 3),
                        IM_COL32(155, 240, 11, 18 * (7 - i)), 18.0f + i * 3, 0, 3.0f);
        }
    }
    dl->AddRectFilledMultiColor(a, b, IM_COL32(28, 34, 30, 255), IM_COL32(28, 34, 30, 255),
                                IM_COL32(10, 14, 11, 255), IM_COL32(10, 14, 11, 255));
    if (g.tex) {
        // the picture as large as fits the card, its own aspect ratio
        const float pad = 12.0f * scale;
        const float aw = cw - 2 * pad, ah = ch - 2 * pad;
        const float s = std::min(aw / g.w, ah / g.h);
        const float iw = g.w * s, ih = g.h * s;
        const ImVec2 ia(center.x - iw / 2, center.y - ih / 2);
        dl->AddImageRounded(g.tex, ia, ImVec2(ia.x + iw, ia.y + ih), ImVec2(0, 0), ImVec2(1, 1),
                            IM_COL32_WHITE, 10.0f * scale);
    } else {
        // no picture: the title on the card
        ImFont *f = ps4_font_title ? ps4_font_title : ImGui::GetFont();
        const float fs = f->FontSize * 0.6f * scale;
        dl->AddText(f, fs, ImVec2(a.x + 20 * scale, center.y - fs), IM_COL32(220, 230, 220, 255), g.title.c_str(),
                    nullptr, cw - 40 * scale);
    }
    dl->AddRect(a, b, selected ? kLime : IM_COL32(60, 70, 62, 255), 14.0f * scale, 0, selected ? 4.0f : 2.0f);
    if (!selected) {
        dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 110), 14.0f * scale);
    }
}

void HandleInput(int count)
{
    if (ps4_menu_open) {
        return;     // the settings (L3+R3, Options) are over the library and take the buttons
    }
    const uint32_t btn = ps4_pad_menu_pressed();
    const int rows = count + 1;     // the games, then "Settings"
    if (btn & ORBIS_PAD_BUTTON_UP) {
        sSel = (sSel + rows - 1) % rows;
    }
    if (btn & ORBIS_PAD_BUTTON_DOWN) {
        sSel = (sSel + 1) % rows;
    }
    if (btn & ORBIS_PAD_BUTTON_L1) {
        sSel = std::max(0, sSel - 10);
    }
    if (btn & ORBIS_PAD_BUTTON_R1) {
        sSel = std::min(rows - 1, sSel + 10);
    }
    if (btn & ORBIS_PAD_BUTTON_CROSS) {
        if (sSel < count) {
            std::lock_guard<std::mutex> lock(sLock);
            sPickPath = sGames[sSel].path;
            sPick = sPickPath.c_str();
            ps4_launcher_active = false;
        } else {
            ps4_menu_open = true;       // the "Settings" row
        }
    }
    if (btn & ORBIS_PAD_BUTTON_TRIANGLE) {
        // rescan (and re-read every game: the cache is only skipped for changed files)
        StartScan();
    }
    if ((btn & ORBIS_PAD_BUTTON_CIRCLE) && sOpenedInGame) {
        ps4_launcher_active = false;    // back to the game
        ps4_pause_emulation(false);
    }
    if (btn & ORBIS_PAD_BUTTON_OPTIONS) {
        ps4_menu_open = true;           // settings
    }
}
} // namespace

bool ps4_launcher_active;

void ps4_launcher_open(void)
{
    sOpenedInGame = ps4_emulation_started;
    ps4_launcher_active = true;
    if (!sScanned && !sScanning) {
        StartScan();
    }
}

const char *ps4_launcher_take_pick(void)
{
    const char *p = sPick;
    sPick = nullptr;
    return p;
}

bool ps4_launcher_draw(void)
{
    if (!ps4_launcher_active) {
        return false;
    }
    namespace T = ps4theme;
    std::lock_guard<std::mutex> lock(sLock);
    // covers to textures, a few a frame
    int uploads = 0;
    for (Game &g : sGames) {
        if (!g.tex && !g.rgba.empty() && uploads < 3) {
            g.tex = (ImTextureID)ps4_present_texture(g.rgba.data(), g.w, g.h);
            std::vector<uint8_t>().swap(g.rgba);
            uploads++;
        }
    }
    sLock.unlock();
    HandleInput((int)sGames.size());
    sLock.lock();
    // after the input: a refresh empties the list
    const int count = (int)sGames.size();
    sSel = std::max(0, std::min(sSel, count));

    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = T::Scale(screen);
    const float left = 120.0f * s, top = 230.0f * s, rowH = 56.0f * s, listW = 900.0f * s;
    const int rows = std::max(1, (int)((screen.y - 180.0f * s - top) / rowH));
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    T::Backdrop(dl, screen, false);
    char sub[96];
    snprintf(sub, sizeof(sub), sScanning ? "Reading games...  %d" : "Choose a game  -  %d found", count);
    T::Header(dl, screen, sub, left);

    // the list: the games, then Settings
    const int total = count + 1;
    const int first = std::max(0, std::min(sSel - rows / 2, total - rows));
    for (int i = first; i < total && i < first + rows; i++) {
        const float y = top + (i - first) * rowH;
        if (i < count) {
            T::Row(dl, left, y, listW, rowH, sGames[i].title, "", sGames[i].titleId, i == sSel, T::kDim);
        } else {
            T::Row(dl, left, y, listW, rowH, "Settings", "", "Options", i == sSel, T::kDim);
        }
    }
    if (count > 0) {
        char pos[48];
        snprintf(pos, sizeof(pos), "%d / %d", std::min(sSel + 1, count), count);
        dl->AddText(T::SmallFont(), T::SmallSize(),
                    ImVec2(left + listW - T::TextWidth(T::SmallFont(), T::SmallSize(), pos), screen.y - 190.0f * s),
                    T::kDim, pos);
    }

    // right: the picked game's box art and name; the settings' logo; or how to add games
    const float px = 1100.0f * s, pw = screen.x - left - px;
    const float cx = px + pw * 0.5f;
    ImFont *big = T::BigFont();
    ImFont *small = T::SmallFont();
    const float bs = T::BigSize() * 0.7f;
    if (sSel < count) {
        const Game &g = sGames[sSel];
        DrawCard(dl, g, ImVec2(cx, 500.0f * s), 1.25f * s, true);
        const std::string title = T::Fit(big, bs, g.title, pw);
        dl->AddText(big, bs, ImVec2(cx - T::TextWidth(big, bs, title.c_str()) * 0.5f, 785.0f * s), T::kText,
                    title.c_str());
        const std::string sub2 = T::Fit(small, T::SmallSize(), g.titleId.empty() ? g.file : g.titleId + "   " + g.file, pw);
        dl->AddText(small, T::SmallSize(), ImVec2(cx - T::TextWidth(small, T::SmallSize(), sub2.c_str()) * 0.5f, 835.0f * s),
                    T::kDim, sub2.c_str());
    } else if (count > 0 || sScanning) {
        T::Logo(dl, ImVec2(cx, 480.0f * s), 120.0f * s);
        const char *t = "Settings";
        dl->AddText(big, bs, ImVec2(cx - T::TextWidth(big, bs, t) * 0.5f, 650.0f * s), T::kText, t);
        const char *d = "Picture, audio, performance and system";
        dl->AddText(small, T::SmallSize(), ImVec2(cx - T::TextWidth(small, T::SmallSize(), d) * 0.5f, 705.0f * s),
                    T::kDim, d);
    } else {
        T::Logo(dl, ImVec2(cx, 400.0f * s), 90.0f * s);
        static const char *const help[] = {
            "No games found.", "",
            "Copy your Xbox games (.iso) to:", "    /data/xemu/games", "",
            "Box art (optional, .png / .jpg), named like the game:", "    /data/xemu/covers",
        };
        float y = 540.0f * s;
        for (const char *line : help) {
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(px, y), line[0] == 'N' ? T::kText : T::kDim, line);
            y += ImGui::GetFontSize() * 1.35f;
        }
    }
    T::Footer(dl, screen, left,
              sOpenedInGame
                  ? "Cross  Play        Circle  Back to the game        Triangle  Refresh        Options  Settings"
                  : "Cross  Play        Up / Down  Choose        L1 / R1  Page        Triangle  Refresh        Options  Settings");
    return true;
}

/* the game's title ID for the translated code (xemu-ps4.c ps4_launch_game) */
extern "C" uint32_t ps4_iso_title_id(const char *path)
{
    Game g;
    g.path = path;
    ReadIso(g);
    return g.titleIdRaw;
}
