// selftest.cpp — checks the library, mixer and kernel outside Resolve.
//
//  1. Library loads and lens search finds the expected profiles.
//  2. Overdrive never produces an invalid (folding) warp, even at absurd settings.
//  3. CPU and the GPU (Metal on macOS, CUDA where built with it) render the same test chart
//     to within float tolerance.
//  4. Writes before/after PPM images to the output directory for a visual check.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "../src/LensBrowser.h"
#include "../src/LensBrowserModel.h"
#include "../src/LensKernel.h"
#include "../src/Mixer.h"
#include "../src/Platform.h"
#include "../src/Profiles.h"

#if defined(__APPLE__)
int GaajuRunMetalTestDepth(const lc::LCParams& p_Params, const float* p_In, const float* p_Depth, float* p_Out, double* p_GpuMs);
static const char* kGpu = "Metal";
#elif defined(LC_HAVE_CUDA)
int GaajuRunCudaTestDepth(const lc::LCParams& p_Params, const float* p_In, const float* p_Depth, float* p_Out, double* p_GpuMs);
static const char* kGpu = "CUDA";
#else
static const char* kGpu = nullptr;   // CPU-only build
#endif
static const int kNoGpuDevice = 2;   // what the GPU hooks return when the machine has no usable GPU

static std::vector<float> renderCPU(const lc::LCParams& p_Params, const std::vector<float>& src, const float* p_Depth = nullptr);

// Renders on the GPU. Returns 0 on success. When there is no GPU backend (a CPU-only build, or a
// CUDA build on a machine without an NVIDIA GPU, such as a CI runner), renders on the CPU instead
// and returns 0, so the checks below still run; the CPU-vs-GPU comparisons are then skipped.
static int runGpu(const lc::LCParams& p_Params, const float* p_In, float* p_Out, double* p_GpuMs = nullptr,
                  const float* p_Depth = nullptr)
{
    if (kGpu)
    {
#if defined(__APPLE__)
        return GaajuRunMetalTestDepth(p_Params, p_In, p_Depth, p_Out, p_GpuMs);
#elif defined(LC_HAVE_CUDA)
        return GaajuRunCudaTestDepth(p_Params, p_In, p_Depth, p_Out, p_GpuMs);
#endif
    }
    lc::LCParams P = p_Params;
    P.rowStride = P.width * 4;
    std::vector<float> in(p_In, p_In + (size_t)P.width * P.height * 4);
    std::vector<float> out = renderCPU(P, in, p_Depth);
    std::copy(out.begin(), out.end(), p_Out);
    if (p_GpuMs) *p_GpuMs = 0.0;
    return 0;
}

static int s_Failures = 0;
#define CHECK(cond, ...) do { if (cond) printf("  ok    " __VA_ARGS__); else { printf("  FAIL  " __VA_ARGS__); s_Failures++; } printf("\n"); } while (0)

// Test chart: grey gradient, grid lines (distortion), point lights (bokeh), a white bar (CA).
static std::vector<float> makeChart(int w, int h)
{
    std::vector<float> img((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            float* p = &img[((size_t)y * w + x) * 4];
            float v = 0.12f + 0.1f * (float)x / w;
            bool grid = (x % (w / 16) < 2) || (y % (h / 9) < 2);
            if (grid) v = 0.55f;
            p[0] = v; p[1] = v; p[2] = v * 1.05f; p[3] = 1.0f;
        }
    // point lights
    for (int j = 1; j < 6; j++)
        for (int i = 1; i < 10; i++)
        {
            int cx = i * w / 10, cy = j * h / 6;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                {
                    float* p = &img[((size_t)(cy + dy) * w + (cx + dx)) * 4];
                    p[0] = 1.0f; p[1] = 0.92f; p[2] = 0.75f;
                }
        }
    return img;
}

static void writePPM(const std::string& path, const std::vector<float>& img, int w, int h)
{
    FILE* f = lc::platform::openFile(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--)   // OFX images are bottom-up
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 3; c++)
            {
                float v = img[((size_t)y * w + x) * 4 + c];
                v = v < 0 ? 0 : v > 1 ? 1 : v;
                fputc((int)(v * 255.0f + 0.5f), f);
            }
    fclose(f);
}

static std::vector<float> renderCPU(const lc::LCParams& p_Params, const std::vector<float>& src, const float* p_Depth)
{
    lc::LCParams P = p_Params;
    P.decodeOnFetch = 1;
    if (!p_Depth) P.depthOn = 0;
    const float* dep = p_Depth ? p_Depth : src.data();
    std::vector<float> out(src.size());
    std::vector<float> mips((size_t)P.mipFloats + 4);
    lc::buildMips(P, src.data(), mips.data());
    for (int y = 0; y < P.height; y++)
        for (int x = 0; x < P.width; x++)
        {
            lc::LCColor c = lc::shade(P, src.data(), mips.data(), dep, x, y);
            float* d = &out[((size_t)y * P.width + x) * 4];
            d[0] = c.r; d[1] = c.g; d[2] = c.b; d[3] = c.a;
        }
    return out;
}

int main(int argc, char** argv)
{
    std::string outDir = argc > 1 ? argv[1] : ".";
    lc::Library& lib = lc::Library::get();

    printf("Library\n");
    CHECK(lib.size() > 1000, "%zu profiles loaded", lib.size());
    const char* queries[] = {"Helios 44", "Helios 44-2 58mm", "Super-Takumar 50", "Sigma 85 Art", "Petzval", "Noctilux"};
    for (const char* q : queries)
    {
        lc::ProfilePtr p = lib.find(q);
        CHECK(p != nullptr, "\"%s\" -> %s", q, p ? p->summary().c_str() : "(none)");
    }
    lc::ProfilePtr helios = lib.findById("builtin:Helios 44-2 58mm (character)");
    CHECK(helios && helios->measured, "Helios character preset takes geometry from %s",
          helios && helios->measured ? helios->measured->name.c_str() : "(none)");

    const int W = 960, H = 540;
    std::vector<float> chart = makeChart(W, H);

    lc::FrameSettings s;
    s.width = W; s.height = H; s.rowStride = W * 4;
    s.encoding = lc::ENC_GAMMA24;
    s.aperture = 2.0f;
    lc::Slot* slots[4] = {&s.distortion, &s.ca, &s.vignetting, &s.character};
    for (lc::Slot* sl : slots) sl->a = helios;

    printf("Overdrive limits\n");
    for (float od : {1.0f, 10.0f, 100.0f, 10000.0f})
    {
        s.distortion.overdrive = od;
        s.ca.overdrive = od;
        lc::LCParams P = lc::buildParams(s);
        bool monotonic = true;
        float prev = -1.0f;
        for (int i = 0; i <= 200; i++)
        {
            float r = 1.25f * i / 200.0f;
            float d = r * lc::polyEval(P.dist, r);
            if (d <= prev) monotonic = false;
            prev = d;
        }
        float caShift = std::fabs(lc::polyEval(P.tcaR, 1.0f) - 1.0f);
        CHECK(monotonic && caShift <= 0.0401f, "overdrive %6.0f: warp one-to-one, d2 = %+.5f, CA corner shift = %.4f (budget 0.04)",
              od, P.dist[2], caShift);
    }

    printf("Render\n");
    s.distortion.overdrive = 40.0f;   // real primes are subtle; push them so the test image shows it
    s.ca.overdrive = 60.0f;
    s.vignetting.overdrive = 1.0f;
    s.character.overdrive = 1.0f;
    s.defocus = 4.0f;
    s.focusMode = lc::FOCUS_RADIAL;
    s.samples = 96;
    lc::LCParams P = lc::buildParams(s);
    printf("  params: distOn=%d tcaOn=%d vigOn=%d fit=%.4f catEye=%.2f swirl=%.2f blades=%.0f\n",
           P.distOn, P.tcaOn, P.vigOn, P.fit, P.catEye, P.swirl, P.blades);

    auto t0 = std::chrono::steady_clock::now();
    std::vector<float> cpu = renderCPU(P, chart);
    auto t1 = std::chrono::steady_clock::now();
    std::vector<float> gpu(chart.size());
    if (!kGpu) printf("  skip  no GPU backend in this build: GPU checks below use the CPU\n");
    int rc = runGpu(P, chart.data(), gpu.data());
    // A build machine without the GPU (a CI runner) still checks everything else. Set
    // GAAJU_REQUIRE_GPU=1 to fail instead, for a machine that should have one.
    if (kGpu && rc == kNoGpuDevice && std::getenv("GAAJU_REQUIRE_GPU") == nullptr)
    {
        printf("  skip  no %s device on this machine: GPU checks below use the CPU\n", kGpu);
        kGpu = nullptr;
        rc = runGpu(P, chart.data(), gpu.data());
    }
    if (kGpu) CHECK(rc == 0, "%s kernel compiled and ran (rc=%d)", kGpu, rc);
    if (rc == 0 && kGpu)
    {
        // Nearest-sample lookups can land on the other side of a pixel boundary when CPU and GPU
        // round differently (e.g. x86 without fused multiply-add), so judge by how many values
        // differ visibly rather than by the single worst value.
        double maxDiff = 0.0, sumDiff = 0.0;
        size_t visible = 0;
        for (size_t i = 0; i < cpu.size(); i++)
        {
            double d = std::fabs(cpu[i] - gpu[i]);
            maxDiff = std::max(maxDiff, d);
            sumDiff += d;
            if (d > 0.01) visible++;
        }
        double frac = (double)visible / cpu.size();
        CHECK(sumDiff / cpu.size() < 1e-4 && frac < 1e-4, "CPU vs %s: mean |diff| %.2e, max %.2e, %zu of %zu values differ by > 0.01",
              kGpu, sumDiff / cpu.size(), maxDiff, visible, cpu.size());
    }
    printf("  CPU single-thread 960x540: %.0f ms\n", std::chrono::duration<double, std::milli>(t1 - t0).count());

    // GPU timing at UHD: the old approach against each quality mode
    if (kGpu && rc == 0)
    {
        const int W4 = 3840, H4 = 2160;
        std::vector<float> big = makeChart(W4, H4), bigOut(big.size());
        lc::FrameSettings s4 = s;
        s4.width = W4; s4.height = H4; s4.rowStride = W4 * 4;
        for (lc::Slot* sl : {&s4.distortion, &s4.ca, &s4.vignetting, &s4.character}) sl->overdrive = 1.0f;
        auto timeIt = [&](const lc::LCParams& P4) {
            double best = 1e9, ms = 0;
            for (int i = 0; i < 4; i++) { runGpu(P4, big.data(), bigOut.data(), &ms); best = std::min(best, ms); }
            return best;
        };
        printf("  %s time per UHD frame, Helios, Sharp Centre (best of 4):\n", kGpu);
        for (float defocus : {3.0f, 8.0f})
        {
            s4.defocus = defocus;
            s4.quality = lc::QUALITY_FULL;
            lc::LCParams full = lc::buildParams(s4);
            lc::LCParams old = full;
            old.decodeOnFetch = 1; old.adaptiveSamples = 0; old.glowSamples = 24;
            s4.quality = lc::QUALITY_FAST;
            lc::LCParams fast = lc::buildParams(s4);
            s4.quality = lc::QUALITY_GEOMETRY;
            lc::LCParams geo = lc::buildParams(s4);
            // The same frame with coma and fringing switched off, to show what they cost
            s4.quality = lc::QUALITY_FULL;
            s4.comaScale = 0.0f; s4.fringeScale = 0.0f;
            lc::LCParams plain = lc::buildParams(s4);
            s4.comaScale = 1.0f; s4.fringeScale = 1.0f;
            double tOld = timeIt(old), tFull = timeIt(full), tPlain = timeIt(plain), tFast = timeIt(fast), tGeo = timeIt(geo);
            printf("    defocus %.0f:  v0.3 %.1f ms   Full %.1f ms (%.1f ms without coma and fringing)   Fast %.1f ms   Geometry Only %.1f ms\n",
                   defocus, tOld, tFull, tPlain, tFast, tGeo);
        }
    }

    printf("Aperture\n");
    {
        lc::FrameSettings a = s;
        a.maxAperture = 2.0f;
        a.aperture = 2.0f;
        lc::LCParams wide = lc::buildParams(a);
        a.aperture = 4.0f;
        lc::LCParams f4 = lc::buildParams(a);
        a.aperture = 11.0f;
        lc::LCParams f11 = lc::buildParams(a);
        CHECK(std::fabs(f4.defocusPx / wide.defocusPx - 0.5f) < 1e-4f, "f/4 on an f/2 lens halves the blur (%.1f px -> %.1f px)", wide.defocusPx, f4.defocusPx);
        CHECK(f4.catEye < wide.catEye && f11.catEye < 0.05f, "cat-eye fades when stopping down (%.2f -> %.2f -> %.2f)", wide.catEye, f4.catEye, f11.catEye);
        CHECK(f4.curve < wide.curve, "iris blades show more when stopped down (curvature %.2f -> %.2f)", wide.curve, f4.curve);
    }

    printf("Sharp Area Softness\n");
    {
        lc::FrameSettings f = s;   // Sharp Centre, Defocus 4
        lc::LCParams sharp = lc::buildParams(f);
        f.focusFloor = 0.5f;
        lc::LCParams soft = lc::buildParams(f);
        std::vector<float> a = renderCPU(sharp, chart), c = renderCPU(soft, chart);
        auto meanDiff = [&](int x0, int y0, int n) {
            double d = 0;
            for (int y = y0; y < y0 + n; y++)
                for (int x = x0; x < x0 + n; x++)
                    for (int ch = 0; ch < 3; ch++) d += std::fabs(a[((size_t)y * W + x) * 4 + ch] - c[((size_t)y * W + x) * 4 + ch]);
            return d / (n * n * 3);
        };
        double centre = meanDiff(W / 2 - 40, H / 2 - 40, 80), corner = meanDiff(0, 0, 40);
        CHECK(centre > 1e-3 && corner < 1e-6, "softens the sharp centre (mean change %.4f) and leaves the defocused corners as they were (%.1e)",
              centre, corner);
    }

    // Small scene-referred lights at large defocus. With point samples only, each light
    // showed up as a disc of separate dots (one per bokeh sample); the pyramid fills it in.
    printf("Bokeh from small bright lights (DaVinci Intermediate)\n");
    {
        std::vector<float> scene((size_t)W * H * 4);
        for (size_t i = 0; i < (size_t)W * H; i++) { scene[i*4+0] = 0.33f; scene[i*4+1] = 0.35f; scene[i*4+2] = 0.37f; scene[i*4+3] = 1.0f; }
        // Same 3×3 light (≈39× white) at different offsets on the pixel grid
        const int lx[3] = {W / 2 - 150, W / 2, W / 2 + 151}, ly[3] = {H / 2, H / 2 + 1, H / 2 - 1};
        for (int n = 0; n < 3; n++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    float* p = &scene[((size_t)(ly[n] + dy) * W + lx[n] + dx) * 4];
                    p[0] = 0.90f; p[1] = 0.89f; p[2] = 0.86f;
                }
        lc::FrameSettings b = s;
        b.encoding = lc::ENC_DAVINCI_INTERMEDIATE;
        b.focusMode = lc::FOCUS_UNIFORM;
        b.defocus = 20.0f;   // the slider's maximum
        b.samples = 96;
        b.glowScale = 0.0f;   // the bokeh alone; glow adds a bright core over each light
        for (lc::Slot* sl : {&b.distortion, &b.ca, &b.vignetting, &b.character}) sl->overdrive = 1.0f;

        // Evenness inside each disc: coefficient of variation of linear luma over its inner 60%
        auto measure = [&](const std::vector<float>& img, float radius, double* cvMax, double* meanSpread) {
            double means[3], worst = 0;
            for (int n = 0; n < 3; n++)
            {
                double sum = 0, sum2 = 0;
                int count = 0, R = (int)(radius * 0.6f);
                for (int y = ly[n] - R; y <= ly[n] + R; y++)
                    for (int x = lx[n] - R; x <= lx[n] + R; x++)
                    {
                        if ((x - lx[n]) * (x - lx[n]) + (y - ly[n]) * (y - ly[n]) > R * R) continue;
                        const float* p = &img[((size_t)y * W + x) * 4];
                        double v = lc::luma(lc::decode(b.encoding, p[0]), lc::decode(b.encoding, p[1]), lc::decode(b.encoding, p[2]));
                        sum += v; sum2 += v * v; count++;
                    }
                double mean = sum / count, var = std::max(0.0, sum2 / count - mean * mean);
                means[n] = mean;
                worst = std::max(worst, std::sqrt(var) / mean);
            }
            double lo = std::min(means[0], std::min(means[1], means[2])), hi = std::max(means[0], std::max(means[1], means[2]));
            *cvMax = worst;
            *meanSpread = (hi - lo) / lo;
        };

        // Helios: evenness with real character (cat-eye, swirl, 8 blades). Plain lens (all
        // traits off): the three lights differ only in where they sit on the pixel grid, so
        // their discs must match.
        for (int plain = 0; plain < 2; plain++)
            for (float boost : {3.0f, 0.0f})
            {
                lc::FrameSettings c = b;
                c.hlBoost = boost;
                if (plain)
                    for (lc::Slot* sl : {&c.distortion, &c.ca, &c.vignetting, &c.character}) sl->overdrive = 0.0f;
                lc::LCParams Pb = lc::buildParams(c);
                lc::LCParams Pold = Pb;
                Pold.mipLevels = 0;   // the old point sampling, for comparison
                std::vector<float> gpuB(scene.size());
                int rcB = runGpu(Pb, scene.data(), gpuB.data());
                std::vector<float> cpuB = renderCPU(Pb, scene), oldB = renderCPU(Pold, scene);
                double cvNew, spreadNew, cvOld, spreadOld, cvGpu, spreadGpu;
                measure(cpuB, Pb.defocusPx, &cvNew, &spreadNew);
                measure(oldB, Pb.defocusPx, &cvOld, &spreadOld);
                measure(gpuB, Pb.defocusPx, &cvGpu, &spreadGpu);
                const char* lens = plain ? "plain lens" : "Helios";
                CHECK(rcB == 0 && cvNew < 0.10 && cvGpu < 0.10 && cvNew < cvOld * 0.25,
                      "%s, Highlight Boost %.0f: variation inside the disc %.1f%% CPU, %.1f%% %s (point samples: %.1f%%)",
                      lens, boost, cvNew * 100, cvGpu * 100, kGpu ? kGpu : "CPU", cvOld * 100);
                if (plain)
                    CHECK(spreadNew < 0.03 && spreadGpu < 0.03,
                          "%s, Highlight Boost %.0f: same light at three pixel offsets, discs within %.1f%% (point samples: %.1f%%)",
                          lens, boost, std::max(spreadNew, spreadGpu) * 100, spreadOld * 100);
                if (!plain && boost == 0.0f)
                {
                    writePPM(outDir + "/bokeh_lights_old.ppm", oldB, W, H);
                    writePPM(outDir + "/bokeh_lights_new.ppm", gpuB, W, H);
                }
            }

        // Glow alone (no blur): the halo around each light must not depend on its pixel offset.
        // Gamma 2.4 still gives highlights extra weight in the glow; scene-referred input does not.
        for (int enc : {lc::ENC_DAVINCI_INTERMEDIATE, lc::ENC_GAMMA24})
        {
            lc::FrameSettings c = b;
            c.encoding = enc;
            c.defocus = 0.0f;
            for (lc::Slot* sl : {&c.distortion, &c.ca, &c.vignetting, &c.character}) sl->overdrive = 0.0f;
            lc::LCParams Pg = lc::buildParams(c);
            Pg.glow = 0.5f;
            lc::planMips(Pg, LC_MAX_MIPS);
            std::vector<float> gpuG(scene.size());
            int rcG = runGpu(Pg, scene.data(), gpuG.data());
            std::vector<float> cpuG = renderCPU(Pg, scene);
            auto halo = [&](const std::vector<float>& img, int n) {
                double e = 0;
                for (int y = ly[n] - 12; y <= ly[n] + 12; y++)
                    for (int x = lx[n] - 12; x <= lx[n] + 12; x++)
                    {
                        if (std::abs(x - lx[n]) <= 1 && std::abs(y - ly[n]) <= 1) continue;   // the light itself
                        const float* p = &img[((size_t)y * W + x) * 4];
                        e += lc::luma(lc::decode(c.encoding, p[0]), lc::decode(c.encoding, p[1]), lc::decode(c.encoding, p[2]));
                    }
                return e;
            };
            double worst = 0;
            for (const std::vector<float>* img : {&cpuG, &gpuG})
            {
                double e0 = halo(*img, 0), e1 = halo(*img, 1), e2 = halo(*img, 2);
                double lo = std::min(e0, std::min(e1, e2)), hi = std::max(e0, std::max(e1, e2));
                worst = std::max(worst, (hi - lo) / lo);
            }
            CHECK(rcG == 0 && worst < 0.02, "glow, %s: same light at three pixel offsets, halos within %.2f%%",
                  enc == lc::ENC_GAMMA24 ? "Gamma 2.4" : "DaVinci Intermediate", worst * 100);
        }
    }

    // A depth map with a near half (left) and a far half (right), focused on the near half
    printf("Depth map focus\n");
    {
        std::vector<float> scene = makeChart(W, H);
        // a bright bar on the sharp side, hard against the depth edge
        for (int y = 0; y < H; y++)
            for (int x = W / 2 - 4; x < W / 2; x++)
            {
                float* q = &scene[((size_t)y * W + x) * 4];
                q[0] = q[1] = q[2] = 3.0f;
            }
        std::vector<float> depthMap((size_t)W * H * 4);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
            {
                float* q = &depthMap[((size_t)y * W + x) * 4];
                q[0] = q[1] = q[2] = x < W / 2 ? 0.2f : 0.8f; q[3] = 1.0f;
            }
        lc::FrameSettings d;
        d.width = W; d.height = H; d.rowStride = W * 4;
        d.encoding = lc::ENC_LINEAR;
        d.focusMode = lc::FOCUS_DEPTH;
        d.depthFocus = 0.2f; d.depthRange = 0.05f; d.depthFalloff = 0.1f;
        d.defocus = 6.0f;
        d.hlBoost = 0.0f;
        d.samples = 256;
        lc::LCParams off = lc::buildParams(d);
        CHECK(off.depthOn == 0, "with nothing connected, From Depth Map falls back to the whole frame");
        d.depthAvailable = true;
        lc::LCParams Pd = lc::buildParams(d);
        std::vector<float> out = renderCPU(Pd, scene, depthMap.data());

        auto region = [&](int x0, int x1) {
            double sum = 0; size_t n = 0;
            for (int y = 40; y < H - 40; y++)
                for (int x = x0; x < x1; x++, n++) sum += std::fabs(out[((size_t)y * W + x) * 4 + 1] - scene[((size_t)y * W + x) * 4 + 1]);
            return sum / n;
        };
        double nearSide = region(40, W / 2 - 40), farSide = region(W / 2 + 40, W - 40);
        CHECK(Pd.depthOn == 1 && nearSide < 1e-6 && farSide > 1e-3, "the depth in focus stays sharp (change %.1e) and the other blurs (%.1e)", nearSide, farSide);

        // The blurred side, a few pixels across the edge: the sharp bar must not smear into it
        double leak = 0, plain = 0;
        std::vector<float> whole;
        {
            lc::FrameSettings u = d; u.focusMode = lc::FOCUS_UNIFORM;
            whole = renderCPU(lc::buildParams(u), scene);
        }
        for (int y = 40; y < H - 40; y++)
        {
            leak += out[((size_t)y * W + W / 2 + 6) * 4 + 1];
            plain += whole[((size_t)y * W + W / 2 + 6) * 4 + 1];
        }
        leak /= (H - 80); plain /= (H - 80);
        CHECK(leak < 0.5 * plain, "the sharp side does not leak into the blur (%.3f beside the bar, against %.3f when the whole frame blurs)", leak, plain);

        if (kGpu)
        {
            std::vector<float> g(scene.size());
            int rcD = runGpu(Pd, scene.data(), g.data(), nullptr, depthMap.data());
            double worst = 0; size_t visible = 0;
            for (size_t i = 0; i < out.size(); i++) { double e = std::fabs(out[i] - g[i]); worst = std::max(worst, e); if (e > 0.01) visible++; }
            CHECK(rcD == 0 && (double)visible / out.size() < 1e-4, "CPU vs %s with the depth map: max |diff| %.2e, %zu values differ by > 0.01",
                  kGpu, worst, visible);
        }
        writePPM(outDir + "/depth_focus.ppm", out, W, H);
    }

    // Camera log curves against values computed from each maker's published formula in double
    // precision: the code value of 18% grey, and what code values 0 and 1 decode to.
    printf("Input encodings\n");
    {
        struct Ref { int enc; const char* name; double grey, at0, at1; };
        const Ref refs[] = {
            {lc::ENC_DAVINCI_INTERMEDIATE, "DaVinci Intermediate", 0.33604327238485526, 0.0, 100.00001227942333},
            {lc::ENC_GAMMA24, "Gamma 2.4", 0.4894370895738783, 0.0, 1.0},
            {lc::ENC_SRGB, "sRGB", 0.46135612950044164, 0.0, 1.0},
            {lc::ENC_ACESCCT, "ACEScct", 0.4135884024924423, -0.006916877586898862, 222.8609442038076},
            {lc::ENC_ACESCC, "ACEScc", 0.4135884024924423, 0.0011857371917920374, 222.8609442038076},
            {lc::ENC_LOGC3, "ARRI LogC3", 0.39100683203408376, -0.01729041825527162, 55.079576698813185},
            {lc::ENC_LOGC4, "ARRI LogC4", 0.2783958365482653, -0.01805699611991131, 469.8},
            {lc::ENC_SLOG3, "Sony S-Log3", 0.41055718475073316, -0.014023695936443719, 38.42093433720254},
            {lc::ENC_VLOG, "Panasonic V-Log", 0.42331144876013616, -0.022321428571428572, 46.08552795674034},
            {lc::ENC_CLOG2, "Canon Log 2", 0.39825469203794917, -0.014726903701747047, 59.23450201202016},
            {lc::ENC_CLOG3, "Canon Log 3", 0.3433893703739355, -0.0738133400250836, 14.668301411196483},
            {lc::ENC_BMDFILM5, "Blackmagic Film Gen 5", 0.38356164383561653, -0.01116250026609362, 222.86094420380755},
            {lc::ENC_LOG3G10, "RED Log3G10", 0.33333291202599186, -0.01, 184.32234764032498},
            {lc::ENC_FLOG, "Fujifilm F-Log", 0.45931845866162124, -0.010630485651236872, 7.281324880488497},
            {lc::ENC_FLOG2, "Fujifilm F-Log2", 0.39100724189123004, -0.010553373666864367, 58.250874019561095},
            {lc::ENC_APPLELOG, "Apple Log", 0.4882724585268676, -0.05641088, 12.000002102815703},
            {lc::ENC_DLOG, "DJI D-Log", 0.39876462645826194, -0.015419087136929459, 41.99939267086707},
        };
        auto close = [](double got, double want) { return std::fabs(got - want) <= 2e-5 + 3e-4 * std::fabs(want); };

        // A ramp of code values through an ideal lens must come back unchanged, on the GPU too
        const int RW = 256, RH = 8;
        std::vector<float> ramp((size_t)RW * RH * 4), rampOut(ramp.size());
        for (int y = 0; y < RH; y++)
            for (int x = 0; x < RW; x++)
            {
                float* q = &ramp[((size_t)y * RW + x) * 4];
                q[0] = (float)x / (RW - 1); q[1] = q[0] * 0.9f + 0.05f; q[2] = 1.0f - q[0]; q[3] = 1.0f;
            }

        for (const Ref& r : refs)
        {
            double g = lc::decode(r.enc, (float)r.grey), z = lc::decode(r.enc, 0.0f), o = lc::decode(r.enc, 1.0f);
            double trip = 0;
            for (int i = 0; i <= 512; i++)
            {
                float v = (float)i / 512.0f;
                trip = std::max(trip, (double)std::fabs(lc::encode(r.enc, lc::decode(r.enc, v)) - v));
            }
            lc::FrameSettings id;
            id.width = RW; id.height = RH; id.rowStride = RW * 4;
            id.encoding = r.enc;
            id.defocus = 0.0f;
            lc::LCParams Pi = lc::buildParams(id);
            int rcI = runGpu(Pi, ramp.data(), rampOut.data());
            double pass = 0;
            for (size_t i = 0; i < ramp.size(); i++) pass = std::max(pass, (double)std::fabs(rampOut[i] - ramp[i]));
            CHECK(close(g, 0.18) && close(z, r.at0) && close(o, r.at1) && trip < 5e-5 && rcI == 0 && pass < 1e-4,
                  "%-22s grey %.5f -> %.5f, 0 -> %+.5f, 1 -> %.4g; round trip %.1e; through the %s %.1e",
                  r.name, r.grey, g, z, o, trip, kGpu ? kGpu : "CPU", pass);
        }
    }

    // Coma and fringing on a lens that has nothing else, in linear light with plain averaging
    // (Highlight Boost 0), so each is a convolution whose result the optics formulas predict.
    auto traitLens = [](float coma, float fringe, float hue) {
        auto lens = std::make_shared<lc::Profile>();
        lens->id = "test:trait"; lens->name = "trait test"; lens->maxAperture = 2.0f;
        lens->hasCharacter = true;
        lens->character.coma = coma;
        lens->character.fringe = fringe;
        lens->character.fringeHue = hue;
        return lens;
    };
    auto traitSettings = [&](const lc::ProfilePtr& lens) {
        lc::FrameSettings f;
        f.width = W; f.height = H; f.rowStride = W * 4;
        f.encoding = lc::ENC_LINEAR;
        f.aperture = 2.0f; f.maxAperture = 2.0f;
        f.character.a = lens;
        f.defocus = 0.0f; f.focusMode = lc::FOCUS_UNIFORM;
        f.hlBoost = 0.0f;
        f.samples = 512;
        return f;
    };

    printf("Coma\n");
    {
        // One light at the centre, one 80% of the way to the top-right corner
        const int cxL = W / 2, cyL = H / 2;
        const int ox = cxL + (int)(0.8f * W / 2), oy = cyL + (int)(0.8f * H / 2);
        std::vector<float> scene((size_t)W * H * 4, 0.0f);
        for (size_t i = 0; i < (size_t)W * H; i++) scene[i * 4 + 3] = 1.0f;
        for (int n = 0; n < 2; n++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    float* q = &scene[((size_t)((n ? oy : cyL) + dy) * W + (n ? ox : cxL) + dx) * 4];
                    q[0] = q[1] = q[2] = 1.0f;
                }

        // Radial and tangential centroid of the green channel in a window around the off-axis light
        struct Blob { double sum, radial, tangential; };
        auto measure = [&](const std::vector<float>& img) {
            double hd = 0.5 * std::sqrt((double)W * W + (double)H * H);
            double rx = (ox - 0.5 * W) , ry = (oy - 0.5 * H);
            double rl = std::sqrt(rx * rx + ry * ry); rx /= rl; ry /= rl;
            (void)hd;
            double sum = 0, mx = 0, my = 0;
            for (int y = oy - 30; y <= oy + 30; y++)
                for (int x = ox - 30; x <= ox + 30; x++)
                {
                    if (x < 0 || y < 0 || x >= W || y >= H) continue;
                    double v = img[((size_t)y * W + x) * 4 + 1];
                    sum += v; mx += v * (x - ox); my += v * (y - oy);
                }
            Blob b; b.sum = sum; b.radial = (mx * rx + my * ry) / sum; b.tangential = (-mx * ry + my * rx) / sum;
            return b;
        };

        lc::FrameSettings c = traitSettings(traitLens(1.0f, 0.0f, 0.0f));
        lc::LCParams Pc = lc::buildParams(c);
        std::vector<float> out = renderCPU(Pc, scene);
        Blob in = measure(scene), b = measure(out);
        lc::LCParams dense = Pc; dense.adaptiveSamples = 0;   // all 512 samples
        Blob d = measure(renderCPU(dense, scene));
        // Field height of the light, measured from the optical centre the kernel uses
        double rr = std::hypot(ox - Pc.cx, oy - Pc.cy) * Pc.pxToRho;
        double C = Pc.comaPx * rr;   // mean displacement over an evenly lit pupil is C (2·E[ρ²] = 1)
        CHECK(Pc.comaPx > 0.0f && std::fabs(d.radial - in.radial - C) < 0.04 * C,
              "off-axis light moves outward by the coma coefficient (%.2f px, predicted %.2f px)", d.radial - in.radial, C);
        CHECK(std::fabs(b.radial - d.radial) < 0.04 * C, "the adaptive sample count lands within 4%% of that (%.2f px)", b.radial - in.radial);
        CHECK(std::fabs(b.tangential - in.tangential) < 0.1, "and not sideways (%.3f px)", b.tangential - in.tangential);
        CHECK(std::fabs(b.sum / in.sum - 1.0) < 0.03, "light is conserved (%.1f%% of the source)", 100.0 * b.sum / in.sum);
        double centreDiff = 0;
        for (int y = cyL - 6; y <= cyL + 6; y++)
            for (int x = cxL - 6; x <= cxL + 6; x++)
                centreDiff = std::max(centreDiff, (double)std::fabs(out[((size_t)y * W + x) * 4 + 1] - scene[((size_t)y * W + x) * 4 + 1]));
        CHECK(centreDiff < 0.02, "the light on the optical axis is untouched (max change %.4f)", centreDiff);

        c.character.a = traitLens(-1.0f, 0.0f, 0.0f);
        Blob neg = measure(renderCPU(lc::buildParams(c), scene));
        CHECK(neg.radial - in.radial < -0.9 * C, "negative coma points the comet inward (%.2f px)", neg.radial - in.radial);

        c.character.a = traitLens(1.0f, 0.0f, 0.0f);
        c.aperture = 4.0f;
        lc::LCParams f4 = lc::buildParams(c);
        CHECK(std::fabs(f4.comaPx / Pc.comaPx - 0.25f) < 1e-3f, "f/4 on an f/2 lens quarters the coma (%.2f px -> %.2f px)", Pc.comaPx, f4.comaPx);
        c.aperture = 2.0f;
        c.comaScale = 0.0f;
        CHECK(lc::buildParams(c).comaPx == 0.0f, "the Coma slider at 0 turns it off");

        std::vector<float> g(scene.size());
        int rcC = runGpu(Pc, scene.data(), g.data());
        double worst = 0;
        for (size_t i = 0; i < out.size(); i++) worst = std::max(worst, (double)std::fabs(out[i] - g[i]));
        if (kGpu) CHECK(rcC == 0 && worst < 2e-3, "CPU vs %s on the coma render: max |diff| %.2e", kGpu, worst);
        writePPM(outDir + "/coma_lights.ppm", out, W, H);
    }

    printf("Fringing\n");
    {
        // A bright square on a dark field, away from the centre
        const int sx = W / 2 + 180, sy = H / 2 + 60, half = 20;
        std::vector<float> scene((size_t)W * H * 4);
        for (size_t i = 0; i < (size_t)W * H; i++) { scene[i*4+0] = scene[i*4+1] = scene[i*4+2] = 0.02f; scene[i*4+3] = 1.0f; }
        for (int y = sy - half; y < sy + half; y++)
            for (int x = sx - half; x < sx + half; x++)
            {
                float* q = &scene[((size_t)y * W + x) * 4];
                q[0] = q[1] = q[2] = 4.0f;
            }
        auto px = [&](const std::vector<float>& img, int x, int y, int ch) { return (double)img[((size_t)y * W + x) * 4 + ch]; };
        auto total = [&](const std::vector<float>& img, int ch) {
            double t = 0;
            for (int y = sy - 60; y < sy + 60; y++) for (int x = sx - 60; x < sx + 60; x++) t += px(img, x, y, ch);
            return t;
        };

        lc::FrameSettings f = traitSettings(traitLens(0.0f, 1.0f, 0.0f));
        f.unbounded = true;      // this test frame is a quarter of UHD, so push the halo to a few pixels
        f.fringeScale = 6.0f;
        lc::LCParams Pf = lc::buildParams(f);
        std::vector<float> out = renderCPU(Pf, scene);
        double gMax = 0;
        for (size_t i = 0; i < (size_t)W * H; i++) gMax = std::max(gMax, (double)std::fabs(out[i * 4 + 1] - scene[i * 4 + 1]));
        CHECK(Pf.fringeRPx > 1.0f && Pf.fringeBPx > 1.0f && gMax < 1e-3, "green stays sharp (max change %.1e; red and blue spread %.1f px)", gMax, Pf.fringeRPx);
        // Two pixels outside the right-hand edge of the square, and two inside it
        int xo = sx + half + 1, xi = sx + half - 3;
        CHECK(px(out, xo, sy, 0) > 5.0 * px(out, xo, sy, 1) && px(out, xo, sy, 2) > 5.0 * px(out, xo, sy, 1),
              "a purple halo outside the bright edge (R %.2f G %.2f B %.2f)", px(out, xo, sy, 0), px(out, xo, sy, 1), px(out, xo, sy, 2));
        CHECK(px(out, xi, sy, 0) < px(out, xi, sy, 1) && px(out, xi, sy, 2) < px(out, xi, sy, 1),
              "the light it spreads comes from just inside the edge (R %.2f G %.2f B %.2f)", px(out, xi, sy, 0), px(out, xi, sy, 1), px(out, xi, sy, 2));
        CHECK(std::fabs(total(out, 0) / total(scene, 0) - 1.0) < 0.02 && std::fabs(total(out, 2) / total(scene, 2) - 1.0) < 0.02,
              "red and blue light is conserved (%.1f%%, %.1f%%)", 100.0 * total(out, 0) / total(scene, 0), 100.0 * total(out, 2) / total(scene, 2));

        f.character.a = traitLens(0.0f, 1.0f, 1.0f);
        lc::LCParams Pb = lc::buildParams(f);
        std::vector<float> blue = renderCPU(Pb, scene);
        CHECK(Pb.fringeRPx == 0.0f && std::fabs(px(blue, xo, sy, 0) - px(scene, xo, sy, 0)) < 1e-3 && px(blue, xo, sy, 2) > 5.0 * px(blue, xo, sy, 1),
              "Fringing Colour 1 spreads blue only (R %.2f G %.2f B %.2f)", px(blue, xo, sy, 0), px(blue, xo, sy, 1), px(blue, xo, sy, 2));

        std::vector<float> g(scene.size());
        int rcF = runGpu(Pf, scene.data(), g.data());
        double worst = 0;
        for (size_t i = 0; i < out.size(); i++) worst = std::max(worst, (double)std::fabs(out[i] - g[i]));
        if (kGpu) CHECK(rcF == 0 && worst < 5e-3, "CPU vs %s on the fringing render: max |diff| %.2e", kGpu, worst);
        writePPM(outDir + "/fringe_square.ppm", out, W, H);
    }

    printf("Lens browser\n");
    {
        lc::BrowserRequest req;
        req.title = "Choose Lens";
        req.aperture = 2.0f;
        lc::BrowserModel m(req);
        m.filter(m.categoryIndex(lc::kCategoryAll), "");
        CHECK(m.rowCount() == lib.size() && m.categoryCount() > 10, "%zu lenses listed under %zu categories", m.rowCount(), m.categoryCount());
        m.filter(m.categoryIndex(lc::kCategoryPresets), "");
        bool presetsOk = m.rowCount() > 5;
        for (size_t r = 0; r < m.rowCount(); r++) presetsOk = presetsOk && m.rowProfile(r)->source == "builtin";
        CHECK(presetsOk, "%s: %zu built-in presets", lc::kCategoryPresets, m.rowCount());
        m.filter(m.categoryIndex("Sigma"), "85");
        bool sigmaOk = m.rowCount() > 0;
        for (size_t r = 0; r < m.rowCount(); r++)
            sigmaOk = sigmaOk && m.rowProfile(r)->maker == "Sigma" && m.cell(r, lc::COL_NAME).find("85") != std::string::npos;
        CHECK(sigmaOk, "Sigma + \"85\": %zu lenses, first \"%s\"", m.rowCount(), m.rowCount() ? m.cell(0, lc::COL_NAME).c_str() : "");
        m.filter(0, "helios 44");
        int row = m.rowOf("builtin:Helios 44-2 58mm (character)");
        CHECK(row == 0 && m.cell(0, lc::COL_DATA).find("Bokeh") != std::string::npos, "\"helios 44\" lists the preset first (row %d, %s, %s)",
              row, m.rowCount() ? m.cell(0, lc::COL_FOCAL).c_str() : "", m.rowCount() ? m.cell(0, lc::COL_DATA).c_str() : "");

        // The Windows browser's preview is drawn in software; render it here too for a visual check
        const int PW = 300, PH = 700;
        std::vector<unsigned char> bgra((size_t)PW * PH * 4);
        std::vector<lc::PreviewText> texts;
        lc::renderPreview(helios.get(), 2.0f, PW, PH, 1.0f, bgra.data(), texts);
        std::vector<float> img((size_t)PW * PH * 4);
        for (int y = 0; y < PH; y++)   // writePPM expects bottom-up RGB
            for (int x = 0; x < PW; x++)
                for (int c = 0; c < 3; c++)
                    img[((size_t)(PH - 1 - y) * PW + x) * 4 + c] = bgra[((size_t)y * PW + x) * 4 + 2 - c] / 255.0f;
        writePPM(outDir + "/browser_preview_sw.ppm", img, PW, PH);
        CHECK(texts.size() == 6, "software preview: %zu text blocks, written to %s/browser_preview_sw.ppm", texts.size(), outDir.c_str());
    }
#ifdef __APPLE__
    {
        lc::BrowserRequest req;
        req.title = "Choose Lens";
        req.aperture = 2.0f;
        bool a = lc::snapshotLensBrowser(req, "All Lenses", "", "builtin:Helios 44-2 58mm (character)", outDir + "/browser_all.png");
        bool b = lc::snapshotLensBrowser(req, "Character Presets", "", "builtin:Petzval 85mm (character)", outDir + "/browser_presets.png");
        bool c = lc::snapshotLensBrowser(req, "Sigma", "85", "", outDir + "/browser_search.png");
        CHECK(a && b && c, "browser rendered offscreen to %s/browser_*.png", outDir.c_str());
    }
#endif

    // Real-lens settings, no defocus: vintage presets should still show soft, swirly corners
    {
        lc::FrameSettings e = s;
        for (lc::Slot* sl : {&e.distortion, &e.ca, &e.vignetting, &e.character}) sl->overdrive = 1.0f;
        e.defocus = 0.0f;
        for (const char* id : {"builtin:Helios 44-2 58mm (character)", "builtin:Petzval 85mm (character)"})
        {
            lc::ProfilePtr lens = lib.findById(id);
            for (lc::Slot* sl : {&e.distortion, &e.ca, &e.vignetting, &e.character}) sl->a = lens;
            std::vector<float> out(chart.size());
            runGpu(lc::buildParams(e), chart.data(), out.data());
            std::string name = std::string(id).find("Petzval") != std::string::npos ? "petzval" : "helios";
            writePPM(outDir + "/edges_" + name + "_defocus0.ppm", out, W, H);
        }
    }

    writePPM(outDir + "/selftest_before.ppm", chart, W, H);
    writePPM(outDir + "/selftest_after_cpu.ppm", cpu, W, H);
    if (rc == 0 && kGpu) writePPM(outDir + "/selftest_after_gpu.ppm", gpu, W, H);

    printf(s_Failures ? "\n%d check(s) failed\n" : "\nAll checks passed\n", s_Failures);
    return s_Failures ? 1 : 0;
}
