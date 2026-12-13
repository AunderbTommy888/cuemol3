// -*-Mode: C++;-*-
//
//  Natural (cubic) spline interpolator class
//
//  $Id: CubicSpline.cpp,v 1.2 2009/09/23 15:27:48 rishitani Exp $

#include <common.h>
#include "molvis.hpp"

#include "CubicSpline.hpp"

using namespace molvis;

CubicSpline::CubicSpline()
     : m_nPoints(0), m_bStartDeriv(false), m_bEndDeriv(false),
       m_pCoeff0(NULL), m_pCoeff1(NULL), m_pCoeff2(NULL), m_pCoeff3(NULL)
{
}

CubicSpline::~CubicSpline()
{
  cleanup();
}

/** re-initialization */
void CubicSpline::cleanup()
{
  // The end derivatives are inputs like m_veclist and are kept here:
  // generate() calls this when the number of points changes.

  // if (m_veclist.size()>0)
  // m_veclist.erase(m_veclist.begin(), m_veclist.end());

  if (m_pCoeff0!=NULL)
    delete [] m_pCoeff0;
  if (m_pCoeff1!=NULL)
    delete [] m_pCoeff1;
  if (m_pCoeff2!=NULL)
    delete [] m_pCoeff2;
  if (m_pCoeff3!=NULL)
    delete [] m_pCoeff3;
  m_pCoeff0 = m_pCoeff1 = m_pCoeff2 = m_pCoeff3 = NULL;

  m_nPoints = 0;
}

/** generate spline coeffs */
bool CubicSpline::generate()
{
  int i;
  const int nPoints = m_veclist.size();

  // The spline may be regenerated (SplineCoeff::updateGeometry() on every
  // atom move): keep the coefficient tables when the size is unchanged,
  // otherwise free them before allocating new ones.
  if (m_pCoeff0!=NULL && nPoints!=m_nPoints)
    cleanup();
  m_nPoints = nPoints;

  if (m_nPoints==0)
    return false; // there is no interp points!!

  // allocate coefficient table
  if (m_pCoeff0==NULL) {
    m_pCoeff0 = MB_NEW Vector4D[m_nPoints];
    m_pCoeff1 = MB_NEW Vector4D[m_nPoints];
    m_pCoeff2 = MB_NEW Vector4D[m_nPoints];
    m_pCoeff3 = MB_NEW Vector4D[m_nPoints];
  }

  if (m_nPoints==1) {
    // Degenerated case (point)
    // cannot calculate spline, return constant polynom
    // (the end derivatives are not used)
    const Vector4D &p0 = m_veclist[0];

    m_pCoeff3[0] = Vector4D();
    m_pCoeff2[0] = Vector4D();
    m_pCoeff1[0] = Vector4D();
    m_pCoeff0[0] = p0;
    return true;
  }

  ///////////////////////////////////////////////////
  // calculate spline coeffs
  //  The unknowns are the second derivatives M[i] (per chord length) at all
  //  of the points. Two points with the natural end conditions give M=0,
  //  i.e. the line between them.

  const std::vector<Vector4D> &invec = m_veclist;
  const int intNo = m_nPoints - 1;  // number of intervals

  // interval sizes: distance between points
  std::vector<double> h(intNo);
  double totlen = 0.0;
  for (i = 0; i < intNo; i++) {
    h[i] = (invec[i]-invec[i+1]).length();
    if (h[i] < F_EPS8) h[i] = F_EPS8;  // coincident pivots: keep 1/h finite
    totlen += h[i];
  }

  // tridiagonal system A M = b
  std::vector<double> lo(m_nPoints, 0.0), di(m_nPoints, 1.0), up(m_nPoints, 0.0);
  std::vector<Vector4D> rhs(m_nPoints), mvec(m_nPoints);

  // inner rows: continuity of the first derivative
  for (i = 1; i < intNo; i++) {
    lo[i] = h[i-1];
    di[i] = 2.0 * (h[i-1] + h[i]);
    up[i] = h[i];
    const Vector4D dif1 = (invec[i] - invec[i-1]).scale(1.0/h[i-1]);
    const Vector4D dif2 = (invec[i+1] - invec[i]).scale(1.0/h[i]);
    rhs[i] = (dif2 - dif1).scale(6.0);
  }

  // end rows: M=0 (natural; the initial values of the row), or the given
  // first derivative (per whole-curve parameter --> per chord length)
  if (m_bStartDeriv) {
    di[0] = 2.0 * h[0];
    up[0] = h[0];
    const Vector4D dif = (invec[1] - invec[0]).scale(1.0/h[0]);
    rhs[0] = (dif - m_startDeriv.scale(1.0/totlen)).scale(6.0);
  }
  if (m_bEndDeriv) {
    const int n1 = m_nPoints - 1;
    lo[n1] = h[intNo-1];
    di[n1] = 2.0 * h[intNo-1];
    const Vector4D dif = (invec[n1] - invec[n1-1]).scale(1.0/h[intNo-1]);
    rhs[n1] = (m_endDeriv.scale(1.0/totlen) - dif).scale(6.0);
  }

  // forward elimination
  for (i = 1; i < m_nPoints; i++) {
    const double w = lo[i] / di[i-1];
    di[i] -= w * up[i-1];
    rhs[i] = rhs[i] - rhs[i-1].scale(w);
  }

  // back substitution
  mvec[m_nPoints-1] = rhs[m_nPoints-1].scale(1.0/di[m_nPoints-1]);
  for (i = m_nPoints - 2; i >= 0; i--)
    mvec[i] = (rhs[i] - mvec[i+1].scale(up[i])).scale(1.0/di[i]);

  // calculate polynom coefficients (per interval parameter in [0,1])
  for (i = 0; i < intNo; i++) {
    const Vector4D &d0 = mvec[i];
    const Vector4D &d1 = mvec[i+1];

    double hsq = h[i]*h[i];
    m_pCoeff3[i] = (d1 - d0).scale(hsq/6.0);
    m_pCoeff2[i] = d0.scale(0.5*hsq);
    m_pCoeff1[i] = invec[i+1] - invec[i] - (d1 + d0.scale(2.0)).scale(hsq/6.0);
    m_pCoeff0[i] = invec[i];
  }

  return true;
}

/** perform interpolation */
bool CubicSpline::interpolate(double par, Vector4D *vec,
                              Vector4D *dvec /*= NULL*/,
                              Vector4D *ddvec /*= NULL*/)
{
  // the interval of par (a knot belongs to the interval on its right,
  // except for the last knot)
  int ncoeff = (int)::floor(par);
  if (ncoeff>=(m_nPoints-1))
    ncoeff = m_nPoints-2;
  if (ncoeff<0)
    ncoeff = 0;

  return interpolateSeg(ncoeff, par - (double)ncoeff, vec, dvec, ddvec);
}

/** perform interpolation in the interval seg */
bool CubicSpline::interpolateSeg(int seg, double f, Vector4D *vec,
                                 Vector4D *dvec /*= NULL*/,
                                 Vector4D *ddvec /*= NULL*/)
{
  if (m_nPoints<=0 || m_pCoeff0==NULL)
    return false; // not generated

  // (a single point has the constant polynom in the entry 0)
  const int nseg = (m_nPoints>1) ? (m_nPoints-1) : 1;
  if (seg<0 || seg>=nseg)
    return false;

  const Vector4D &coeff0 = m_pCoeff0[seg];
  const Vector4D &coeff1 = m_pCoeff1[seg];
  const Vector4D &coeff2 = m_pCoeff2[seg];
  const Vector4D &coeff3 = m_pCoeff3[seg];

  Vector4D tmp;
  tmp = coeff3.scale(f) + coeff2;
  tmp = tmp.scale(f) + coeff1;
  tmp = tmp.scale(f) + coeff0;
  *vec = tmp;

  if (dvec != NULL) {
    // calculate tangential vector
    tmp = coeff3.scale(3.0*f) + coeff2.scale(2.0);
    tmp = tmp.scale(f) + coeff1;
    *dvec = tmp;
  }

  if (ddvec != NULL) {
    // calculate curvature vector
    tmp = coeff3.scale(6.0*f) + coeff2.scale(2.0);
    *ddvec = tmp;
  }
  return true;
}
