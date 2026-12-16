#include "polycrystall.h"
#include "algorithmplugin.h"
#include "parameters.h"
#include <cmath>
#include <QDebug>
#include <omp.h>
#include <algorithm>
#include <parallel/algorithm>
#include <array>
#include <cstdint>

namespace {

const std::array<std::array<int32_t, 3>, 6> NEUMANN_OFFSETS = {{
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
}};

const std::array<std::array<int32_t, 3>, 18> RADIAL_OFFSETS = {{
    {-1, 0, 0}, {1, 0, 0}, {0, -1, 0},
    {0, 1, 0}, {0, 0, -1}, {0, 0, 1},
    {-1, -1, 0}, {-1, 1, 0}, {1, -1, 0},
    {1, 1, 0}, {-1, 0, -1}, {-1, 0, 1},
    {1, 0, -1}, {1, 0, 1}, {0, -1, -1},
    {0, -1, 1}, {0, 1, -1}, {0, 1, 1}
}};

const std::array<std::array<int32_t, 3>, 26> MOORE_OFFSETS = {{
    {-1, -1, -1}, {-1, -1, 0}, {-1, -1, 1},
    {-1, 0, -1},  {-1, 0, 0},  {-1, 0, 1},
    {-1, 1, -1},  {-1, 1, 0},  {-1, 1, 1},
    {0, -1, -1},  {0, -1, 0},  {0, -1, 1},
    {0, 0, -1},                {0, 0, 1},
    {0, 1, -1},   {0, 1, 0},   {0, 1, 1},
    {1, -1, -1},  {1, -1, 0},  {1, -1, 1},
    {1, 0, -1},   {1, 0, 0},   {1, 0, 1},
    {1, 1, -1},   {1, 1, 0},   {1, 1, 1}
}};

} // anonymous namespace

Polycrystall::Polycrystall()
{
}

Polycrystall::Polycrystall(short int numCubes, int numColors, Neighborhood neighborhood, bool isThinLayer, const QString& layerDirection)
    : m_neighborhood(neighborhood)
{
    this->numCubes = numCubes;
    this->numColors = numColors;
    this->flags.isThinLayer = isThinLayer;
    this->m_layerDirection = layerDirection;
}

void Polycrystall::setNeighborhood(Neighborhood neighborhood)
{
    m_neighborhood = neighborhood;
}

Polycrystall::Neighborhood Polycrystall::getNeighborhood() const
{
    return m_neighborhood;
}

Polycrystall::Neighborhood Polycrystall::neighborhoodFromString(const QString& name)
{
    QString s = name.trimmed();
    if (s.contains("neumann", Qt::CaseInsensitive) || s == "6")
        return Neighborhood::Neumann;
    if (s.contains("radial", Qt::CaseInsensitive) || s == "18")
        return Neighborhood::Radial;
    return Neighborhood::Moore;
}

QString Polycrystall::neighborhoodToString(Neighborhood neighborhood)
{
    switch (neighborhood) {
    case Neighborhood::Neumann:
        return QStringLiteral("von Neumann (6)");
    case Neighborhood::Radial:
        return QStringLiteral("Radial (18)");
    case Neighborhood::Moore:
    default:
        return QStringLiteral("Moore (26)");
    }
}

void Polycrystall::Initialization(bool isWaveGeneration)
{
    flags.isThinLayer = flags.isThinLayer || Parameters::instance()->getIsThinLayer();
    if (!Parameters::instance()->getLayerDirection().isEmpty()) {
        m_layerDirection = Parameters::instance()->getLayerDirection();
    }
    Parent_Algorithm::Initialization(isWaveGeneration);

    QString neighDesc;
    switch (m_neighborhood) {
    case Neighborhood::Neumann:
        neighDesc = "6-neighbor (von Neumann)";
        break;
    case Neighborhood::Radial:
        neighDesc = "18-neighbor (Radial)";
        break;
    case Neighborhood::Moore:
    default:
        neighDesc = "26-neighbor (Moore)";
        break;
    }

    QString flagsDesc;
    if (flags.isPeriodicStructure) flagsDesc += ", periodic";
    if (flags.isThinLayer) flagsDesc += QString(", thin layer (%1)").arg(m_layerDirection);

    qDebug().noquote()
        << QString("[Polycrystall] %1^3 grid (%2 voxels), %3 seeds, %4%5")
               .arg(numCubes)
               .arg(static_cast<uint64_t>(numCubes) * numCubes * numCubes)
               .arg(seedPoints.size())
               .arg(neighDesc)
               .arg(flagsDesc);
}

namespace {

inline uint64_t mix64(uint64_t h)
{
    h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
    h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

// Priority of grain `id` for the free voxel with linear index `lin`: a hash of
// (seed, voxel, grain), so no grain id is favoured over another.
inline uint64_t claimHash(uint64_t seed, uint64_t lin, int32_t id)
{
    return mix64(seed * 0xd1b54a32d192ed03ULL ^ lin * 0x9e3779b97f4a7c15ULL
                 ^ static_cast<uint64_t>(static_cast<uint32_t>(id)) * 0xc2b2ae3d27d4eb4fULL);
}

// Strict total order of the candidates for one voxel: smaller hash wins, the
// id only breaks an exact tie of the hashes.
inline bool claimBefore(uint64_t seed, uint64_t lin, int32_t a, int32_t b)
{
    const uint64_t ha = claimHash(seed, lin, a), hb = claimHash(seed, lin, b);
    return ha < hb || (ha == hb && a < b);
}

} // anonymous namespace

// One step of the automaton, independent of the thread count (BUG-021).
// Claim phase: every front voxel offers its grain id to its free neighbours; a
// voxel being claimed holds -id, and an atomic minimum under claimBefore()
// keeps the best candidate whatever order the threads come in. The thread
// that turns a 0 into a claim records the voxel, so each is recorded once.
// Write phase: the claims become grain ids. The new front is sorted by linear
// index. Front voxels always hold committed (positive) ids, so the candidates
// of a voxel are exactly its neighbours on the previous front.
template <size_t N>
void Polycrystall::stepNeighborhood(const std::array<std::array<int32_t, 3>, N>& offsets)
{
    const unsigned int counter_max = pow(numCubes, 3);
    const uint64_t seed = Parameters::seed;
    const uint64_t n = static_cast<uint64_t>(numCubes);

    const size_t current_size = grains.size();
    std::vector<uint64_t> claimed;   // linear indices of the voxels claimed in this step

#pragma omp parallel
    {
        std::vector<uint64_t> privateClaimed;

#pragma omp for schedule(guided) nowait
        for (size_t i = 0; i < current_size; i++)
        {
            const Coordinate& temp = grains[i];
            const int32_t x = temp.x, y = temp.y, z = temp.z;
            const int32_t id = voxels[x][y][z];
            const int32_t mine = -id;

            for (const auto& offset : offsets)
            {
                int32_t newX = x + offset[0];
                int32_t newY = y + offset[1];
                int32_t newZ = z + offset[2];

                if (flags.isPeriodicStructure == 1)
                {
                    newX = (newX + numCubes) % numCubes;
                    newY = (newY + numCubes) % numCubes;
                    newZ = (newZ + numCubes) % numCubes;
                }

                if (newX < 0 || newX >= numCubes ||
                    newY < 0 || newY >= numCubes ||
                    newZ < 0 || newZ >= numCubes)
                    continue;

                int32_t* cell = &voxels[newX][newY][newZ];
                int32_t cur = __atomic_load_n(cell, __ATOMIC_RELAXED);
                if (cur > 0 || cur == mine) continue;   // taken earlier, or already ours
                const uint64_t lin = (static_cast<uint64_t>(newX) * n + static_cast<uint64_t>(newY)) * n
                                   + static_cast<uint64_t>(newZ);
                for (;;) {
                    if (cur == 0) {
                        if (__atomic_compare_exchange_n(cell, &cur, mine, false,
                                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                            privateClaimed.push_back(lin);
                            break;
                        }
                        continue;   // cur now holds the claim that came first
                    }
                    if (cur == mine || !claimBefore(seed, lin, id, -cur)) break;
                    if (__atomic_compare_exchange_n(cell, &cur, mine, false,
                                                    __ATOMIC_RELAXED, __ATOMIC_RELAXED))
                        break;
                }
            }
        }
#pragma omp critical
        {
            claimed.insert(claimed.end(), privateClaimed.begin(), privateClaimed.end());
        }
    }

    // The new front in linear-index order, whatever order the threads merged in.
    __gnu_parallel::sort(claimed.begin(), claimed.end());

    // Write phase: every claim becomes the id of the grain that won it.
    const int64_t m = static_cast<int64_t>(claimed.size());
    std::vector<Coordinate> newGrains(static_cast<size_t>(m));
#pragma omp parallel for schedule(static)
    for (int64_t i = 0; i < m; ++i) {
        const uint64_t k = claimed[i];
        const Coordinate c{ static_cast<int32_t>(k / (n * n)), static_cast<int32_t>((k / n) % n),
                            static_cast<int32_t>(k % n) };
        int32_t& v = voxels[c.x][c.y][c.z];
        v = -v;
        newGrains[i] = c;
    }

    filled_voxels += static_cast<unsigned int>(m);
    grains = std::move(newGrains);
    IterationNumber++;

    const double fraction = (counter_max > 0) ? (static_cast<double>(filled_voxels) / counter_max) : 1.0;
    const double pct = fraction * 100.0;

    if (getDone()) {
        qDebug().noquote()
            << QString("[Polycrystall] Step %1: filled %2/%3 (%4%) | growth complete")
                   .arg(IterationNumber, 2)
                   .arg(filled_voxels)
                   .arg(counter_max)
                   .arg(pct, 5, 'f', 1);
    } else {
        qDebug().noquote()
            << QString("[Polycrystall] Step %1: filled %2/%3 (%4%) | active front: %5 voxels")
                   .arg(IterationNumber, 2)
                   .arg(filled_voxels)
                   .arg(counter_max)
                   .arg(pct, 5, 'f', 1)
                   .arg(grains.size());
    }
}

void Polycrystall::Next_Iteration()
{
    if (getDone()) return;

    switch (m_neighborhood) {
    case Neighborhood::Neumann:
        stepNeighborhood(NEUMANN_OFFSETS);
        break;
    case Neighborhood::Radial:
        stepNeighborhood(RADIAL_OFFSETS);
        break;
    case Neighborhood::Moore:
    default:
        stepNeighborhood(MOORE_OFFSETS);
        break;
    }
}

bool Polycrystall::getDone() const
{
    return grains.empty() || Parent_Algorithm::getDone();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Plugin registration
// ─────────────────────────────────────────────────────────────────────────────

static std::vector<ParamField> polycrystallSchema()
{
    ParamField dirField{ "layer_direction", "Layer direction", ParamField::Enum, "+Z", {}, {},
                         { "+Z", "-Z", "+X", "-X", "+Y", "-Y" }, "main" };
    dirField.visibleIf = "is_thin_layer";

    std::vector<ParamField> s = {
        { "size",        "Cube size",     ParamField::Int,        10, 1, 1000, {}, "main" },
        { "points",      "Points",        ParamField::PointsMode, 10, 1, 100000,
         { "Size", "Concentration" }, "main" },
        { "is_periodic", "Periodic cell", ParamField::Bool,       false, {}, {}, {}, "main" },
        { "is_thin_layer", "Thin layer",  ParamField::Bool,       false, {}, {}, {}, "main" },
        dirField,
        { "polycrystall_neighborhood", "Neighborhood", ParamField::Enum, "Moore (26)", {}, {},
         { "Moore (26)", "von Neumann (6)", "Radial (18)" }, "main" },
        { "grain_smooth", "Boundary smoothing passes", ParamField::Int, 0, 0, Parameters::kMaxGrainSmooth, {}, "main" },
    };

    s.push_back(materialParamField());

    const std::vector<ParamField> tex = textureParamFields();
    s.insert(s.end(), tex.begin(), tex.end());

    return s;
}

MATVIZ_REGISTER_ALGORITHM(AlgorithmPlugin{
    "Polycrystall",
    "Cellular automaton polycrystalline grain growth with selectable neighborhood "
    "(Moore 26-neighbor, von Neumann 6-neighbor, Radial 18-neighbor), "
    "with material and crystallographic texture selection.",
    /*order=*/ 2,
    polycrystallSchema(),
    [](const Parameters& p) {
        return std::make_shared<Polycrystall>(
            static_cast<short int>(p.getSize()),
            p.getPoints(),
            Polycrystall::neighborhoodFromString(p.getPolycrystallNeighborhood()),
            p.getIsThinLayer(),
            p.getLayerDirection()
        );
    }
});
