#include "test_fem_connectivity.h"

#include "algorithmfactory.h"
#include "ansyswrapper.h"
#include "commandline_parser.h"
#include "hdf5wrapper.h"
#include "loadstepmanager.h"
#include "parameters.h"
#include "parent_algorithm.h"
#include "shared_mesh_reference.h"
#include "voxelgrid.h"

#include <QHashSeed>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <array>
#include <cmath>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>

namespace {

using V3 = std::array<int, 3>;
using Orientations = std::vector<std::array<double, 3>>;

// eps_x, eps_y, eps_z, eps_xy, eps_xz, eps_yz as applyPeriodicBC() takes them. The deck
// keeps 6 significant digits; whole multiples of 1e-3 lose nothing to that.
constexpr double kEps[6] = { 3e-3, -2e-3, 1e-3, 4e-3, -1e-3, 5e-3 };

std::array<double, 3> affine(const std::array<double, 3>& p)
{
    return { kEps[0] * p[0] + kEps[3] * p[1] + kEps[4] * p[2],
             kEps[3] * p[0] + kEps[1] * p[1] + kEps[5] * p[2],
             kEps[4] * p[0] + kEps[5] * p[1] + kEps[2] * p[2] };
}

std::shared_ptr<VoxelGrid> gridOf(int n, std::initializer_list<V3> solid)
{
    auto g = VoxelGrid::create(n);
    for (const V3& v : solid) g->rows()[v[0]][v[1]][v[2]] = 1;
    return g;
}

int grainsOf(const VoxelGrid& g)
{
    int32_t most = 0;
    for (std::size_t i = 0; i < g.voxelCount(); ++i) most = std::max(most, g.data()[i]);
    return most;
}

class ApdlWrapper : public ansysWrapper
{
public:
    ApdlWrapper() : ansysWrapper(true, false) {}
    const QString& apdl() const { return m_apdl; }
};

// Mesh and one periodic load case, the two steps every ANSYS run takes.
template <class Wrapper>
QString deckOf(Wrapper& wr, VoxelGrid& g)
{
    const int grains = grainsOf(g);
    Orientations angles(std::size_t(grains) + 1);
    for (std::size_t i = 0; i < angles.size(); ++i) angles[i] = { 10.0 * double(i), 20.0, 5.0 * double(i) };
    const double L = g.size();
    wr.createFEfromArray8Node(g.rows(), short(g.size()), grains, true, angles);
    wr.applyPeriodicBC(0, 0, 0, L, L, L, kEps[0], kEps[1], kEps[2], kEps[3], kEps[4], kEps[5], true);
    wr.applyPeriodicBC(0, 0, 0, L, L, L, kEps[1], 0, 0, 0, 0, 0, true);
    return wr.apdl();
}

QString faceDeck(VoxelGrid& g)
{
    ApdlWrapper wr;
    wr.setFemConnectivity(FemConnectivity::Face);
    return deckOf(wr, g);
}

QString referenceDeck(VoxelGrid& g)
{
    SharedMeshReference wr;
    return deckOf(wr, g);
}

// What the deck says: nodes, elements in order, and the first load case.
struct Deck {
    std::map<int, std::array<double, 3>> nodes;
    std::vector<std::array<int, 8>> elements;
    std::map<std::pair<int, char>, double> fixed;                   // D
    struct Tie { double value; int slave, master; char dof; };
    std::vector<Tie> ties;                                           // CE
    int springs = 0;
    int groundNode = 0;
    QString error;
};

Deck parse(const QString& apdl)
{
    Deck d;
    enum { Text, Nodes, Elements } block = Text;
    int loadCase = 0;
    const QStringList lines = apdl.split('\n');
    for (const QString& line : lines) {
        if (line.startsWith("NBLOCK")) { block = Nodes; continue; }
        if (line.startsWith("EBLOCK")) { block = Elements; continue; }
        if (line.startsWith("(")) continue;
        if (line.trimmed() == "-1") { block = Text; continue; }
        if (block == Nodes) {
            const int id = line.left(9).toInt();
            if (d.nodes.count(id)) d.error = QString("node %1 is defined twice").arg(id);
            d.nodes[id] = { line.mid(9, 20).toDouble(), line.mid(29, 20).toDouble(), line.mid(49, 20).toDouble() };
        } else if (block == Elements) {
            const QStringList f = line.simplified().split(' ');
            if (f.size() != 19) { d.error = "element line: " + line; continue; }
            std::array<int, 8> e;
            for (int l = 0; l < 8; ++l) e[std::size_t(l)] = f[11 + l].toInt();
            d.elements.push_back(e);
        } else if (line.startsWith("CEDELE")) {
            ++loadCase;
        } else if (line.startsWith("N,")) {
            const QStringList f = line.split(',');
            d.groundNode = f[1].toInt();
            if (d.nodes.count(d.groundNode)) d.error = "the ground node reuses a mesh node";
            d.nodes[d.groundNode] = { f[2].toDouble(), f[3].toDouble(), f[4].toDouble() };
        } else if (line.contains(",COMBIN14")) {
            ++d.springs;
        } else if (loadCase == 1 && line.startsWith("D,") && line.count(',') == 3) {
            const QStringList f = line.split(',');
            d.fixed[{ f[1].toInt(), f[2][1].toLatin1() }] = f[3].toDouble();
        } else if (loadCase == 1 && line.startsWith("CE,")) {
            const QStringList f = line.split(',');
            if (f.size() != 9 || f[5] != "1" || f[8] != "-1" || f[4] != f[7]) { d.error = "tie line: " + line; continue; }
            d.ties.push_back({ f[2].toDouble(), f[3].toInt(), f[6].toInt(), f[4][1].toLatin1() });
        }
    }
    return d;
}

// Everything that must hold for any mesh; empty = it does.
QString deckError(const Deck& d, const VoxelGrid& g)
{
    if (!d.error.isEmpty()) return d.error;
    const int n = g.size();

    std::size_t e = 0;
    std::set<int> used;
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                if (g.data()[g.index(x, y, z)] == 0) continue;
                if (e >= d.elements.size()) return "too few elements";
                std::set<int> own;
                for (int l = 0; l < 8; ++l) {
                    const int id = d.elements[e][std::size_t(l)];
                    const auto node = d.nodes.find(id);
                    if (node == d.nodes.end()) return QString("element %1 uses the missing node %2").arg(e + 1).arg(id);
                    const std::array<double, 3> at = { double(x + feconn::kCorner[l][0]), double(y + feconn::kCorner[l][1]),
                                                       double(z + feconn::kCorner[l][2]) };
                    if (node->second != at) return QString("node %1 of element %2 is not at its corner").arg(id).arg(e + 1);
                    own.insert(id);
                }
                if (own.size() != 8) return QString("element %1 repeats a node").arg(e + 1);
                used.insert(own.begin(), own.end());
                ++e;
            }
    if (e != d.elements.size()) return "too many elements";
    if (used.size() + (d.groundNode ? 1 : 0) != d.nodes.size()) return "a node belongs to no element";

    const auto dof = [](char c) { return std::size_t(c - 'X'); };
    for (const auto& f : d.fixed)
        if (std::abs(f.second - affine(d.nodes.at(f.first.first))[dof(f.first.second)]) > 1e-9)
            return QString("D on node %1 is not eps . x").arg(f.first.first);
    std::set<std::pair<int, char>> slaves;
    for (const Deck::Tie& t : d.ties) {
        if (!d.nodes.count(t.slave) || !d.nodes.count(t.master)) return "a tie names a missing node";
        const double jump = affine(d.nodes.at(t.slave))[dof(t.dof)] - affine(d.nodes.at(t.master))[dof(t.dof)];
        if (std::abs(jump - t.value) > 1e-9)
            return QString("the tie of node %1 to %2 breaks u = eps . x").arg(t.slave).arg(t.master);
        if (!slaves.insert({ t.slave, t.dof }).second) return QString("node %1 is a slave twice").arg(t.slave);
        if (d.fixed.count({ t.slave, t.dof })) return QString("node %1 is a slave and prescribed").arg(t.slave);
    }
    for (const Deck::Tie& t : d.ties)
        if (slaves.count({ t.master, t.dof })) return QString("node %1 is a master and a slave").arg(t.master);
    return {};
}

// Element number (from 0) of a voxel.
std::size_t elementOf(const VoxelGrid& g, const V3& v)
{
    std::size_t e = 0;
    for (std::size_t i = 0; i < g.index(v[0], v[1], v[2]); ++i) e += g.data()[i] != 0;
    return e;
}

int sharedNodes(const Deck& d, std::size_t a, std::size_t b)
{
    const std::set<int> first(d.elements[a].begin(), d.elements[a].end());
    int common = 0;
    for (int id : d.elements[b]) common += int(first.count(id));
    return common;
}

// Nodes of the two elements tied to each other by equations, directly or through a master.
int tiedNodes(const Deck& d, std::size_t a, std::size_t b)
{
    std::map<int, int> master;
    for (const Deck::Tie& t : d.ties) if (t.dof == 'X') master[t.slave] = t.master;
    const auto root = [&](int id) { const auto m = master.find(id); return m == master.end() ? id : m->second; };
    std::set<int> first;
    for (int id : d.elements[a]) first.insert(root(id));
    int common = 0;
    for (int id : d.elements[b]) common += int(first.count(root(id)));
    return common;
}

std::shared_ptr<VoxelGrid> generate(const QString& algorithm, int size, int points, unsigned int seed)
{
    Parameters& params = *Parameters::instance();
    params.setSize(size);
    params.setPoints(points);
    params.setAlgorithm(algorithm);
    Parameters::seed = seed;
    auto algo = AlgorithmFactory::instance().createAlgorithm(algorithm, params);
    if (!algo || !algo->Allocate_Memory()) return nullptr;
    algo->grid()->setAlgorithm(algorithm.toStdString());
    Parameters::setGrid(algo->grid());   // Lattice and Composite read it
    algo->Initialization(false);
    algo->Generate_To_End();
    auto copy = VoxelGrid::copyOf(algo->grid()->rows(), size);
    copy->setAlgorithm(algorithm.toStdString());
    algo->CleanUp();
    Parameters::setGrid(nullptr);
    return copy;
}

// Do two solid voxels meet along an edge or at a corner only?
bool hasWeakContacts(VoxelGrid& g)
{
    ApdlWrapper face;
    face.setFemConnectivity(FemConnectivity::Face);
    face.createFEfromArray8Node(g.rows(), short(g.size()), grainsOf(g), true, Orientations(std::size_t(grainsOf(g)) + 1));
    std::set<feconn::Pos> places(face.faceMesh().nodePos.begin(), face.faceMesh().nodePos.end());
    return places.size() < face.faceMesh().nodePos.size();
}

} // namespace

void TestFemConnectivity::initTestCase()
{
    // The old deck lists nodes in QHash order, which is drawn anew for every process and
    // hash; with a fixed seed equal meshes give equal text.
    QHashSeed::setDeterministicGlobalSeed();
}

void TestFemConnectivity::cleanup()
{
    Parameters::setGrid(nullptr);
    Parameters::resetDefaults();
}

void TestFemConnectivity::testContacts_data()
{
    QTest::addColumn<QList<int>>("solid");   // x y z of every voxel; the first two are compared
    QTest::addColumn<int>("shared");         // nodes the two elements have in common
    QTest::addColumn<int>("tied");           // the same counting periodic copies as one

    const int last = 5;   // of a 6^3 cube
    QTest::newRow("face") << QList<int>{ 2, 2, 2, 3, 2, 2 } << 4 << 4;
    QTest::newRow("edge only") << QList<int>{ 2, 2, 2, 3, 3, 2 } << 0 << 0;
    QTest::newRow("corner only") << QList<int>{ 2, 2, 2, 3, 3, 3 } << 0 << 0;
    QTest::newRow("edge, joined through faces") << QList<int>{ 2, 2, 2, 3, 3, 2, 3, 2, 2 } << 2 << 2;
    QTest::newRow("corner, joined through faces") << QList<int>{ 2, 2, 2, 3, 3, 3, 3, 2, 2, 3, 3, 2 } << 1 << 1;
    // Three of the four voxels around the edge, but the chain is only at one end of it.
    QTest::newRow("edge, joined at one end") << QList<int>{ 2, 2, 2, 3, 3, 2, 2, 2, 3, 3, 2, 3, 3, 3, 3 } << 1 << 1;
    QTest::newRow("face across the boundary") << QList<int>{ 0, 2, 2, last, 2, 2 } << 0 << 4;
    QTest::newRow("edge across the boundary") << QList<int>{ 0, 2, 2, last, 3, 2 } << 0 << 0;
    QTest::newRow("edge across two boundaries") << QList<int>{ 0, 0, 2, last, last, 2 } << 0 << 0;
    QTest::newRow("corner across the boundary") << QList<int>{ 0, 2, 2, last, 3, 3 } << 0 << 0;
    QTest::newRow("corner across three boundaries") << QList<int>{ 0, 0, 0, last, last, last } << 0 << 0;
    QTest::newRow("edge across, joined through faces") << QList<int>{ 0, 2, 2, last, 3, 2, 0, 3, 2 } << 0 << 2;
    // The chain runs through the opposite face of the cube, so only the end of the common
    // edge that lies on the boundary sees it.
    QTest::newRow("edge on the boundary, joined behind it")
        << QList<int>{ 0, 2, 2, 0, 3, 3, last, 2, 2, last, 3, 2, last, 3, 3 } << 1 << 1;
}

void TestFemConnectivity::testContacts()
{
    QFETCH(QList<int>, solid);
    QFETCH(int, shared);
    QFETCH(int, tied);

    auto g = VoxelGrid::create(6);
    for (int i = 0; i + 2 < solid.size(); i += 3) g->rows()[solid[i]][solid[i + 1]][solid[i + 2]] = 1;
    const Deck d = parse(faceDeck(*g));
    QCOMPARE(deckError(d, *g), QString());

    const std::size_t a = elementOf(*g, { solid[0], solid[1], solid[2] });
    const std::size_t b = elementOf(*g, { solid[3], solid[4], solid[5] });
    QCOMPARE(sharedNodes(d, a, b), shared);
    QCOMPARE(tiedNodes(d, a, b), tied);
}

// A 3-D chequerboard: 4 of the 8 voxels around every inner point are solid and none share
// a face, so 4 nodes stand at one coordinate. None may be lost or overwritten.
void TestFemConnectivity::testEveryNodeOfAWeakContactIsKept()
{
    const int n = 4;
    auto g = VoxelGrid::create(n);
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) g->rows()[x][y][z] = (x + y + z) % 2 ? 0 : 1;

    const Deck d = parse(faceDeck(*g));
    QCOMPARE(deckError(d, *g), QString());
    QCOMPARE(d.elements.size(), std::size_t(32));
    QCOMPARE(d.nodes.size() - (d.groundNode ? 1 : 0), std::size_t(32 * 8));
    int atCentre = 0;
    for (const auto& node : d.nodes) atCentre += node.second == std::array<double, 3>{ 2, 2, 2 };
    QCOMPARE(atCentre, 4);

    ApdlWrapper wr;
    wr.setFemConnectivity(FemConnectivity::Face);
    deckOf(wr, *g);
    QCOMPARE(wr.faceMesh().parts, 32);
    QCOMPARE(wr.faceMesh().wrapRank, 0);
    QCOMPARE(wr.faceMesh().outsideFraction(), 31.0 / 32.0);
}

void TestFemConnectivity::testDlcaDeckIsConsistent_data()
{
    QTest::addColumn<int>("seed");
    for (int seed = 1; seed <= 6; ++seed) QTest::addRow("seed %d", seed) << seed;
}

void TestFemConnectivity::testDlcaDeckIsConsistent()
{
    QFETCH(int, seed);
    auto g = generate("DLCA", 14, 549, unsigned(seed));
    QVERIFY(g);
    const QString text = faceDeck(*g);
    const Deck d = parse(text);
    QCOMPARE(deckError(d, *g), QString());
    QCOMPARE(d.fixed.size(), std::size_t(3));          // one node, three directions
    QCOMPARE(text, faceDeck(*g));

    const Deck old = parse(referenceDeck(*g));
    QVERIFY(d.nodes.size() - (d.groundNode ? 1 : 0) > old.nodes.size() - (old.groundNode ? 1 : 0));
}

// No voxel at (0,0,0): the corner's group exists at other corners of the cube only.
void TestFemConnectivity::testAnchorOnlyInAnotherCorner()
{
    const int n = 5, last = n - 1;
    auto g = VoxelGrid::create(n);
    for (int i = 0; i < n; ++i) {        // three rods along the axes through (last, last, last)
        g->rows()[i][last][last] = 1;
        g->rows()[last][i][last] = 1;
        g->rows()[last][last][i] = 1;
    }
    QCOMPARE(g->rows()[0][0][0], 0);
    const Deck d = parse(faceDeck(*g));
    QCOMPARE(deckError(d, *g), QString());
    QCOMPARE(d.springs, 0);
    QCOMPARE(d.fixed.size(), std::size_t(3));
    // The group's voxels are (last,last,last), (0,last,last), (last,0,last), (last,last,0):
    // the first of its copies by position is the corner x = 0 of the second one.
    const std::array<double, 3> at = d.nodes.at(d.fixed.begin()->first.first);
    QCOMPARE(at, (std::array<double, 3>{ 0, double(n), double(n) }));
}

void TestFemConnectivity::testSpringsWhenTheMainPartMissesTheCorner()
{
    // The corner voxel is a loose part; the main one is a frame through (2, 2, 2).
    const int n = 6;
    auto g = gridOf(n, { { 0, 0, 0 } });
    for (int i = 0; i < n; ++i) g->rows()[i][2][2] = g->rows()[2][i][2] = g->rows()[2][2][i] = 1;
    const Deck d = parse(faceDeck(*g));
    QCOMPARE(deckError(d, *g), QString());
    QCOMPARE(d.springs, 3);
    QCOMPARE(d.fixed.size(), std::size_t(3));
    QCOMPARE(d.fixed.begin()->first.first, d.groundNode);
    QCOMPARE(d.nodes.at(d.groundNode), (std::array<double, 3>{ 0, 2, 2 }));   // nearest of the frame

    // Without the loose voxel the springs are those of the old deck.
    g->rows()[0][0][0] = 0;
    const QRegularExpression stiffness("^R,2,.*$", QRegularExpression::MultilineOption);
    const QString face = stiffness.match(faceDeck(*g)).captured(), old = stiffness.match(referenceDeck(*g)).captured();
    QVERIFY(!face.isEmpty());
    QCOMPARE(face, old);
}

void TestFemConnectivity::testDenseCubeIsTheSharedMesh()
{
    auto g = VoxelGrid::create(5);
    for (std::size_t i = 0; i < g->voxelCount(); ++i) g->data()[i] = int32_t(1 + i % 7);
    const Deck face = parse(faceDeck(*g)), old = parse(referenceDeck(*g));
    QCOMPARE(deckError(face, *g), QString());
    QVERIFY(face.nodes == old.nodes);
    QVERIFY(face.elements == old.elements);
}

void TestFemConnectivity::testSharedDlcaDeckIsUnchanged()
{
    auto g = generate("DLCA", 14, 549, 7);
    QVERIFY(g);
    QVERIFY(hasWeakContacts(*g));
    ApdlWrapper wr;
    wr.setFemConnectivity(Parameters::resolveFemConnectivity("DLCA", "shared"));
    QVERIFY(deckOf(wr, *g) == referenceDeck(*g));
}

void TestFemConnectivity::testOtherAlgorithmsAreUnchanged_data()
{
    QTest::addColumn<QString>("algorithm");
    QTest::addColumn<QString>("family");
    QTest::addColumn<bool>("weak");   // the structure must have edge or corner contacts
    const QStringList names = AlgorithmFactory::instance().algorithmNames();
    for (const QString& name : names)
        if (name != "DLCA") QTest::newRow(qPrintable(name)) << name << QString() << false;
    QTest::newRow("Moore") << "Moore" << QString() << false;
    QTest::newRow("Lattice noise") << "Lattice" << "noise_skeletal" << true;
    QTest::newRow("Lattice octet") << "Lattice" << "octet" << true;
}

void TestFemConnectivity::testOtherAlgorithmsAreUnchanged()
{
    QFETCH(QString, algorithm);
    QFETCH(QString, family);
    QFETCH(bool, weak);
    if (!family.isEmpty()) {
        Parameters::instance()->setLatticeFamily(family);
        Parameters::instance()->setRelativeDensity(0.2);
        Parameters::instance()->setNoiseSmooth(0.04);
    }
    auto g = generate(algorithm, 16, 20, 7);
    QVERIFY(g);
    if (weak) QVERIFY(hasWeakContacts(*g));

    ApdlWrapper wr;   // set up as StressAnalysis does, from the structure's own name
    Parameters::setGrid(g);
    wr.setFemConnectivity(Parameters::resolveFemConnectivity(Parameters::structureAlgorithm(), Parameters::fem_connectivity));
    QCOMPARE(wr.femConnectivity(), FemConnectivity::Shared);
    QVERIFY(deckOf(wr, *g) == referenceDeck(*g));
    QVERIFY(wr.faceMesh().nodePos.empty());   // the DLCA mesher did not run
}

void TestFemConnectivity::testModeOfAnAlgorithm_data()
{
    QTest::addColumn<QString>("algorithm");
    QTest::addColumn<QString>("setting");
    QTest::addColumn<bool>("face");
    QTest::addColumn<bool>("refused");
    QTest::newRow("DLCA auto") << "DLCA" << "auto" << true << false;
    QTest::newRow("dlca auto") << "dlca" << "auto" << true << false;
    QTest::newRow("DLCA face") << "DLCA" << "face" << true << false;
    QTest::newRow("DLCA shared") << "DLCA" << "shared" << false << false;
    QTest::newRow("unknown auto") << "" << "auto" << false << false;
    QTest::newRow("unknown shared") << "" << "shared" << false << false;
    QTest::newRow("unknown face") << "" << "face" << false << true;
    QTest::newRow("Neural auto") << "Neural" << "auto" << false << false;
    QTest::newRow("Neural face") << "Neural" << "face" << false << true;
    QStringList others = AlgorithmFactory::instance().algorithmNames();
    others << "Moore" << "Neumann" << "Radial" << "Probability Circle" << "Probability Ellipse";
    others.removeAll("DLCA");
    for (const QString& name : std::as_const(others)) {
        QTest::newRow(qPrintable(name + " auto")) << name << "auto" << false << false;
        QTest::newRow(qPrintable(name + " shared")) << name << "shared" << false << false;
        QTest::newRow(qPrintable(name + " face")) << name << "face" << false << true;
    }
}

void TestFemConnectivity::testModeOfAnAlgorithm()
{
    QFETCH(QString, algorithm);
    QFETCH(QString, setting);
    QFETCH(bool, face);
    QFETCH(bool, refused);
    QString error;
    const FemConnectivity mode = Parameters::resolveFemConnectivity(algorithm, setting, &error);
    QCOMPARE(mode == FemConnectivity::Face, face);
    QCOMPARE(!error.isEmpty(), refused);

    // The same through the current structure, with the panel on DLCA throughout.
    auto g = gridOf(4, { { 0, 0, 0 } });
    g->setAlgorithm(algorithm.toStdString());
    Parameters::setGrid(g);
    Parameters::instance()->setAlgorithm("DLCA");
    Parameters::fem_connectivity = setting;
    QCOMPARE(Parameters::femConnectivityError(), error);
}

void TestFemConnectivity::testFaceIsRefusedOnTheCommandLine()
{
    const auto run = [](const QString& algorithm, const QString& mode, QString* error) {
        Parameters::resetDefaults();
        QCommandLineParser parser;
        Commandline_Parser::setupParser(parser);
        parser.process(QStringList{ "MatViz3D", "--nogui", "--algorithm", algorithm, "--fem_connectivity", mode });
        return Commandline_Parser::processOptions(parser, error);
    };
    QString error;
    QVERIFY2(run("DLCA", "face", &error), qPrintable(error));
    QCOMPARE(Parameters::fem_connectivity, QString("face"));
    QVERIFY2(run("Voronoi", "shared", &error), qPrintable(error));
    QVERIFY(!run("Voronoi", "face", &error));
    QVERIFY2(error.contains("DLCA structures only"), qPrintable(error));
    QVERIFY(!run("DLCA", "edges", &error));
    QVERIFY2(error.contains("auto, shared or face"), qPrintable(error));
}

// Voronoi generated, the panel switched to DLCA, a solve saved and the file read back: it is
// still a Voronoi structure and its nodes are not split.
void TestFemConnectivity::testFileNamesTheStructureNotThePanel()
{
    QTemporaryDir dir;
    auto g = generate("Voronoi", 8, 5, 3);
    QVERIFY(g);
    Parameters::setGrid(g);
    const auto saveAndRead = [&](const char* name) {
        const std::string path = dir.filePath(name).toStdString();
        {
            HDF5Wrapper out(path);
            saveGeometryMetadataToHDF5(out, "/1", "ansys", g->size(), g->rows());
        }
        HDF5Wrapper in(path, true);
        return readGeometryMetadataFromHDF5(in, "/1").algorithm;
    };
    // Panel and structure agree: the name is what the panel's was.
    Parameters::instance()->setAlgorithm("Voronoi");
    QCOMPARE(saveAndRead("same.h5"), QString("Voronoi"));

    Parameters::instance()->setAlgorithm("DLCA");
    const QString read = saveAndRead("panel.h5");
    QCOMPARE(read, QString("Voronoi"));

    auto opened = VoxelGrid::copyOf(g->rows(), g->size());
    opened->setAlgorithm(Parameters::openedGridAlgorithm(*opened, read));
    Parameters::setGrid(opened);
    QCOMPARE(Parameters::structureAlgorithm(), QString("Voronoi"));
    QCOMPARE(Parameters::resolveFemConnectivity(Parameters::structureAlgorithm(), "auto"), FemConnectivity::Shared);
    // An unnamed structure: the panel's name, as before.
    opened->setAlgorithm({});
    QCOMPARE(saveAndRead("unknown.h5"), QString("DLCA"));
}

void TestFemConnectivity::testNeuralCellKeepsThePanelNameInTheFile()
{
    QTemporaryDir dir;
    auto g = gridOf(4, { { 0, 0, 0 }, { 1, 1, 0 } });
    g->setAlgorithm(VoxelGrid::kNeural);
    Parameters::setGrid(g);
    Parameters::instance()->setAlgorithm("DLCA");
    const std::string path = dir.filePath("neural.h5").toStdString();
    {
        HDF5Wrapper out(path);
        saveGeometryMetadataToHDF5(out, "/1", "ansys", g->size(), g->rows());
    }
    HDF5Wrapper in(path, true);
    const QString read = readGeometryMetadataFromHDF5(in, "/1").algorithm;
    QCOMPARE(read, QString("DLCA"));
    // Read back after the solve: the same voxels stay a Neural cell.
    auto opened = VoxelGrid::copyOf(g->rows(), g->size());
    QCOMPARE(Parameters::openedGridAlgorithm(*opened, read), std::string("Neural"));
    // Another structure takes the file's name.
    opened->rows()[3][3][3] = 1;
    QCOMPARE(Parameters::openedGridAlgorithm(*opened, read), std::string("DLCA"));
}

// Two voxels meeting along an edge, a different value on every node: each voxel must get its
// own after a save and a load, where the coordinate alone would return one of the two.
void TestFemConnectivity::testSavedFaceResultsAreReadByNode()
{
    QTemporaryDir dir;
    auto g = gridOf(4, { { 1, 1, 1 }, { 2, 2, 1 } });
    const feconn::FaceMesh mesh = feconn::buildFaceMesh(g->rows(), g->size());
    QCOMPARE(mesh.nodePos.size(), std::size_t(16));
    std::vector<std::vector<float>> rows;
    for (std::size_t i = mesh.nodePos.size(); i-- > 0;) {   // the order of the rows is free
        std::vector<float> row(EpsEQV + 1, 0.0f);
        row[ID] = float(i + 1);
        for (std::size_t a = 0; a < 3; ++a) row[std::size_t(X) + a] = float(mesh.nodePos[i][a]);
        row[SX] = 100.0f + float(i);
        rows.push_back(row);
    }

    const std::string path = dir.filePath("face.h5").toStdString();
    {
        HDF5Wrapper out(path);
        saveGeometryMetadataToHDF5(out, "/1", "ansys", g->size(), g->rows());
        QCOMPARE(readFemConnectivity(out, "/1"), QString());
        writeFemConnectivity(out, "/1", QString());
        QCOMPARE(readFemConnectivity(out, "/1"), QString());   // nothing written for other algorithms
        writeFemConnectivity(out, "/1", "face");
        QCOMPARE(readFemConnectivity(out, "/1"), QString("face"));
    }

    ApdlWrapper wr;
    wr.loadstep_results = rows;
    wr.createResultNodesHash();
    QCOMPARE(wr.getValAtCorner(1, 1, 1, 1, 1, 0, SX), wr.getValAtCorner(2, 2, 1, 0, 0, 0, SX));   // by coordinate
    QVERIFY(wr.restoreFaceMesh(g->rows(), g->size()));
    for (const V3& v : { V3{ 1, 1, 1 }, V3{ 2, 2, 1 } })
        for (const auto& c : feconn::kCorner)
            QCOMPARE(wr.getValAtCorner(v[0], v[1], v[2], c[0], c[1], c[2], SX),
                     100.0f + float(mesh.nodeAt(v[0], v[1], v[2], c[0], c[1], c[2])));
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const auto v = wr.voxelOfRow(r, g->size());
        QVERIFY(g->rows()[v[0]][v[1]][v[2]] != 0);
    }

    // Results of another mesh are not forced onto this one.
    ApdlWrapper other;
    rows[0][X] += 1.0f;
    other.loadstep_results = rows;
    other.createResultNodesHash();
    QVERIFY(!other.restoreFaceMesh(g->rows(), g->size()));
    QCOMPARE(other.femConnectivity(), FemConnectivity::Shared);
}
