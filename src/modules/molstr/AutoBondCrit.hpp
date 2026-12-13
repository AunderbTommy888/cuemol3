// -*-Mode: C++;-*-
//
//  Distance criteria of the bonds made by distance (TopoBuilder autogen)
//

#ifndef MOLSTR_AUTO_BOND_CRIT_HPP_INCLUDED
#define MOLSTR_AUTO_BOND_CRIT_HPP_INCLUDED

#include "molstr.hpp"

#include <qlib/LString.hpp>

#include <map>
#include <utility>
#include <vector>

namespace molstr {

  using qlib::LString;

  /// Tells whether two atoms at a distance are bonded, where the topology
  /// dictionary has no bond for them (the atoms of an unknown residue, and
  /// the atoms of a known residue that its topology does not name).
  ///
  /// Two atoms are bonded when their distance is less than the limit of their
  /// pair. The limit is looked up by how specific the entry is, not by the
  /// order the entries were set in:
  ///   1. the pair of the two elements (C-S)
  ///   2. a pair of one element and any element (Zn-*); of the two that may
  ///      match a pair of atoms, the one set later
  ///   3. the pair of the atom classes
  /// An element out of the classes bonds only through 1 or 2.
  /// A limit of 0 means no bond.
  class MOLSTR_API AutoBondCrit
  {
  public:
    /// Atom classes
    enum {
      CLS_NONE = -1,   // He, Li, Be, Ne, Na, Mg, Al
      CLS_H = 0,       // H
      CLS_LIGHT = 1,   // B, C, N, O, F
      CLS_HEAVY = 2,   // Si, P, S, Cl
      CLS_OTHER = 3,   // the elements after Cl, and unknown elements
      NCLASS = 4
    };

    /// Any element, as one side of an element pair (element IDs start at 1)
    static const int ANY = 0;

    /// An element pair that has a limit
    struct ElemPair {
      int elem1; // (elem1 <= elem2; ANY comes first)
      int elem2;
      double dist;
    };

  private:
    struct Entry {
      double dist;
      int seq;
    };
    typedef std::map<std::pair<int,int>, Entry> ElemTab;

    double m_classDist[NCLASS][NCLASS];
    ElemTab m_elemTab;
    int m_nSeq;
    double m_dMaxDist;

    void updateMaxDist();

  public:
    AutoBondCrit() { reset(); }

    /// Back to the built-in limits of the class pairs, without element pairs
    void reset();

    /// Class of an element (ElemSym ID), or CLS_NONE
    static int getAtomClass(int elem);

    /// Class of a name used in the files (h, light, heavy, other), or CLS_NONE
    static int classFromName(const LString &name);

    /// Limit of a pair of classes (symmetric)
    void setClassDist(int cls1, int cls2, double dist);
    double getClassDist(int cls1, int cls2) const { return m_classDist[cls1][cls2]; }

    /// Limit of a pair of elements (symmetric). One of them may be ANY.
    /// Returns false (and sets nothing) for ANY-ANY.
    bool setElemDist(int elem1, int elem2, double dist);

    /// The element pairs that have a limit, in the order they were set
    /// (a pair set again moves to the end)
    std::vector<ElemPair> getElemDists() const;

    /// Whether two atoms of the elements at dist are bonded
    bool check(int elem1, int elem2, double dist) const;

    /// The largest of the limits: no pair further than this is bonded
    double maxDist() const { return m_dMaxDist; }
  };

}

#endif
