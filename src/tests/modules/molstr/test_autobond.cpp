// -*-Mode: C++;-*-
//
// Distance criteria of the bonds made inside a residue the topology
// dictionary does not know (TopoBuilder autogen), and their overrides read
// from a toppar XML file (<autobond>).
//

#include <gtest/gtest.h>
#include <common.h>
#include "molstr/MolAtom.hpp"
#include "molstr/MolCoord.hpp"
#include "molstr/TopoDB.hpp"
#include "molstr/TopparManager.hpp"

#include <filesystem>
#include <fstream>

using molstr::MolAtom;
using molstr::MolAtomPtr;
using molstr::MolCoord;
using molstr::MolCoordPtr;
using molstr::ResidIndex;
using qlib::Vector4D;

namespace {

int addAtom(MolCoordPtr pMol, const char *name, const char *elem, double x)
{
    MolAtomPtr pAtom(MB_NEW MolAtom());
    pAtom->setChainName("A");
    pAtom->setResName("XQZ");  // not in the dictionary
    pAtom->setResIndex(ResidIndex(1));
    pAtom->setName(name);
    pAtom->setElementName(elem);
    pAtom->setPos(Vector4D(x, 0.0, 0.0));
    return pMol->appendAtom(pAtom);
}

/// Whether applyTopology() bonds two atoms of an unknown residue at dist.
/// (A new molecule each time: the generated topology is kept per object.)
bool bonded(const char *elem1, const char *elem2, double dist)
{
    MolCoordPtr pMol(MB_NEW MolCoord());
    const int a = addAtom(pMol, "A1", elem1, 0.0);
    const int b = addAtom(pMol, "A2", elem2, dist);
    pMol->applyTopology();
    return pMol->getAtom(a)->isBonded(b);
}

/// Reads a toppar XML text through the entry the app uses for a file
bool readToppar(const char *xml)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "cuemol_test_autobond.xml";
    {
        std::ofstream ofs(path);
        ofs << xml;
    }
    const bool res =
        molstr::TopparManager::getInstance()->readPrmTop(path.string().c_str(), "xml");
    std::filesystem::remove(path);
    return res;
}

// The criteria belong to the one TopoDB of the process: a test that reads an
// <autobond> must put the built-in ones back.
class AutoBondFile : public ::testing::Test
{
protected:
    void TearDown() override
    {
        molstr::TopparManager::getInstance()->getTopoDB()->getAutoBondCrit().reset();
    }
};

}  // namespace

// The criteria without any <autobond>: one limit per pair of atom classes
// (H / B-F / Si-Cl / heavier), and no bond for the elements out of the classes.
TEST(AutoBond, DefaultClassLimits)
{
    struct Case
    {
        const char *e1, *e2;
        double limit;
    };
    const Case cases[] = {
        {"H", "H", 0.9}, {"C", "H", 1.2},  {"S", "H", 1.4},   {"Fe", "H", 1.4},
        {"C", "O", 1.6}, {"C", "S", 2.3},  {"N", "Zn", 2.3},  {"P", "S", 2.3},
        {"S", "Fe", 2.3}, {"Fe", "Zn", 2.3},
    };
    for (const Case &c : cases) {
        EXPECT_TRUE(bonded(c.e1, c.e2, c.limit - 0.05)) << c.e1 << "-" << c.e2;
        EXPECT_FALSE(bonded(c.e1, c.e2, c.limit + 0.05)) << c.e1 << "-" << c.e2;
    }

    EXPECT_FALSE(bonded("Na", "O", 1.0));
    EXPECT_FALSE(bonded("C", "Mg", 1.0));
}

// An <autobond> changes what applyTopology() bonds, and the entry used for a
// pair of atoms is the most specific one whatever the order in the file:
// element pair > element and "*" > class pair > built-in.
TEST_F(AutoBondFile, LimitsAreReadAndTheMostSpecificWins)
{
    ASSERT_TRUE(readToppar(R"(<?xml version="1.0"?>
<toppar>
  <autobond>
    <maxdist elem1="Zn" elem2="S" value="2.6"/>
    <maxdist elem1="Zn" elem2="*" value="0"/>
    <maxdist elem1="C" elem2="O" value="1.0"/>
    <maxdist class1="light" class2="light" value="1.9"/>
  </autobond>
</toppar>
)"));

    // class pair over the built-in limit (1.6)
    EXPECT_TRUE(bonded("C", "N", 1.8));
    // element pair over the class pair
    EXPECT_FALSE(bonded("C", "O", 1.5));
    // element and "*" over the class pair (2.3); 0 means no bond
    EXPECT_FALSE(bonded("N", "Zn", 2.0));
    // element pair over element and "*", though written before it; a limit
    // above every built-in one is reached
    EXPECT_TRUE(bonded("S", "Zn", 2.5));
}

// A bad <maxdist> is skipped: the other entries and the built-in limits
// stay. A file that is not a toppar file fails as a whole.
TEST_F(AutoBondFile, BadEntriesAreIgnored)
{
    ASSERT_TRUE(readToppar(R"(<?xml version="1.0"?>
<toppar>
  <autobond>
    <maxdist class1="light" class2="bogus" value="3.0"/>
    <maxdist elem1="C" elem2="Qq" value="3.0"/>
    <maxdist elem1="*" elem2="*" value="3.0"/>
    <maxdist class1="light" elem2="C" value="3.0"/>
    <maxdist class1="light" class2="light"/>
    <maxdist class1="light" class2="light" value="abc"/>
    <maxdist class1="light" class2="light" value="-1"/>
    <maxdist class1="light" class2="light" value="nan"/>
    <maxdist class1="h" class2="h" value="1.0"/>
  </autobond>
</toppar>
)"));

    EXPECT_FALSE(bonded("C", "C", 1.7));
    EXPECT_TRUE(bonded("H", "H", 0.95));

    EXPECT_FALSE(readToppar(R"(<?xml version="1.0"?>
<styles>
  <autobond>
    <maxdist class1="light" class2="light" value="3.0"/>
  </autobond>
</styles>
)"));
    EXPECT_FALSE(bonded("C", "C", 1.7));
}
