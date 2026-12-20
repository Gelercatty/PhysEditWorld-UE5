#pragma once

#include <algorithm>
#include <cmath>

// Engine-independent cost policy, shared by runtime and the executable regression test.
// Every finite pose has a score: geometric problems never veto a render job.
namespace FactoryCameraAdaptation
{
constexpr int MaxCandidateEvaluations = 1024;

struct Metrics
{
    double RootDistance = 180.0;
    double HeadDistance = 80.0;
    int Overlaps = 0;
    int VisibleTargets = 5;
    int TargetCount = 5;
    bool CameraSweepBlocked = false;
};

inline double Shortfall(double Distance, double Preferred)
{
    return std::clamp((Preferred - Distance) / Preferred, 0.0, 1.0);
}

inline double RiskCost(const Metrics& M)
{
    // Prefer an unembedded, usable view over matching the nominal framing exactly.
    // Clearance/occlusion are preferences, not minimum-distance acceptance gates.
    const double Occlusion = M.TargetCount > 0
        ? 1.0 - static_cast<double>(M.VisibleTargets) / M.TargetCount : 1.0;
    return M.Overlaps * 1000000.0
        + 20000.0 * (Shortfall(M.RootDistance, 120.0) + Shortfall(M.HeadDistance, 80.0))
        + 10000.0 * std::clamp(Occlusion, 0.0, 1.0)
        + (M.CameraSweepBlocked ? 500.0 : 0.0);
}

inline double Score(const Metrics& M, double NominalDistance, double PreviousDistance)
{
    // Bounded framing/continuity costs cannot overwhelm actual overlap penalties.
    return RiskCost(M) + 50.0 * Shortfall(M.RootDistance, 180.0)
        + std::min(NominalDistance, 1000.0) * 0.05
        + std::min(PreviousDistance * PreviousDistance / 100.0, 1000.0) * 0.15;
}
}
