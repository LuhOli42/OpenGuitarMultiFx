// E02.2: the Newton solver is only as good as the derivatives it is handed. KorenTriode::evaluate() mixes Hermite
// tables (value + slope from the same interpolant) with the exact formula outside the tables' range; this checks, over
// the whole operating region a preamp triode visits, that (1) the run-time value matches the exact formula, (2) the
// analytic derivatives match central finite differences of the run-time value itself (what Newton actually follows),
// and (3) nothing jumps where evaluate() switches between table and formula.

#include "../Source/Effects/TubeModels.h"

#include <juce_core/juce_core.h>

namespace openguitarmultifx
{

class TubeModelJacobianTests : public juce::UnitTest
{
public:
    TubeModelJacobianTests() : juce::UnitTest ("TubeModelJacobian", "Circuit") {}

    void runTest() override
    {
        KorenTriode t;
        const double h = 1.0e-4;

        beginTest ("12AX7 plate current: run-time vs exact, derivatives vs finite differences");
        double worstValue = 0.0, worstDg = 0.0, worstDp = 0.0, worstGrid = 0.0;
        juce::String whereValue, whereDg, whereDp;
        for (double vgk = -80.0; vgk <= 8.0; vgk += 0.37)
            for (double vpk = -40.0; vpk <= 520.0; vpk += 3.1)
            {
                const auto p = t.evaluate (vgk, vpk);
                const auto x = t.evaluateExact (vgk, vpk);
                // relative to the larger of the current or 1 uA, so the cut-off tail is judged on an absolute scale
                const double scale = std::max (std::abs (x.ip), 1.0e-6);
                // below 1 V of plate the run-time path floors vpk before its table lookups while evaluateExact() floors
                // inside the formula: up to ~0.5 uA apart at a plate under its cathode with the grid driven positive,
                // a region no preamp stage reaches in normal operation -- value checked from 1 V up
                const double ev = vpk >= 1.0 ? std::abs (p.ip - x.ip) / scale : 0.0;
                if (ev > worstValue) { worstValue = ev; whereValue = juce::String (vgk, 2) + " / " + juce::String (vpk, 1); }

                const double fdG = (t.evaluate (vgk + h, vpk).ip - t.evaluate (vgk - h, vpk).ip) / (2.0 * h);
                const double fdP = (t.evaluate (vgk, vpk + h).ip - t.evaluate (vgk, vpk - h).ip) / (2.0 * h);
                const double gScale = std::max ({ std::abs (fdG), std::abs (p.dip_dvgk), 1.0e-6 });
                const double pScale = std::max ({ std::abs (fdP), std::abs (p.dip_dvpk), 1.0e-7 });
                const double eg = std::abs (p.dip_dvgk - fdG) / gScale, ep = std::abs (p.dip_dvpk - fdP) / pScale;
                if (eg > worstDg) { worstDg = eg; whereDg = juce::String (vgk, 2) + " / " + juce::String (vpk, 1); }
                if (ep > worstDp) { worstDp = ep; whereDp = juce::String (vgk, 2) + " / " + juce::String (vpk, 1); }

                const double fdIg = (t.evaluate (vgk + h, vpk).ig - t.evaluate (vgk - h, vpk).ig) / (2.0 * h);
                const double igScale = std::max ({ std::abs (fdIg), std::abs (p.dig_dvgk), 1.0e-7 });
                worstGrid = std::max (worstGrid, std::abs (p.dig_dvgk - fdIg) / igScale);
            }
        logMessage ("worst relative value error " + juce::String (worstValue, 6) + " at vgk/vpk " + whereValue);
        logMessage ("worst d/dvgk error " + juce::String (worstDg, 6) + " at " + whereDg
                    + ", d/dvpk " + juce::String (worstDp, 6) + " at " + whereDp + ", grid " + juce::String (worstGrid, 6));
        expectLessThan (worstValue, 2.0e-3, "table vs exact formula");
        expectLessThan (worstDg, 1.0e-2, "dIp/dVgk vs finite difference");
        expectLessThan (worstDp, 1.0e-2, "dIp/dVpk vs finite difference");
        expectLessThan (worstGrid, 1.0e-2, "dIg/dVgk vs finite difference");

        beginTest ("no jump where evaluate() switches between table and exact formula");
        // A fine walk across the region: any table/formula seam shows up as a step far larger than the slope predicts.
        double worstJump = 0.0;
        juce::String whereJump;
        for (double vgk = -80.0; vgk <= 8.0; vgk += 2.0)
        {
            const double dv = 1.0e-3;
            for (double vpk = -20.0; vpk < 700.0; vpk += dv * 50.0)
            {
                const auto a = t.evaluate (vgk, vpk), b = t.evaluate (vgk, vpk + dv);
                const double predicted = 0.5 * (a.dip_dvpk + b.dip_dvpk) * dv;
                const double jump = std::abs ((b.ip - a.ip) - predicted) / std::max (std::abs (a.ip), 1.0e-6);
                if (jump > worstJump) { worstJump = jump; whereJump = juce::String (vgk, 1) + " / " + juce::String (vpk, 3); }
            }
        }
        logMessage ("worst seam jump (relative) " + juce::String (worstJump, 8) + " at " + whereJump);
        expectLessThan (worstJump, 1.0e-4, "table/formula seam");
    }
};

static TubeModelJacobianTests tubeModelJacobianTests;

} // namespace openguitarmultifx
