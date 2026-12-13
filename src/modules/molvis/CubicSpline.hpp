// -*-Mode: C++;-*-
//
//  Cubic spline interpolator class (natural or clamped end conditions)
//

#ifndef CUBIC_SPLINE_HPP_INCLUDED
#define CUBIC_SPLINE_HPP_INCLUDED

#include "molvis.hpp"
#include <qlib/Vector4D.hpp>

namespace molvis {

using qlib::Vector4D;

class CubicSpline
{
private:
  std::vector<Vector4D> m_veclist;

  int m_nPoints;

  /// End conditions: first derivative at the start/end (see setStartDeriv())
  bool m_bStartDeriv;
  bool m_bEndDeriv;
  Vector4D m_startDeriv;
  Vector4D m_endDeriv;

  Vector4D *m_pCoeff0;
  Vector4D *m_pCoeff1;
  Vector4D *m_pCoeff2;
  Vector4D *m_pCoeff3;

public:
  CubicSpline();

  ~CubicSpline();

  /// reinitialization
  void cleanup();

  void setSize(int nsize) { m_veclist.resize(nsize); }

  /// accumlate interporation point
  void setPoint(int i, const Vector4D &vec) {
    m_veclist[i] = vec;
  }

  /// Set the first derivative at the start/end point as the end condition
  /// (clamped spline). The value is the derivative with respect to the
  /// whole-curve parameter u in [0,1], u = (chord length from the start) /
  /// (total chord length): two points with both of the derivatives make the
  /// cubic Bezier curve whose inner control points are p0+d0/3 and p1-d1/3.
  /// The default is the natural end condition (second derivative = 0).
  void setStartDeriv(const Vector4D &dv) {
    m_startDeriv = dv;
    m_bStartDeriv = true;
  }
  void setEndDeriv(const Vector4D &dv) {
    m_endDeriv = dv;
    m_bEndDeriv = true;
  }

  /// Back to the natural end conditions
  void clearEndDerivs() {
    m_bStartDeriv = m_bEndDeriv = false;
  }

  /// generate spline coeffs
  bool generate();

  /// perform interpolation
  bool interpolate(double f, Vector4D *vec,
                   Vector4D *dvec = NULL, Vector4D *ddvec = NULL);

  /// Evaluate the interval seg (0 .. getPoints()-2) at the local parameter
  /// f in [0,1]. The derivatives are those with respect to f.
  /// (interpolate() gives a knot to the interval on its right, so this is
  ///  the way to evaluate the right end of an interval.)
  bool interpolateSeg(int seg, double f, Vector4D *vec,
                      Vector4D *dvec = NULL, Vector4D *ddvec = NULL);

  /// get the number of data points
  int getPoints() const { return m_nPoints; }
};

}

#endif
