// -*-Mode: C++;-*-
//
//  Distance criteria of the bonds made by distance (TopoBuilder autogen)
//

#include <common.h>

#include "AutoBondCrit.hpp"
#include "ElemSym.hpp"

#include <algorithm>

namespace molstr {

void AutoBondCrit::reset()
{
  // hydrogen molecule
  m_classDist[CLS_H][CLS_H] = 0.9;

  // hydrogen covalent bonds
  m_classDist[CLS_H][CLS_LIGHT] = m_classDist[CLS_LIGHT][CLS_H] = 1.2;
  m_classDist[CLS_H][CLS_HEAVY] = m_classDist[CLS_HEAVY][CLS_H] = 1.4;
  m_classDist[CLS_H][CLS_OTHER] = m_classDist[CLS_OTHER][CLS_H] = 1.4;

  // light-atom covalent bonds
  m_classDist[CLS_LIGHT][CLS_LIGHT] = 1.6;

  // heavy/light-atom and heavy-atom covalent bonds
  m_classDist[CLS_LIGHT][CLS_HEAVY] = m_classDist[CLS_HEAVY][CLS_LIGHT] = 2.3;
  m_classDist[CLS_LIGHT][CLS_OTHER] = m_classDist[CLS_OTHER][CLS_LIGHT] = 2.3;
  m_classDist[CLS_HEAVY][CLS_HEAVY] = 2.3;
  m_classDist[CLS_HEAVY][CLS_OTHER] = m_classDist[CLS_OTHER][CLS_HEAVY] = 2.3;
  m_classDist[CLS_OTHER][CLS_OTHER] = 2.3;

  m_elemTab.clear();
  m_nSeq = 0;
  updateMaxDist();
}

void AutoBondCrit::updateMaxDist()
{
  double dmax = 0.0;
  for (int i=0; i<NCLASS; ++i)
    for (int j=0; j<NCLASS; ++j)
      dmax = std::max(dmax, m_classDist[i][j]);

  for (ElemTab::const_iterator iter = m_elemTab.begin(); iter!=m_elemTab.end(); ++iter)
    dmax = std::max(dmax, iter->second.dist);

  m_dMaxDist = dmax;
}

//static
int AutoBondCrit::getAtomClass(int elem)
{
  if (elem==ElemSym::H)
    return CLS_H;
  if (ElemSym::B<=elem && elem<=ElemSym::F)
    return CLS_LIGHT;
  if (ElemSym::Si<=elem && elem<=ElemSym::Cl)
    return CLS_HEAVY;
  if (elem<=ElemSym::Cl)
    return CLS_NONE;

  // (an atom of an unknown element, ElemSym::XX, comes here too)

  return CLS_OTHER;
}

//static
int AutoBondCrit::classFromName(const LString &name)
{
  if (name.equals("h")) return CLS_H;
  if (name.equals("light")) return CLS_LIGHT;
  if (name.equals("heavy")) return CLS_HEAVY;
  if (name.equals("other")) return CLS_OTHER;
  return CLS_NONE;
}

void AutoBondCrit::setClassDist(int cls1, int cls2, double dist)
{
  m_classDist[cls1][cls2] = m_classDist[cls2][cls1] = dist;
  updateMaxDist();
}

bool AutoBondCrit::setElemDist(int elem1, int elem2, double dist)
{
  if (elem1==ANY && elem2==ANY)
    return false;

  if (elem1>elem2)
    std::swap(elem1, elem2);

  Entry ent;
  ent.dist = dist;
  ent.seq = ++m_nSeq;
  m_elemTab[std::make_pair(elem1, elem2)] = ent;
  updateMaxDist();
  return true;
}

std::vector<AutoBondCrit::ElemPair> AutoBondCrit::getElemDists() const
{
  std::map<int, ElemPair> bySeq;
  for (ElemTab::const_iterator iter = m_elemTab.begin(); iter!=m_elemTab.end(); ++iter) {
    ElemPair ep;
    ep.elem1 = iter->first.first;
    ep.elem2 = iter->first.second;
    ep.dist = iter->second.dist;
    bySeq[iter->second.seq] = ep;
  }

  std::vector<ElemPair> res;
  for (std::map<int, ElemPair>::const_iterator iter = bySeq.begin(); iter!=bySeq.end(); ++iter)
    res.push_back(iter->second);
  return res;
}

bool AutoBondCrit::check(int elem1, int elem2, double dist) const
{
  if (!m_elemTab.empty()) {
    // the pair of the two elements
    ElemTab::const_iterator iter =
      m_elemTab.find(std::make_pair(std::min(elem1, elem2), std::max(elem1, elem2)));
    if (iter!=m_elemTab.end())
      return dist < iter->second.dist;

    // one element and any element: the one set later
    ElemTab::const_iterator iter1 = m_elemTab.find(std::make_pair(int(ANY), elem1));
    ElemTab::const_iterator iter2 = m_elemTab.find(std::make_pair(int(ANY), elem2));
    if (iter1!=m_elemTab.end() && iter2!=m_elemTab.end())
      iter = (iter1->second.seq > iter2->second.seq) ? iter1 : iter2;
    else if (iter1!=m_elemTab.end())
      iter = iter1;
    else
      iter = iter2;
    if (iter!=m_elemTab.end())
      return dist < iter->second.dist;
  }

  const int cls1 = getAtomClass(elem1);
  if (cls1==CLS_NONE)
    return false;
  const int cls2 = getAtomClass(elem2);
  if (cls2==CLS_NONE)
    return false;

  return dist < m_classDist[cls1][cls2];
}

}
