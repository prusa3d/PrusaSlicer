#pragma once

#include "Slic3r/Domain/Color.hpp"

#include <cstddef>
#include <vector>

namespace Slic3r::Biz::Algorithms::ColorMatching {

/**
 * @brief Perceptual difference of two colors (CIEDE2000), 0 for equal ones.
 */
double color_difference(const Domain::ColorRGB& lhs, const Domain::ColorRGB& rhs);

/**
 * @brief Assigns every color to the most similar target.
 *
 * The most similar pairs are assigned first and a target is not given to a second color as long as
 * another one is free, so similar colors stay distinguishable. Colors left without a free target
 * share the most similar one.
 *
 * @return Index of the target of every color, empty when there are no targets.
 */
std::vector<std::size_t> match_colors(
    const std::vector<Domain::ColorRGB>& colors,
    const std::vector<Domain::ColorRGB>& targets
);

} // namespace Slic3r::Biz::Algorithms::ColorMatching
