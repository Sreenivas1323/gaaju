// showcase.cpp — renders the pictures on the Gaaju website. `make showcase`.
//
// Every frame goes through the same kernel the plugin runs in Resolve (the Metal path), so
// the site shows what the plugin does and not a mock-up. Two scenes: a street of point lights
// at night, defocused through each character lens, and a test chart for the measured geometry.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/LensKernel.h"
#include "../src/Mixer.h"
#include "../src/Profiles.h"

int GaajuRunMetalTest(const lc::LCParams& p_Params, const float* p_In, float* p_Out, double* p_GpuMs);

static const int W = 3840, H = 2160;

static uint32_t s_Seed = 20261214u;
static float rnd() { s_Seed = s_Seed * 1664525u + 1013904223u; return (float)(s_Seed >> 8) / 16777216.0f; }
static float rnd(float lo, float hi) { return lo + (hi - lo) * rnd(); }

struct Rgb { float r, g, b; };
static const Rgb kTungsten = {1.00f, 0.62f, 0.28f}, kSodium = {1.00f, 0.48f, 0.12f}, kWarmWhite = {1.00f, 0.84f, 0.62f},
                 kCoolWhite = {0.80f, 0.90f, 1.00f}, kRed = {1.00f, 0.10f, 0.06f}, kGreen = {0.16f, 1.00f, 0.52f},
                 kAmber = {1.00f, 0.55f, 0.05f}, kMagenta = {1.00f, 0.16f, 0.60f}, kCyan = {0.12f, 0.80f, 1.00f},
                 kBlue = {0.20f, 0.36f, 1.00f};

struct Light { float x, y, power; Rgb c; };

// A street at night, looking down the road: lamps and shop signs running to a vanishing point,
// traffic, and two strings of bulbs overhead that reach into the corners. (x, y) run 0..1 from
// the top left; power 1 is an ordinary street lamp.
static std::vector<Light> streetLights()
{
    std::vector<Light> L;
    const float vx = 0.53f, vy = 0.56f;   // vanishing point
    auto toward = [&](float x0, float y0, float s, float* x, float* y) { *x = vx + (x0 - vx) * s; *y = vy + (y0 - vy) * s; };

    // Street lamps, both sides
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < 7; i++)
        {
            float s = 1.0f / (1.0f + 0.48f * i), x, y;
            toward(side ? 1.07f : -0.06f, 0.04f, s, &x, &y);
            L.push_back({x + rnd(-0.006f, 0.006f), y + rnd(-0.006f, 0.006f), (0.35f + 0.95f * s * s) * rnd(0.8f, 1.2f), i % 3 == 2 ? kWarmWhite : kSodium});
        }

    // Shop signs and windows along both pavements: mostly warm, a few cold or coloured
    const Rgb signs[] = {kTungsten, kWarmWhite, kTungsten, kSodium, kTungsten, kWarmWhite, kCyan, kTungsten, kRed, kWarmWhite, kMagenta, kTungsten, kGreen, kBlue, kTungsten, kAmber};
    for (int n = 0; n < 96; n++)
    {
        int side = n & 1;
        float s = 1.0f / (1.0f + rnd(0.0f, 2.6f)), x, y;
        toward(side ? rnd(0.99f, 1.22f) : rnd(-0.22f, 0.03f), rnd(0.24f, 0.80f), s, &x, &y);
        float p = rnd(0.05f, 0.62f);
        L.push_back({x, y, p * p * 1.5f * (0.3f + 0.7f * s) + 0.03f, signs[(int)(rnd() * 15.99f)]});
    }

    // Traffic: headlights coming, tail lights going
    for (int n = 0; n < 5; n++)
    {
        float s = 1.0f / (1.0f + 0.3f + 0.8f * n), x, y, gap = 0.05f * s;
        toward(0.36f + rnd(-0.02f, 0.02f), 0.97f, s, &x, &y);
        L.push_back({x - gap, y, 1.25f * s * rnd(0.8f, 1.2f), kCoolWhite});
        L.push_back({x + gap, y, 1.25f * s * rnd(0.8f, 1.2f), kCoolWhite});
        toward(0.84f + rnd(-0.02f, 0.02f), 0.99f, s, &x, &y);
        L.push_back({x - gap, y, 0.7f * s * rnd(0.8f, 1.2f), kRed});
        L.push_back({x + gap, y, 0.7f * s * rnd(0.8f, 1.2f), kRed});
    }

    // Signals over the junction
    L.push_back({0.418f, 0.405f, 0.62f, kGreen});
    L.push_back({0.660f, 0.418f, 0.62f, kRed});

    // Two strings of bulbs overhead, sagging between the buildings
    for (int row = 0; row < 2; row++)
        for (int i = 0; i <= 22; i++)
        {
            float u = (float)i / 22.0f;
            float x = -0.03f + 1.06f * u;
            float y = (row ? 0.225f : 0.070f) + (row ? 0.065f : 0.105f) * 4.0f * u * (1.0f - u) + (row ? 0.035f * u : -0.02f * u);
            L.push_back({x + rnd(-0.004f, 0.004f), y + rnd(-0.005f, 0.005f), (row ? 0.24f : 0.42f) * rnd(0.55f, 1.3f), i % 6 == 3 ? kWarmWhite : kTungsten});
        }
    return L;
}

// The street as a frame. Scene-linear: every light is a small soft dot carrying its real
// energy, far brighter than white, which is what a camera's log or raw footage holds. Display:
// the same lights as an 8-bit picture would have them, clipped at white.
static std::vector<float> makeStreet(bool sceneLinear)
{
    std::vector<float> img((size_t)W * H * 4);
    for (int y = 0; y < H; y++)
    {
        float v = (float)y / H;
        float glow = std::exp(-(v - 0.56f) * (v - 0.56f) / 0.03f);
        for (int x = 0; x < W; x++)
        {
            float u = (float)x / W;
            float side = 1.0f - 0.5f * std::fabs(u - 0.5f);
            float* p = &img[((size_t)y * W + x) * 4];
            p[0] = (0.0040f + 0.011f * glow) * side;
            p[1] = (0.0044f + 0.008f * glow) * side;
            p[2] = (0.0075f + 0.009f * glow) * side;
            p[3] = 1.0f;
        }
    }
    const float unit = 26000.0f;   // energy of an ordinary lamp, in pixel units of linear light
    for (const Light& l : streetLights())
    {
        float sigma = sceneLinear ? 4.5f : 3.0f + 5.0f * std::sqrt(l.power);
        float cx = l.x * W, cy = l.y * H;
        int R = (int)std::ceil(sigma * 3.5f);
        float peak = sceneLinear ? unit * l.power / (6.2832f * sigma * sigma) : 1.6f;
        for (int j = (int)cy - R; j <= (int)cy + R; j++)
            for (int i = (int)cx - R; i <= (int)cx + R; i++)
            {
                if (i < 0 || j < 0 || i >= W || j >= H) continue;
                float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
                float v = peak * std::exp(-(dx * dx + dy * dy) / (2.0f * sigma * sigma));
                float* p = &img[((size_t)j * W + i) * 4];
                p[0] += v * l.c.r; p[1] += v * l.c.g; p[2] += v * l.c.b;
            }
    }
    if (!sceneLinear)
        for (size_t i = 0; i < img.size(); i += 4)
            for (int c = 0; c < 3; c++) img[i + c] = std::min(1.0f, img[i + c]);
    return img;
}

// A lens test chart, display-referred: grid, circles, diagonals and corner blocks on mid grey,
// so distortion, colour fringes and corner shading can all be read off it.
static std::vector<float> makeChart()
{
    std::vector<float> img((size_t)W * H * 4);
    const float paper = 0.80f, ink = 0.07f, fine = 0.42f;
    const float cx = W * 0.5f, cy = H * 0.5f, cell = H / 12.0f;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float v = paper;
            auto line = [&](float d, float halfWidth, float tone) {
                float a = std::min(1.0f, std::max(0.0f, halfWidth + 0.5f - std::fabs(d)));
                v = v + (tone - v) * a;
            };
            // fine grid every half cell, bold grid every cell
            line(std::fabs(std::fmod(std::fabs(dx) + cell * 0.25f, cell * 0.5f) - cell * 0.25f), 0.8f, fine);
            line(std::fabs(std::fmod(std::fabs(dy) + cell * 0.25f, cell * 0.5f) - cell * 0.25f), 0.8f, fine);
            line(std::fabs(std::fmod(std::fabs(dx) + cell * 0.5f, cell) - cell * 0.5f), 2.2f, ink);
            line(std::fabs(std::fmod(std::fabs(dy) + cell * 0.5f, cell) - cell * 0.5f), 2.2f, ink);
            // circles at each quarter of the half diagonal
            float r = std::sqrt(dx * dx + dy * dy), halfDiag = std::sqrt(cx * cx + cy * cy);
            for (int k = 1; k <= 3; k++) line(r - halfDiag * 0.25f * k, 2.6f, ink);
            // diagonals
            line((dx * cy - dy * cx) / halfDiag, 2.0f, ink);
            line((dx * cy + dy * cx) / halfDiag, 2.0f, ink);
            // checker blocks in the corners and at the centre, where fringes show best
            float ax = std::fabs(dx), ay = std::fabs(dy);
            bool corner = ax > cell * 6.0f && ax < cell * 9.0f && ay > cell * 3.0f && ay < cell * 5.0f;
            bool centre = ax < cell && ay < cell;
            if (corner || centre)
            {
                float q = corner ? cell * 0.5f : cell * 0.25f;
                bool on = ((int)std::floor(ax / q) + (int)std::floor(ay / q)) & 1;
                v = on ? 0.96f : 0.03f;
            }
            float* p = &img[((size_t)y * W + x) * 4];
            p[0] = p[1] = p[2] = v; p[3] = 1.0f;
        }
    return img;
}

static float srgb(float v) { v = v < 0 ? 0 : v; return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; }

// Writes an 8-bit PPM, top row first. Scene-linear frames get an exposure, a soft shoulder that
// lets bright discs run to white the way film does, and the sRGB curve; a little noise hides
// the banding 8 bits would leave in the dark sky.
static void writePPM(const std::string& path, const std::vector<float>& img, bool sceneLinear, float exposure)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { printf("cannot write %s\n", path.c_str()); return; }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    std::vector<unsigned char> row((size_t)W * 3);
    uint32_t n = 7u;
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
            for (int c = 0; c < 3; c++)
            {
                float v = img[((size_t)y * W + x) * 4 + c];
                if (sceneLinear) v = srgb(1.0f - std::exp(-std::max(0.0f, v) * exposure));
                n = n * 1664525u + 1013904223u;
                v = v * 255.0f + (float)(n >> 8) / 16777216.0f;
                row[(size_t)x * 3 + c] = (unsigned char)std::min(255.0f, std::max(0.0f, v));
            }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}

static lc::ProfilePtr lens(const char* name)
{
    lc::ProfilePtr p = lc::Library::get().findById(name);
    if (!p) p = lc::Library::get().find(name);
    if (!p) { printf("lens not found: %s\n", name); exit(1); }
    return p;
}

static lc::FrameSettings settings(const lc::ProfilePtr& p, int encoding)
{
    lc::FrameSettings s;
    s.width = W; s.height = H; s.rowStride = W * 4;
    s.encoding = encoding;
    s.aperture = s.maxAperture = p && p->maxAperture > 0.0f ? p->maxAperture : 2.0f;
    for (lc::Slot* sl : {&s.distortion, &s.ca, &s.vignetting, &s.character}) sl->a = p;
    s.hlBoost = 0.0f;
    s.samples = 512;       // Bokeh Quality at its maximum
    s.glowScale = 0.0f;    // Glow and Haze at 0: on a point light it paints a core over each disc
    return s;
}

static bool render(const lc::FrameSettings& s, const std::vector<float>& in, std::vector<float>& out)
{
    out.resize(in.size());
    double ms = 0;
    if (GaajuRunMetalTest(lc::buildParams(s), in.data(), out.data(), &ms) != 0) { printf("Metal render failed\n"); return false; }
    return true;
}

int main(int argc, char** argv)
{
    std::string outDir = argc > 1 ? argv[1] : "build/showcase";
    std::vector<float> out;

    // Night street: defocused through each lens wide open
    std::vector<float> street = makeStreet(true);
    const float exposure = 1.0f, defocus = 8.0f;
    {
        // The in-focus street as an ordinary 8-bit picture, for trying the plugin in Resolve
        std::vector<float> display = makeStreet(false);
        for (float& v : display) v = v <= 0.0f ? 0.0f : std::pow(v, 1.0f / 2.2f);
        writePPM(outDir + "/street-source.ppm", display, false, 1.0f);
    }

    struct Shot { const char* file; const char* lens; };
    const Shot shots[] = {
        {"helios", "builtin:Helios 44-2 58mm (character)"},
        {"petzval", "builtin:Petzval 85mm (character)"},
        {"trioplan", "builtin:Trioplan 100mm Soap Bubble (character)"},
        {"takumar", "builtin:Super Takumar 50mm f1.4 (character)"},
        {"anamorphic", "builtin:Anamorphic 2x (character)"},
        {"noctilux", "builtin:Noctilux 50mm f0.95 (character)"},
        {"cooke", "builtin:Cooke Speed Panchro (character)"},
        {"stf", "builtin:Apodization STF (character)"},
        {"modern", "builtin:Modern Clean Prime (character)"},
    };
    for (const Shot& shot : shots)
    {
        lc::FrameSettings s = settings(lens(shot.lens), lc::ENC_LINEAR);
        s.focusMode = lc::FOCUS_UNIFORM;
        s.defocus = defocus;
        if (!render(s, street, out)) return 1;
        writePPM(outDir + "/street-" + shot.file + ".ppm", out, true, exposure);
        printf("  street-%s\n", shot.file);
    }

    // The same blur with every lens trait off: an ideal lens, for comparison
    {
        lc::FrameSettings s = settings(lens("builtin:Helios 44-2 58mm (character)"), lc::ENC_LINEAR);
        s.focusMode = lc::FOCUS_UNIFORM;
        s.defocus = defocus;
        for (lc::Slot* sl : {&s.distortion, &s.ca, &s.vignetting, &s.character}) sl->overdrive = 0.0f;
        s.glowScale = s.comaScale = s.fringeScale = 0.0f;
        if (!render(s, street, out)) return 1;
        writePPM(outDir + "/street-ideal.ppm", out, true, exposure);
        printf("  street-ideal\n");
    }

    // Stopping the Helios down: smaller discs, less cat-eye and swirl, the eight blades appear
    for (float stop : {2.0f, 2.8f, 4.0f, 5.6f})
    {
        lc::FrameSettings s = settings(lens("builtin:Helios 44-2 58mm (character)"), lc::ENC_LINEAR);
        s.focusMode = lc::FOCUS_UNIFORM;
        s.defocus = 12.0f;
        s.aperture = stop;
        if (!render(s, street, out)) return 1;
        char name[64];
        snprintf(name, sizeof name, "/aperture-f%02d.ppm", (int)(stop * 10.0f + 0.5f));
        writePPM(outDir + name, out, true, exposure);
        printf("  aperture f/%.1f\n", stop);
    }

    // Test chart: untouched, then a measured wide-angle at its real strength and overdriven
    std::vector<float> chart = makeChart();
    writePPM(outDir + "/chart-source.ppm", chart, false, 1.0f);
    for (float strength : {1.0f, 3.0f})
    {
        lc::FrameSettings s = settings(lens("lensfun:Samyang AF 14mm f/2.8"), lc::ENC_SRGB);
        s.focusMode = lc::FOCUS_RADIAL;
        s.defocus = 0.0f;
        for (lc::Slot* sl : {&s.distortion, &s.ca, &s.vignetting}) sl->overdrive = strength;
        if (!render(s, chart, out)) return 1;
        writePPM(outDir + (strength > 1.0f ? "/chart-measured-x3.ppm" : "/chart-measured-x1.ppm"), out, false, 1.0f);
        printf("  chart x%.0f\n", strength);
    }
    return 0;
}
