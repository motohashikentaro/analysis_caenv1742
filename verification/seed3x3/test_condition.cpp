#include "../../include/reconstruction_conditions.h"
#include "../../include/alignment_data.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void Require(bool ok, const char* message){
    if(!ok) throw std::runtime_error(message);
}
void Check(const std::vector<PixelHit>& hits, PixelLayer layer, double ix, double iy){
    const auto p = ReconstructionConditions::Seed3x3ChargeJps2026Alignment.condition(hits, layer);
    const Jps2026AlignmentDutData a;
    const double x = (ix - 1.5) * 0.5 - (layer == PixelLayer::Front ? a.front_x : a.back_x);
    const double y = (iy - 1.5) * 0.5 - (layer == PixelLayer::Front ? a.front_y : a.back_y);
    Require(p && std::abs(p->x - x) < 1e-12 && std::abs(p->y - y) < 1e-12,
            "Unexpected centroid or alignment");
}
}

int main(){
    // All nine spatial positions contribute, including diagonals and historically flagged channels.
    std::vector<PixelHit> nine;
    for(int x = 0; x < 3; ++x){
        for(int y = 0; y < 3; ++y) nine.push_back({{x, y}, x == 1 && y == 1 ? 100.0 : 10.0, -30.0});
    }
    // A distant hit with larger peak amplitude must neither become the seed nor enter the centroid.
    nine.push_back({{3, 3}, 99.0, -1000.0});
    Check(nine, PixelLayer::Front, 1.0, 1.0);
    Check(nine, PixelLayer::Back, 1.0, 1.0);
    nine[0].charge = 20.0;
    Check(nine, PixelLayer::Front, 180.0 / 190.0, 180.0 / 190.0);
    std::reverse(nine.begin(), nine.end());
    Check(nine, PixelLayer::Front, 180.0 / 190.0, 180.0 / 190.0);

    // Edge pixels and missing channels do not require padding or a full nine-hit neighborhood.
    Check({{{0, 0}, 10.0, -30.0}, {{1, 1}, 5.0, -30.0}, {{2, 2}, 9.0, -30.0}},
          PixelLayer::Front, 1.0 / 3.0, 1.0 / 3.0);
    const std::vector<PixelHit> tie{{{0, 0}, 10.0, -30.0}, {{2, 2}, 10.0, -30.0},
                                    {{3, 3}, 1.0, -30.0}, {{0, 1}, 1.0, -30.0}};
    Check(tie, PixelLayer::Front, 23.0 / 11.0, 23.0 / 11.0);

    const auto fn = ReconstructionConditions::Seed3x3ChargeJps2026Alignment.condition;
    Require(!fn({}, PixelLayer::Front), "Empty input accepted");
    Require(!fn({{{1, 1}, 1.0, -30.0}}, PixelLayer::Front), "Single region hit accepted");
    Require(!fn({{{0, 0}, 2.0, -30.0}, {{3, 3}, 1.0, -30.0}}, PixelLayer::Front), "Isolated seed accepted");
    Require(!fn({{{1, 1}, 0.0, -30.0}, {{1, 2}, 0.0, -30.0}}, PixelLayer::Front), "Zero sum accepted");
    Require(!fn({{{1, 1}, 2.0, -30.0}, {{1, 2}, -1.0, -30.0}}, PixelLayer::Front), "Negative charge accepted");
    Require(!fn({{{1, 1}, 2.0, -30.0}, {{1, 2}, std::numeric_limits<double>::quiet_NaN(), -30.0}},
                PixelLayer::Front), "NaN accepted");
    Require(!fn({{{1, 1}, 2.0, -30.0}, {{4, 2}, 1.0, -30.0}}, PixelLayer::Front), "Invalid pixel accepted");
    Require(!fn({{{1, 1}, 2.0, -30.0}, {{1, 1}, 1.0, -30.0}}, PixelLayer::Front), "Duplicate pixel accepted");

    // Legacy conditions retain their original numerical alignment.
    const std::vector<PixelHit> pair{{{1, 1}, 2.0, -30.0}, {{2, 2}, 1.0, -30.0}};
    const auto legacy = ReconstructionConditions::ShowerSeedIncludeDeadch.condition(pair, PixelLayer::Front);
    const AlignmentData old;
    Require(legacy && std::abs(legacy->x - ((4.0 / 3.0 - 1.5) * 0.5 - old.front_x)) < 1e-12,
            "Legacy condition changed");
    std::cout << "Seed3x3: nine-hit support, diagonals, charge seed, edge/missing channels, ties, invalid input and legacy alignment passed\n";
}
