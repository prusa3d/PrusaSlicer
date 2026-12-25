#include "Slic3r/Biz/Algorithms/ColorMatching.hpp"

#include <prusa_fdm_mixer/prusa_fdm_mixer.hpp>

#include <algorithm>
#include <tuple>

namespace Slic3r::Biz::Algorithms::ColorMatching {

namespace {

prusa_fdm_mixer::LAB to_lab(const Domain::ColorRGB& color)
{
    return prusa_fdm_mixer::rgb_to_lab({color.r_uchar(), color.g_uchar(), color.b_uchar()});
}

struct Pair
{
    double difference;
    std::size_t color;
    std::size_t target;

    // Equally similar pairs are ordered by the indices, so the result does not depend on the sort.
    bool operator<(const Pair& rhs) const
    {
        return std::tie(difference, color, target)
            < std::tie(rhs.difference, rhs.color, rhs.target);
    }
};

} // namespace

double color_difference(const Domain::ColorRGB& lhs, const Domain::ColorRGB& rhs)
{
    return prusa_fdm_mixer::delta_e_2000(to_lab(lhs), to_lab(rhs));
}

std::vector<std::size_t> match_colors(
    const std::vector<Domain::ColorRGB>& colors,
    const std::vector<Domain::ColorRGB>& targets
)
{
    if (targets.empty()) {
        return {};
    }

    std::vector<Pair> pairs;
    pairs.reserve(colors.size() * targets.size());
    for (std::size_t color = 0; color < colors.size(); ++color) {
        for (std::size_t target = 0; target < targets.size(); ++target) {
            pairs.push_back({color_difference(colors[color], targets[target]), color, target});
        }
    }
    std::ranges::sort(pairs, std::less{});

    const std::size_t unassigned = targets.size();
    std::vector<std::size_t> result(colors.size(), unassigned);
    std::vector<bool> taken(targets.size(), false);
    for (const Pair& pair : pairs) {
        if (result[pair.color] == unassigned && !taken[pair.target]) {
            result[pair.color] = pair.target;
            taken[pair.target] = true;
        }
    }
    // The pairs are sorted, so the first one of a color holds its most similar target.
    for (const Pair& pair : pairs) {
        if (result[pair.color] == unassigned) {
            result[pair.color] = pair.target;
        }
    }
    return result;
}

} // namespace Slic3r::Biz::Algorithms::ColorMatching
