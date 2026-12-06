#include "RhythmGenerator.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace rhythm
{
namespace
{
    struct Pattern { const char* name; const char* steps; };

    // Traditional timelines (see G. Toussaint, "The Euclidean Algorithm Generates Traditional Musical
    // Rhythms") plus a few basic drum placements. Shorter patterns are tiled across the lane.
    const Pattern kPatterns[] = {
        { "Four on the floor",  "x...x...x...x..." },
        { "Backbeat (2 and 4)", "....x.......x..." },
        { "Offbeat 8ths",       "..x...x...x...x." },
        { "Tresillo (3-3-2)",   "x..x..x." },
        { "Cinquillo",          "x.xx.xx." },
        { "Son clave 3-2",      "x..x..x...x.x..." },
        { "Rumba clave 3-2",    "x..x...x..x.x..." },
        { "Bossa nova clave",   "x..x..x...x..x.." },
        { "Shiko",              "x...x.x...x.x..." },
        { "Gahu",               "x..x..x...x...x." },
        { "Soukous",            "x..x..x...xx...." },
    };

    const int   kRules[]     = { 30, 90, 110, 45, 150, 18 };
    const char* kRuleNames[] = { "Rule 30 (chaotic)", "Rule 90 (fractal)", "Rule 110 (complex)",
                                 "Rule 45", "Rule 150 (XOR)", "Rule 18" };
    const char* kProbNames[] = { "Straight (downbeats)", "Syncopated (offbeats)", "Flat (even)" };
    const char* kSeqNames[]  = { "Thue-Morse", "Fibonacci word", "Golden ratio" };

    template <class T, size_t N> constexpr int count (const T (&)[N]) { return (int) N; }

    float accent (int i) { return i % 4 == 0 ? 1.0f : (i % 2 == 0 ? 0.85f : 0.72f); }

    float probWeight (int preset, int i)
    {
        switch (preset)
        {
            case 1:  return i % 4 == 2 ? 1.0f : (i % 2 == 1 ? 0.6f : (i % 8 == 0 ? 0.4f : 0.3f));
            case 2:  return 0.5f;
            default: return i % 16 == 0 ? 1.0f : i % 8 == 0 ? 0.9f : i % 4 == 0 ? 0.75f : i % 2 == 0 ? 0.45f : 0.2f;
        }
    }

    int parityOfBits (unsigned x) { int c = 0; for (; x; x >>= 1) c += (int) (x & 1u); return c & 1; }
}

//==============================================================================
std::vector<bool> euclid (int pulses, int steps)
{
    if (steps <= 0) return {};
    pulses = std::max (0, std::min (pulses, steps));
    if (pulses == 0) return std::vector<bool> ((size_t) steps, false);

    using Seq = std::vector<bool>;
    std::vector<Seq> a ((size_t) pulses, Seq { true });
    std::vector<Seq> b ((size_t) (steps - pulses), Seq { false });

    while (b.size() > 1)
    {
        const size_t m = std::min (a.size(), b.size());
        for (size_t i = 0; i < m; ++i)
            a[i].insert (a[i].end(), b[i].begin(), b[i].end());

        std::vector<Seq> rest;
        if (a.size() > b.size()) rest.assign (a.begin() + (long) m, a.end());
        else                     rest.assign (b.begin() + (long) m, b.end());
        a.resize (m);
        b = rest;
    }

    Seq out;
    for (auto& s : a) out.insert (out.end(), s.begin(), s.end());
    for (auto& s : b) out.insert (out.end(), s.begin(), s.end());
    return out;
}

std::vector<bool> rotated (const std::vector<bool>& v, int amount)
{
    const int n = (int) v.size();
    if (n == 0) return v;
    std::vector<bool> out (v.size());
    const int r = ((amount % n) + n) % n;
    for (int i = 0; i < n; ++i) out[(size_t) ((i + r) % n)] = v[(size_t) i];
    return out;
}

std::vector<std::string> presetNames (Algorithm a)
{
    std::vector<std::string> out;
    switch (a)
    {
        case Algorithm::Library:     for (auto& p : kPatterns) out.push_back (p.name); break;
        case Algorithm::Cellular:    for (auto* n : kRuleNames) out.push_back (n); break;
        case Algorithm::Probability: for (auto* n : kProbNames) out.push_back (n); break;
        case Algorithm::Sequence:    for (auto* n : kSeqNames)  out.push_back (n); break;
        default: break;
    }
    return out;
}

//==============================================================================
Lane generateLane (Algorithm alg, const Params& p, int layer, bool layered)
{
    const int n = std::max (1, std::min (p.steps, 32));
    std::mt19937 rng (p.seed * 2654435761u + (unsigned) layer * 40503u + (unsigned) alg * 977u + 12345u);
    auto uni = [&rng] { return std::uniform_real_distribution<float> (0.f, 1.f) (rng); };

    static const float kScale[4] = { 1.0f, 0.5f, 0.75f, 0.35f };
    const float scale = layered ? kScale[std::max (0, std::min (layer, 3))] : 1.0f;
    const int hits = std::max (1, std::min ((int) std::lround ((float) p.hits * scale), n));
    int rot = p.rotation + (layered ? layer * std::max (1, n / 8) : 0);
    rot = ((rot % n) + n) % n;

    std::vector<bool> mask ((size_t) n, false);
    std::vector<float> vel ((size_t) n);
    for (int i = 0; i < n; ++i) vel[(size_t) i] = accent (i);

    switch (alg)
    {
        case Algorithm::Euclidean:
        {
            mask = rotated (euclid (hits, n), rot);
            break;
        }
        case Algorithm::Library:
        {
            const auto& pat = kPatterns[std::max (0, std::min (p.preset, count (kPatterns) - 1))];
            const std::string s = pat.steps;
            for (int i = 0; i < n; ++i) mask[(size_t) i] = s[(size_t) i % s.size()] == 'x';
            mask = rotated (mask, rot);
            break;
        }
        case Algorithm::Cellular:
        {
            const int rule = kRules[std::max (0, std::min (p.preset, count (kRules) - 1))];
            const int gens = std::max (1, p.hits) + (layered ? layer : 0);
            std::vector<bool> row ((size_t) n, false);
            bool any = false;
            for (int i = 0; i < n; ++i) { row[(size_t) i] = uni() < 0.3f; any = any || row[(size_t) i]; }
            if (! any) row[(size_t) (n / 2)] = true;

            for (int g = 0; g < gens; ++g)
            {
                std::vector<bool> next ((size_t) n, false);
                for (int i = 0; i < n; ++i)
                {
                    const int l = row[(size_t) ((i + n - 1) % n)], c = row[(size_t) i], r = row[(size_t) ((i + 1) % n)];
                    next[(size_t) i] = ((rule >> ((l << 2) | (c << 1) | r)) & 1) != 0;
                }
                row = next;
            }
            mask = rotated (row, rot);
            break;
        }
        case Algorithm::Probability:
        {
            std::vector<float> w ((size_t) n);
            for (int i = 0; i < n; ++i) w[(size_t) ((i + rot) % n)] = probWeight (p.preset, i);

            // weighted sampling without replacement (Efraimidis-Spirakis)
            std::vector<std::pair<float, int>> keys;
            for (int i = 0; i < n; ++i)
                keys.push_back ({ std::pow (std::max (uni(), 1.0e-6f), 1.0f / w[(size_t) i]), i });
            std::sort (keys.begin(), keys.end(), [] (auto& x, auto& y) { return x.first > y.first; });
            for (int k = 0; k < hits; ++k) mask[(size_t) keys[(size_t) k].second] = true;
            for (int i = 0; i < n; ++i) vel[(size_t) i] = 0.55f + 0.45f * w[(size_t) i];
            break;
        }
        case Algorithm::Sequence:
        {
            if (p.preset == 0)          // Thue-Morse: 0110 1001 1001 0110 ...
            {
                for (int i = 0; i < n; ++i) mask[(size_t) i] = parityOfBits ((unsigned) (i + rot)) == 1;
            }
            else if (p.preset == 1)     // Fibonacci word: 0 -> 01, 1 -> 0
            {
                std::string s = "0";
                while (s.size() < 128)
                {
                    std::string next;
                    for (char ch : s) next += (ch == '0') ? "01" : "0";
                    s = next;
                }
                for (int i = 0; i < n; ++i) mask[(size_t) i] = s[(size_t) (i + rot)] == '1';
            }
            else                        // golden-ratio (Beatty) spacing: even but never repeating
            {
                const double phi = 0.6180339887498949;
                std::vector<bool> m ((size_t) n, false);
                for (int i = 1; i <= hits; ++i)
                {
                    const double f = i * phi - std::floor (i * phi);
                    m[(size_t) std::min (n - 1, (int) std::floor (f * n))] = true;
                }
                mask = rotated (m, rot);
            }
            break;
        }
    }

    bool any = false;
    for (bool b : mask) any = any || b;
    if (! any) mask[(size_t) (rot % n)] = true;

    const float mutate = std::max (0.f, std::min (p.variation, 1.f)) * 0.25f;
    if (mutate > 0.f)
        for (int i = 0; i < n; ++i)
            if (uni() < mutate)
            {
                mask[(size_t) i] = ! mask[(size_t) i];
                if (mask[(size_t) i]) vel[(size_t) i] = 0.6f;
            }

    return { mask, vel };
}

//==============================================================================
std::vector<int> pickPool (Order order, const std::vector<int>& hitSteps, const std::vector<PoolItem>& pool,
                           int steps, unsigned seed)
{
    const int H = (int) hitSteps.size(), P = (int) pool.size();
    std::vector<int> out ((size_t) H, -1);
    if (H == 0 || P == 0) return out;

    std::mt19937 rng (seed * 2246822519u + 3266489917u);
    auto rnd = [&rng] (int mod) { return (int) (rng() % (unsigned) mod); };

    switch (order)
    {
        case Order::InOrder:
            for (int k = 0; k < H; ++k) out[(size_t) k] = k % P;
            break;

        case Order::Reverse:
            for (int k = 0; k < H; ++k) out[(size_t) k] = P - 1 - (k % P);
            break;

        case Order::PingPong:
        {
            const int period = std::max (1, 2 * P - 2);
            for (int k = 0; k < H; ++k) { const int m = k % period; out[(size_t) k] = m < P ? m : period - m; }
            break;
        }
        case Order::Random:
            for (int k = 0; k < H; ++k) out[(size_t) k] = rnd (P);
            break;

        case Order::RandomWalk:
        {
            int cur = rnd (P);
            for (int k = 0; k < H; ++k)
            {
                out[(size_t) k] = cur;
                cur = (((cur + rnd (5) - 2) % P) + P) % P;
            }
            break;
        }
        case Order::Stutter:
        {
            int k = 0;
            while (k < H)
            {
                const int cur = rnd (P), reps = 2 + rnd (3);
                for (int r = 0; r < reps && k < H; ++r) out[(size_t) k++] = cur;
            }
            break;
        }
        case Order::OriginalPosition:
        {
            // Each hit plays the slice that sat at the same relative position in its sample, so the
            // original groove is kept but the hit pattern changes. With several samples, hits take
            // turns between them.
            std::vector<int> slotsSeen;
            for (auto& it : pool)
                if (std::find (slotsSeen.begin(), slotsSeen.end(), it.slot) == slotsSeen.end())
                    slotsSeen.push_back (it.slot);

            for (int k = 0; k < H; ++k)
            {
                const int slot = slotsSeen[(size_t) k % slotsSeen.size()];
                const double target = (double) hitSteps[(size_t) k] / (double) std::max (1, steps);
                double bestD = 1e9;
                for (int i = 0; i < P; ++i)
                    if (pool[(size_t) i].slot == slot)
                    {
                        const double d = std::abs (pool[(size_t) i].pos - target);
                        if (d < bestD) { bestD = d; out[(size_t) k] = i; }
                    }
            }
            break;
        }
    }
    return out;
}

}
