#pragma once

#include <cmath>

namespace openguitarmultifx::tubeamp
{

/** E03.1: the output tubes' supply draw for a reducedOrder (behavioural) power stage.

    The behavioural path removes the power netlist, so it has no plate or screen currents to load the supply with, and
    every reduced amp used to hold its supply at idle: the screen, PI and preamp rails never sagged, and the reduced path
    lost the full model's playing-hard compression, attack overshoot and post-pause bloom (AmpFullVsReducedConsistency,
    AMP_DYNAMICS_SEQ=1).

    current (|drive|) is the instantaneous extra draw over idle, in amps, as a function of the power stage's input
    volts; the caller sums it per sample the way the full model sums the real pentode currents, so the supply netlist's
    own RC sections set every time constant. The shape a x^p / (1 + (x/xs)^p) is fitted per amp to the full model's
    mean supply current on settled sines (each amp's POWERCAL dev sweep): class AB draw grows faster than linear with
    drive and levels off once the tubes saturate. a = 0 keeps the supply at idle. */
struct ReducedSupplyLoad
{
    double milliAmps = 0.0; // a: extra mA at 1 V of drive (before the knee)
    double power = 1.0;     // p
    double kneeVolts = 1.0; // xs: drive where the draw levels off

    double current (double absDrive) const noexcept
    {
        if (milliAmps <= 0.0 || absDrive <= 0.0)
            return 0.0;
        const double xp = std::exp (power * std::log (absDrive));
        const double sp = std::exp (power * std::log (kneeVolts));
        return 1.0e-3 * milliAmps * xp / (1.0 + xp / sp);
    }
};

} // namespace openguitarmultifx::tubeamp
