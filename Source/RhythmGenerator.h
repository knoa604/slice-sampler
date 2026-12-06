#pragma once
// Rhythm + slice-selection algorithms. Plain C++ (no JUCE) so it can be unit-tested anywhere.
#include <string>
#include <vector>

namespace rhythm
{
    enum class Algorithm { Euclidean = 0, Library, Cellular, Probability, Sequence };
    enum class Order { InOrder = 0, Reverse, PingPong, Random, RandomWalk, Stutter, OriginalPosition };

    struct Params
    {
        int steps = 16;          // pattern length (1..32)
        int hits = 5;            // hits (Euclid / Probability / Golden ratio) or generations (Cellular)
        int rotation = 0;        // shift the pattern right by this many steps
        int preset = 0;          // sub-choice, see presetNames()
        float variation = 0.f;   // 0..1 chance of mutating steps after generating
        unsigned seed = 1;
    };

    struct Lane
    {
        std::vector<bool> hit;   // size == steps
        std::vector<float> vel;  // size == steps, 0..1
    };

    struct PoolItem
    {
        int slot = 0;            // which sample
        int slice = 0;           // slice index inside that sample
        double pos = 0.0;        // where the slice sits in its sample, 0..1
    };

    // Bjorklund's algorithm: spreads `pulses` hits as evenly as possible over `steps`.
    std::vector<bool> euclid (int pulses, int steps);
    std::vector<bool> rotated (const std::vector<bool>&, int amount);

    std::vector<std::string> presetNames (Algorithm);

    // layer = lane index when filling several lanes at once ("layered"): later layers get thinner,
    // shifted versions of the pattern (or later generations, for the cellular automaton).
    Lane generateLane (Algorithm, const Params&, int layer, bool layered);

    // For every hit, choose which pool item (slice) plays. Returns indices into `pool` (-1 if pool empty).
    std::vector<int> pickPool (Order, const std::vector<int>& hitSteps, const std::vector<PoolItem>& pool,
                               int steps, unsigned seed);
}
