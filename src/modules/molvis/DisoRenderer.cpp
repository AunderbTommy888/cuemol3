// -*-Mode: C++;-*-
//
//  Disorder line (dot) renderer class
//

#include <common.h>
#include "DisoRenderer.hpp"

#include <modules/molstr/MolAtom.hpp>
#include <modules/molstr/ResidIterator.hpp>

#include <gfx/DisplayContext.hpp>
#include <gfx/GradientColor.hpp>
#include <qsys/SceneManager.hpp>
#include <qsys/qsys.hpp>

using namespace molvis;
using namespace molstr;

DisoRenderer::DisoRenderer()
     : super_t()
{
  m_nDetail = 4;

  m_linew=0.3;
  m_dDotSep = 1.0;
  m_dStrength = 2.0;
  m_dStrength2 = -1.0;

  m_nTgtRendID = qlib::invalid_uid;
}

DisoRenderer::~DisoRenderer()
{
  setupEvent(qlib::invalid_uid);
}

//////////////////////////////////////////////////////////////////////////

bool DisoRenderer::isDispLater() const
{
  return true;
}

LString DisoRenderer::toString() const
{
  return LString::format("DisoRenderer %p", this);
}

const char *DisoRenderer::getTypeName() const
{
  return "disorder";
}

//////////////////////////////////////////////////////////////////////////

MainChainRenderer *DisoRenderer::getTgtRend()
{
  if (m_strTgtRendName.isEmpty())
    return NULL;
  
  MolCoordPtr pMol = getClientMol();
  if (pMol.isnull()) return NULL;

  qsys::RendererPtr pRend = pMol->getRendByName(m_strTgtRendName);
  if (pRend.isnull())
    return NULL;

  MainChainRenderer *pRes = dynamic_cast<MainChainRenderer *>(pRend.get());

  if (pRes==NULL) {
    //MB_THROW(qlib::RuntimeException, msg);
    return NULL;
  }

  qlib::uid_t uid = pRend->getUID();
  if (m_nTgtRendID!=uid)
    setupEvent(uid);

  return dynamic_cast<MainChainRenderer *>(pRend.get());
}

void DisoRenderer::renderSplineDots(DisplayContext *pdl,
                                    CubicSpline &spl,
                                    const ColorPtr &c1,
                                    const ColorPtr &c2)
{
  const int nseg = spl.getPoints() - 1;
  if (nseg<1)
    return;

  int i, seg;
  Vector4D v, dv;

  // Division number and chord length of the intervals. The division follows
  // the length of the Bezier control polygon of the interval.
  std::vector<int> ndivs(nseg);
  std::vector<double> chords(nseg);
  double totchord = 0.0;
  for (seg=0; seg<nseg; ++seg) {
    Vector4D p0, d0, p1, d1;
    spl.interpolateSeg(seg, 0.0, &p0, &d0);
    spl.interpolateSeg(seg, 1.0, &p1, &d1);
    const Vector4D q1 = p0 + d0.scale(1.0/3.0);
    const Vector4D q2 = p1 - d1.scale(1.0/3.0);
    const double estlen = (p0-q1).length() + (q1-q2).length() + (q2-p1).length();
    int ndiv = int(::floor(estlen)) * 10;
    if (ndiv<100) ndiv = 100;
    ndivs[seg] = ndiv;
    chords[seg] = (p1-p0).length();
    totchord += chords[seg];
  }

  // The length of the curve: the derivative (per interval parameter)
  // integrated in each interval. A knot is evaluated as the right end of the
  // interval on its left (interpolate() would give the next interval's).
  double totlen = 0.0;
  for (seg=0; seg<nseg; ++seg) {
    const double delt = 1.0/double(ndivs[seg]);
    for (i=1; i<=ndivs[seg]; ++i) {
      spl.interpolateSeg(seg, double(i)*delt, &v, &dv);
      totlen += dv.length() * delt;
    }
  }

  const int ndot = int( ::ceil(totlen/m_dDotSep) );
  if (ndot<=0)
    return;
  const double dotsep = totlen/double(ndot);

  MB_DPRINTLN("Loop totlen=%f, ndot=%d, act dsep=%f", totlen, ndot, dotsep);

  bool bGrad = false;
  if (!c1->equals(*c2.get()))
    bGrad = true;
  pdl->color(c1);

  double thres = dotsep;
  double len = 0.0;
  double chord0 = 0.0; // chord length up to the start of the interval
  for (seg=0; seg<nseg; ++seg) {
    const int ndiv = ndivs[seg];
    const double delt = 1.0/double(ndiv);
    for (i=1; i<=ndiv; ++i) {
      const double f = double(i)*delt;
      spl.interpolateSeg(seg, f, &v, &dv);
      len += dv.length() * delt;
      if (len>thres) {
        thres += dotsep;

        // no dot on the end of the curve (the residue is drawn there)
        if (seg==nseg-1 && i==ndiv)
          break;

        if (bGrad) {
          // the gradient follows the whole-curve (chord length) parameter
          const double rho = (totchord>0.0) ? (chord0 + f*chords[seg])/totchord : f;
          ColorPtr pGradCol = ColorPtr(MB_NEW gfx::GradientColor(c1, c2, 1.0-rho));
          pdl->color(pGradCol);
        }
        pdl->sphere(m_linew, v);
      }
    }
    chord0 += chords[seg];
  }
}

////////////////////////////////////////////////////////////////////////////////

void DisoRenderer::render(DisplayContext *pdl)
{
  MolCoordPtr pCliMol = getClientMol();
  if (pCliMol.isnull()) {
    MB_DPRINTLN("DisoRenderer::render> Client mol is null");
    return;
  }

  // setup the target renderer
  m_pTgtRend = getTgtRend();
  if (m_pTgtRend==NULL) {
    LOG_DPRINTLN("DisoRenderer> Cannot display, target rend is null");
    return;
  }

  // initialize the coloring scheme
  getColSchm()->start(pCliMol, this);
  pCliMol->getColSchm()->start(pCliMol, this);

  pdl->setDetail(m_nDetail);

  // iterate for all residues
  ResidIterator iter(pCliMol);
  
  // In the CA link mode, short segments the target renderer does not draw
  // (one or two residues between two breaks) are common. They are not ends
  // of the dots: the dots join the last drawn residue before a break to the
  // next drawn one.
  // The C-N link mode keeps the residue-to-residue rule.
  const bool bSkipUndrawn = (m_pTgtRend->getLinkMode()==MainChainRenderer::LINK_CA);
  // The dots pass through the pivot atoms of the skipped residues (midpts).
  // Only the residues of the target's selection: a target that draws the
  // selected residues only (cartoon) draws none of a hidden region, and the
  // dots must not trace all of its residues.
  MolResiduePtr pAnchor;
  bool bBroken = false;
  std::vector<Vector4D> midpts;
  SelectionPtr pTgtSel = m_pTgtRend->getSelection();

  MolResiduePtr pPrevRes, pRes;
  for (iter.first(); iter.hasMore(); iter.next()) {
    pRes = iter.get();
    MB_ASSERT(!pRes.isnull());

    if (bSkipUndrawn) {
      if (!pPrevRes.isnull()) {
        if (!pPrevRes->getChainName().equals(pRes->getChainName())) {
          // dots do not cross chains
          pAnchor = MolResiduePtr();
          bBroken = false;
          midpts.clear();
        }
        else if (!m_pTgtRend->isLinked(pPrevRes, pRes)) {
          bBroken = true;
        }
      }

      Vector4D dumpos, dumvec;
      MolAtomPtr pPiv = m_pTgtRend->getPivotAtom(pRes);
      if (!pPiv.isnull() &&
          m_pTgtRend->getDiffVec(pRes, dumpos, dumvec)) {
        // pRes is drawn by the target renderer
        if (!pAnchor.isnull() && bBroken)
          rendDots(pdl, pRes, pAnchor, midpts);
        // (midpts is emptied wherever the anchor changes)
        pAnchor = pRes;
        bBroken = false;
        midpts.clear();
      }
      else if (!pAnchor.isnull() && !pPiv.isnull() &&
               (pTgtSel.isnull() ||
                pTgtSel->isSelectedResid(pRes)!=Selection::SEL_NONE)) {
        // skipped residue after the anchor
        midpts.push_back(pPiv->getPos());
      }

      pPrevRes = pRes;
      continue;
    }

    /*
    MolAtomPtr pPiv = getPivotAtom(pRes);
    if (pPiv.isnull()) {
      // This resid doesn't has pivot, so we cannot draw backbone!!
      pPrevRes = pRes;
      continue;
    }
*/
    rendDiso(pdl, pRes, pPrevRes);
    
    pPrevRes = pRes;
  }
  
  m_pTgtRend = NULL;

  getColSchm()->end();
  pCliMol->getColSchm()->end();
}

void DisoRenderer::rendDiso(DisplayContext *pdl, MolResiduePtr pRes, MolResiduePtr pPrevRes)
{
  bool res;
  
  if (pPrevRes.isnull() || m_pTgtRend==NULL)
    return;
  
  // pPrevRes and pRes are linked --> not disordered
  // (asks the target renderer, whose link mode decides the segments)
  if (m_pTgtRend->isLinked(pPrevRes, pRes))
    return;

  MolAtomPtr pAtom1 = m_pTgtRend->getPivotAtom(pPrevRes);
  MolAtomPtr pAtom2 = m_pTgtRend->getPivotAtom(pRes);
  if (pAtom1.isnull() || pAtom2.isnull())
    return;
  
  // Check chains
  MolChainPtr pcurch = pRes->getParentChain();
  MolChainPtr pprevch = pPrevRes->getParentChain();
  MB_ASSERT(!pcurch.isnull());
  MB_ASSERT(!pprevch.isnull());
  if (pcurch.get()!=pprevch.get())
    return;

  // same chain & not linked --> disordered region
  MB_DPRINTLN("Unlinked: %s <--> %s", pRes->toString().c_str(), pPrevRes->toString().c_str());

  rendDots(pdl, pRes, pPrevRes, std::vector<Vector4D>());
}

void DisoRenderer::rendDots(DisplayContext *pdl, MolResiduePtr pRes, MolResiduePtr pPrevRes,
                            const std::vector<Vector4D> &midpts)
{
  bool res;

  SelectionPtr pSel = getSelection();
  if (!pSel.isnull()) {
    if (pSel->isSelectedResid(pPrevRes)==Selection::SEL_NONE ||
        pSel->isSelectedResid(pRes)==Selection::SEL_NONE) {
      // both term of diso region are not selected --> not render
      return;
    }
  }

  Vector4D pos1; // = pAtom1->getPos();
  Vector4D pos4; // = pAtom2->getPos();
  
  Vector4D vvec1;
  res = m_pTgtRend->getDiffVec(pPrevRes, pos1, vvec1);
  if (!res)
    return;
  
  Vector4D vvec2;
  res = m_pTgtRend->getDiffVec(pRes, pos4, vvec2);
  if (!res)
    return;

  double dstr2 = m_dStrength;
  if (m_dStrength2>0.0)
    dstr2 = m_dStrength2;

  // Clamped cubic spline from pos1 to pos4 through midpts. The end
  // derivatives are per whole-curve parameter: without midpts the curve is
  // the cubic Bezier of the control points pos1 + vvec1*strength and
  // pos4 - vvec2*strength2, and with midpts the strength of the tangents
  // does not depend on how they divide the curve.
  const int nmid = int(midpts.size());
  CubicSpline spl;
  spl.setSize(nmid + 2);
  spl.setPoint(0, pos1);
  for (int i=0; i<nmid; ++i)
    spl.setPoint(i+1, midpts[i]);
  spl.setPoint(nmid+1, pos4);
  spl.setStartDeriv(vvec1.scale(3.0*m_dStrength));
  spl.setEndDeriv(vvec2.scale(3.0*dstr2));
  if (!spl.generate())
    return;

  renderSplineDots(pdl, spl,
                   ColSchmHolder::getColor(pPrevRes),
                   ColSchmHolder::getColor(pRes));
}

//////////

void DisoRenderer::setTgtRendName(const LString &s)
{
  // detach from the previous tgt
  setupEvent(qlib::invalid_uid);
  m_strTgtRendName = s;
  invalidateDisplayCache();
}

void DisoRenderer::setupEvent(qlib::uid_t nNewID)
{
  // detach from the previous event target
  if (m_nTgtRendID!=qlib::invalid_uid) {
    qsys::RendererPtr pRend = qsys::SceneManager::getRendererS(m_nTgtRendID);
    if (!pRend.isnull()) {
      pRend->removeListener(this);
    }
  }

  m_nTgtRendID = nNewID;

  // attach to the new target
  if (m_nTgtRendID!=qlib::invalid_uid) {
    qsys::RendererPtr pRend = qsys::SceneManager::getRendererS(m_nTgtRendID);
    if (!pRend.isnull()) {
      pRend->addListener(this);
    }
  }
}

void DisoRenderer::rendererChanged(qsys::RendererEvent &ev)
{
  invalidateDisplayCache();
}

/*
void DisoRenderer::propChanged(qlib::LPropEvent &ev)
{
  const LString propnm = ev.getName();
  if (propnm.equals("detail")) {
    invalidateDisplayCache();
  }
  else if (propnm.equals("width")) {
    invalidateDisplayCache();
  }
  else if (propnm.equals("dotsep")) {
    invalidateDisplayCache();
  }
  else if (propnm.equals("loopsize")) {
    invalidateDisplayCache();
  }

  super_t::propChanged(ev);
}
*/

