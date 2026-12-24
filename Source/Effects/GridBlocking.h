#pragma once

#include <cmath>

namespace openguitarmultifx::tubeamp
{

/** E03.1: blocking on a tube grid's input coupling cap, for reducedOrder (behavioural) power stages.

    Once the drive pulls a grid into conduction, the grid current charges the coupling cap and biases the grid more
    negative; the charge drains back through the grid leak once the drive stops reaching conduction. In the full netlists
    this is what makes a strong note compress after its first few milliseconds, the weak note right after it come back
    quieter until the cap drains, and the first note after a pause bloom (AmpFullVsReducedConsistency, AMP_DYNAMICS_SEQ +
    AMP_DYNSUPPLY: the LTP grid's mean moves 20+ V in the Bassman). A behavioural stage that only has a static curve has
    none of that.

    process (x) returns the grid's drive x minus the cap's charge and advances the charge:
        dv/dt = (x - v - vth) / tauCharge  (while x - v > vth, the grid conducts)  - v / tauDischarge
    vth, tauCharge and tauDischarge are fitted per amp against its own netlist (they lump the grid's conduction knee,
    the source impedance and the leak, which in the netlist also see the stage's other loads). */
struct GridBlocking
{
    double thresholdVolts = 1.0e9; // vth; huge = off
    double chargeMs = 10.0;
    double dischargeMs = 20.0;

    void prepare (double sampleRate) noexcept
    {
        const double dt = 1.0 / (sampleRate > 0.0 ? sampleRate : 48000.0);
        const double aOn = 1.0e3 / chargeMs + 1.0e3 / dischargeMs, aOff = 1.0e3 / dischargeMs;
        decayOn = std::exp (-aOn * dt);
        decayOff = std::exp (-aOff * dt);
        onShare = (1.0e3 / chargeMs) / aOn;
        charge = 0.0;
    }

    double process (double x) noexcept
    {
        const double g = x - charge;
        if (g > thresholdVolts)
            charge = (x - thresholdVolts) * onShare + (charge - (x - thresholdVolts) * onShare) * decayOn;
        else
            charge *= decayOff;
        return g;
    }

    double charge = 0.0;

private:
    double decayOn = 0.0, decayOff = 1.0, onShare = 0.0;
};

} // namespace openguitarmultifx::tubeamp
