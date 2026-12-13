#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

namespace openguitarmultifx::tubeamp
{

/**
    The behavioural power stage's saturating knee g(u) = u / (1 + |u|^N)^(1/N) and its integral G(u), tabulated once
    per knee sharpness N, for first-order antiderivative anti-aliasing (ADAA): the curve is static (memoryless) for a
    given rail, so g(u_n) can be replaced by its average over the step from u_(n-1) to u_n,

        y_n = (G(u_n) - G(u_(n-1))) / (u_n - u_(n-1)),

    which is the same value for slow signals and folds far less for the fast edges a sharp knee makes at 48 kHz
    (Parker, Zavalishin, Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time
    convolution", DAFx 2016). It also removes the two pow() calls per sample the direct curve costs.

    Shared by every amp's reducedOrder power stage (the Acoustic 360 pioneered it, #263); see docs/circuits/Oversampling.md
    for the measured effect per amp. The half-sample delay ADAA adds is irrelevant behind a power stage.

    Build the table off the audio thread: call KneeAdaa::forKnee (N) from prepare() once (the function-local static
    is constructed on first use).
*/
class KneeAdaa
{
public:
    static constexpr double maxU = 16.0;
    static constexpr int size = 4096;

    explicit KneeAdaa (double kneeN) : n (kneeN)
    {
        const double h = maxU / (double) size;
        for (int i = 0; i <= size; ++i)
            g[(size_t) i] = shape ((double) i * h, n);
        for (int i = 0; i < size; ++i)
        {
            const double a = (double) i * h;
            G[(size_t) i + 1] = G[(size_t) i] + h / 6.0 * (g[(size_t) i] + 4.0 * shape (a + 0.5 * h, n) + g[(size_t) i + 1]);
        }
    }

    /** One table per distinct knee: amps sharing an N share it. Not for the audio thread's first call. */
    template <int nTimes10>
    static const KneeAdaa& forKnee() noexcept
    {
        static const KneeAdaa table ((double) nTimes10 / 10.0);
        return table;
    }

    static double shape (double u, double kneeN) noexcept
    {
        return u / std::pow (1.0 + std::pow (std::abs (u), kneeN), 1.0 / kneeN);
    }

    /** g(u) from the table (linear interpolation; exact beyond maxU where g ~ sign(u)). */
    double value (double u) const noexcept
    {
        const double a = std::abs (u);
        if (a >= maxU)
            return std::copysign (g[size], u);
        const double pos = a * ((double) size / maxU);
        const int i = (int) pos;
        const double t = pos - (double) i;
        return std::copysign (g[(size_t) i] + t * (g[(size_t) i + 1] - g[(size_t) i]), u);
    }

    /** G(u) = integral of g from 0 to u (even in u): cubic Hermite between nodes (its slope is g, so G stays C1),
        continued with slope g(maxU) beyond the table. */
    double integral (double u) const noexcept
    {
        const double a = std::abs (u);
        if (a >= maxU)
            return G[size] + (a - maxU) * g[size];
        const double pos = a * ((double) size / maxU);
        const int i = (int) pos;
        const double t = pos - (double) i;
        const double h = maxU / (double) size;
        const double t2 = t * t, t3 = t2 * t;
        return (2.0 * t3 - 3.0 * t2 + 1.0) * G[(size_t) i] + (t3 - 2.0 * t2 + t) * h * g[(size_t) i]
             + (-2.0 * t3 + 3.0 * t2) * G[(size_t) i + 1] + (t3 - t2) * h * g[(size_t) i + 1];
    }

    /** First-order ADAA step from prevU to u. Near-equal inputs fall back to g at the midpoint (the limit of the
        difference quotient), so silence and DC never divide by ~0. */
    double step (double prevU, double u) const noexcept
    {
        const double du = u - prevU;
        if (std::abs (du) > 1.0e-6)
            return (integral (u) - integral (prevU)) / du;
        return value (0.5 * (u + prevU));
    }

private:
    double n;
    std::array<double, size + 1> G {}, g {};
};

} // namespace openguitarmultifx::tubeamp
