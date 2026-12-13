// bench.cpp — where a UHD frame's GPU time goes. `make bench`.
//
// Renders the same chart with one part of the look switched off at a time, so the cost of each
// part can be read off as a difference. Times are the GPU's own, best of several runs.

#include <algorithm>
#include <cstdio>
#include <vector>

#include "../src/LensKernel.h"
#include "../src/Mixer.h"
#include "../src/Profiles.h"

int GaajuRunMetalTest(const lc::LCParams& p_Params, const float* p_In, float* p_Out, double* p_GpuMs);

static std::vector<float> makeChart(int w, int h)
{
    std::vector<float> img((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            float* p = &img[((size_t)y * w + x) * 4];
            float v = 0.12f + 0.1f * (float)x / w;
            if ((x % (w / 16) < 2) || (y % (h / 9) < 2)) v = 0.55f;
            p[0] = v; p[1] = v; p[2] = v * 1.05f; p[3] = 1.0f;
        }
    for (int j = 1; j < 6; j++)
        for (int i = 1; i < 10; i++)
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                {
                    float* p = &img[((size_t)(j * h / 6 + dy) * w + (i * w / 10 + dx)) * 4];
                    p[0] = 1.0f; p[1] = 0.92f; p[2] = 0.75f;
                }
    return img;
}

int main(int argc, char** argv)
{
    const char* lensId = argc > 1 ? argv[1] : "builtin:Helios 44-2 58mm (character)";
    lc::ProfilePtr lens = lc::Library::get().findById(lensId);
    if (!lens) lens = lc::Library::get().find(lensId);
    if (!lens) { printf("lens not found: %s\n", lensId); return 1; }

    const int W = 3840, H = 2160;
    std::vector<float> chart = makeChart(W, H), out(chart.size());
    auto time = [&](const lc::FrameSettings& s) {
        lc::LCParams P = lc::buildParams(s);
        double best = 1e9, ms = 0;
        for (int i = 0; i < 5; i++)
        {
            if (GaajuRunMetalTest(P, chart.data(), out.data(), &ms) != 0) return -1.0;
            best = std::min(best, ms);
        }
        return best;
    };

    lc::FrameSettings base;
    base.width = W; base.height = H; base.rowStride = W * 4;
    base.encoding = lc::ENC_DAVINCI_INTERMEDIATE;
    base.hlBoost = 0.0f;
    base.aperture = base.maxAperture = lens->maxAperture > 0.0f ? lens->maxAperture : 2.0f;
    for (lc::Slot* sl : {&base.distortion, &base.ca, &base.vignetting, &base.character}) sl->a = lens;
    base.focusMode = lc::FOCUS_RADIAL;
    base.samples = 96;

    printf("%s, UHD, DaVinci Intermediate, Sharp Centre, GPU ms per frame (best of 5)\n", lens->name.c_str());
    printf("  %-34s %10s %10s %10s\n", "", "defocus 0", "defocus 3", "defocus 8");
    struct Row { const char* name; float coma, fringe, glow; int quality; };
    const Row rows[] = {
        {"Full", 1, 1, 1, lc::QUALITY_FULL},
        {"  without fringing", 1, 0, 1, lc::QUALITY_FULL},
        {"  without coma", 0, 1, 1, lc::QUALITY_FULL},
        {"  without glow", 1, 1, 0, lc::QUALITY_FULL},
        {"  without coma, fringing, glow", 0, 0, 0, lc::QUALITY_FULL},
        {"Fast", 1, 1, 1, lc::QUALITY_FAST},
        {"Geometry Only", 1, 1, 1, lc::QUALITY_GEOMETRY},
    };
    for (const Row& r : rows)
    {
        printf("  %-34s", r.name);
        for (float defocus : {0.0f, 3.0f, 8.0f})
        {
            lc::FrameSettings s = base;
            s.defocus = defocus;
            s.comaScale = r.coma; s.fringeScale = r.fringe; s.glowScale = r.glow;
            s.quality = r.quality;
            printf(" %10.1f", time(s));
        }
        printf("\n");
    }
    return 0;
}
