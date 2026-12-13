#include <gtest/gtest.h>
#include <common.h>
#include "molvis/CubicSpline.hpp"

#include <vector>

using molvis::CubicSpline;
using qlib::Vector4D;

namespace {

const double TOL = 1.0e-9;

void expectNear(const Vector4D &a, const Vector4D &b, const char *what, int k)
{
    EXPECT_NEAR((a - b).length(), 0.0, TOL) << what << " at " << k;
}

// Knots with unequal chord lengths, not in a plane
std::vector<Vector4D> samplePoints()
{
    return {Vector4D(0.0, 0.0, 0.0), Vector4D(1.0, 0.5, 0.0), Vector4D(4.0, 2.0, 1.0),
            Vector4D(4.5, 6.0, 3.0), Vector4D(9.0, 7.0, -2.0)};
}

void setPoints(CubicSpline &spl, const std::vector<Vector4D> &pts)
{
    spl.setSize(int(pts.size()));
    for (int i = 0; i < int(pts.size()); ++i)
        spl.setPoint(i, pts[i]);
}

// The curve passes through the knots, and the first and second derivatives per
// chord length are continuous at the inner knots. The left side of a knot is
// the right end of the previous interval: interpolate() cannot evaluate it.
void expectC2ThroughKnots(CubicSpline &spl, const std::vector<Vector4D> &pts)
{
    const int nseg = int(pts.size()) - 1;
    for (int k = 0; k < nseg; ++k) {
        Vector4D v0, v1;
        ASSERT_TRUE(spl.interpolateSeg(k, 0.0, &v0));
        ASSERT_TRUE(spl.interpolateSeg(k, 1.0, &v1));
        expectNear(v0, pts[k], "start of interval", k);
        expectNear(v1, pts[k + 1], "end of interval", k);
    }
    for (int k = 1; k < nseg; ++k) {
        const double hl = (pts[k] - pts[k - 1]).length();
        const double hr = (pts[k + 1] - pts[k]).length();
        Vector4D v, dl, ddl, dr, ddr;
        spl.interpolateSeg(k - 1, 1.0, &v, &dl, &ddl);
        spl.interpolateSeg(k, 0.0, &v, &dr, &ddr);
        expectNear(dl.scale(1.0 / hl), dr.scale(1.0 / hr), "1st derivative", k);
        expectNear(ddl.scale(1.0 / (hl * hl)), ddr.scale(1.0 / (hr * hr)), "2nd derivative", k);
    }
}

}  // namespace

// The natural spline (the default end conditions) is what the tube and ribbon
// axes are made of: knots, C2 continuity and zero curvature at both ends
// determine it, so this pins the curve across changes of the solver.
TEST(CubicSpline, NaturalEndConditions)
{
    const std::vector<Vector4D> pts = samplePoints();
    CubicSpline spl;
    setPoints(spl, pts);
    ASSERT_TRUE(spl.generate());

    expectC2ThroughKnots(spl, pts);

    const int nlast = int(pts.size()) - 2;
    Vector4D v, dv, ddv;
    spl.interpolateSeg(0, 0.0, &v, &dv, &ddv);
    expectNear(ddv, Vector4D(), "2nd derivative of the start", 0);
    spl.interpolateSeg(nlast, 1.0, &v, &dv, &ddv);
    expectNear(ddv, Vector4D(), "2nd derivative of the end", nlast);
}

// Two points with both end derivatives are the cubic Bezier curve of the same
// end positions and derivatives: DisoRenderer draws a gap without points in
// between with it, and those dots must stay where the Bezier put them.
TEST(CubicSpline, TwoClampedPointsAreBezier)
{
    const Vector4D p0(1.0, 2.0, 3.0), p1(6.0, 0.0, 4.0);
    const Vector4D d0(9.0, 12.0, -3.0), d1(-6.0, 15.0, 3.0);

    CubicSpline spl;
    setPoints(spl, {p0, p1});
    spl.setStartDeriv(d0);
    spl.setEndDeriv(d1);
    ASSERT_TRUE(spl.generate());

    const Vector4D c1 = p0 + d0.scale(1.0 / 3.0);
    const Vector4D c2 = p1 - d1.scale(1.0 / 3.0);
    int k = 0;
    for (double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const double it = 1.0 - t;
        const Vector4D bez = p0.scale(it * it * it) + c1.scale(3.0 * t * it * it) +
                             c2.scale(3.0 * t * t * it) + p1.scale(t * t * t);
        Vector4D v;
        ASSERT_TRUE(spl.interpolate(t, &v));
        expectNear(v, bez, "Bezier position", k++);
    }
}

// With points in between, the clamped spline still passes through all of
// them with C2 continuity, and the end derivatives are the given ones per
// whole-curve parameter (so they do not depend on how the curve is divided).
TEST(CubicSpline, ClampedThroughInnerPoints)
{
    const std::vector<Vector4D> pts = samplePoints();
    const Vector4D d0(3.0, -6.0, 9.0), d1(12.0, 3.0, -6.0);

    CubicSpline spl;
    setPoints(spl, pts);
    spl.setStartDeriv(d0);
    spl.setEndDeriv(d1);
    ASSERT_TRUE(spl.generate());

    expectC2ThroughKnots(spl, pts);

    const int nseg = int(pts.size()) - 1;
    double totlen = 0.0;
    for (int k = 0; k < nseg; ++k)
        totlen += (pts[k + 1] - pts[k]).length();
    const double h0 = (pts[1] - pts[0]).length();
    const double h1 = (pts[nseg] - pts[nseg - 1]).length();

    // (interpolateSeg gives the derivative per interval parameter)
    Vector4D v, dv;
    spl.interpolateSeg(0, 0.0, &v, &dv);
    expectNear(dv, d0.scale(h0 / totlen), "start derivative", 0);
    spl.interpolateSeg(nseg - 1, 1.0, &v, &dv);
    expectNear(dv, d1.scale(h1 / totlen), "end derivative", nseg - 1);
}
