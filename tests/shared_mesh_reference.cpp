#include "shared_mesh_reference.h"

#include <algorithm>
#include <array>
#include <cmath>

// Frozen copy of ansysWrapper::createFEfromArray8Node() and applyPeriodicBC() as they were
// before --fem_connectivity was added (commit 0dc43d2). Do not edit: the tests compare the
// APDL of today's shared-node path with it byte by byte.

void SharedMeshReference::createFEfromArray8Node(int32_t*** voxels, short int numCubes, int /*numSeeds*/, bool is_random_orientation,
                                          const std::vector<std::array<double,3>>& sharedOrientations)
{
    this->ansys_to_voxel_map.clear();
    this->m_numCubes = numCubes;
    m_weakSpringDone = false;   // new mesh -> springs must be created again
    // One local coordinate system per grain id, 0 .. the largest id in the
    // grid, each at its grain's centroid. Both used to come from
    // crystallization_seeds.csv in the working directory, written by the last
    // generation: a cell opened from HDF5 / Dataset / Neural, or a directory
    // the file could not be written to, meshed with another structure's seed
    // count (grains past it fell back to the global CS, i.e. lost their
    // orientation), and without the file no element was created at all. ESYS
    // takes only the orientation of a Cartesian CS, so the origin is
    // informational (where ANSYS draws the triad).
    int32_t maxGrain = 0;
    for (int i = 0; i < numCubes; i++)
        for (int j = 0; j < numCubes; j++)
            for (int k = 0; k < numCubes; k++)
                maxGrain = std::max(maxGrain, voxels[i][j][k]);
    std::vector<std::array<double, 4>> centroid(size_t(maxGrain) + 1, { 0.0, 0.0, 0.0, 0.0 });
    for (int i = 0; i < numCubes; i++)
        for (int j = 0; j < numCubes; j++)
            for (int k = 0; k < numCubes; k++)
            {
                const int32_t g = voxels[i][j][k];
                if (g <= 0) continue;
                centroid[g][0] += i; centroid[g][1] += j; centroid[g][2] += k; centroid[g][3] += 1.0;
            }

    m_texture.setSeed(this->seed);
    if (!m_useCustomTexture) {
        m_texture.setMode(is_random_orientation ? TextureLibrary::Mode::Random
                                                : TextureLibrary::Mode::Cube);
    }

    for (int i = 0; i <= maxGrain; ++i)
    {
        double x = 0, y = 0, z = 0;

        if (i != 0 && centroid[i][3] > 0)
        {
            x = centroid[i][0] / centroid[i][3];
            y = centroid[i][1] / centroid[i][3];
            z = centroid[i][2] / centroid[i][3];
        }

        qDebug() << x << y << z;
        if (i < (int)sharedOrientations.size()) {
            const auto& o = sharedOrientations[i]; // Bunge ZXZ radians (phi1,Phi,phi2)
            this->createLocalCS(o[0], o[1], o[2], x, y, z);
        } else {
            this->createLocalCS(is_random_orientation, x, y, z);
        }
    }

    static const float node_coordinates[9][3] =
        {
            {-999, -999, -999},
            {0.0, 0.0, 0.0}, // 1
            {1.0, 0.0, 0.0}, // 2
            {1.0, 1.0, 0.0}, // 3
            {0.0, 1.0, 0.0}, // 4
            {0.0, 0.0, 1.0}, // 5
            {1.0, 0.0, 1.0}, // 6
            {1.0, 1.0, 1.0}, // 7
            {0.0, 1.0, 1.0}  // 8
        };

    n3d::node3d key;
    QVector<int> elements;
    QVector<int> tmp_elements(8);
    int node_number = 0;

    int approx_num_nodes = pow(numCubes + 1, 3); // Estimate for memory allocation
    nodes.reserve(approx_num_nodes);
    QHash<int, n3d::node3d> reverse_nodes;
    reverse_nodes.reserve(approx_num_nodes);

    qDebug() << "Creating nodes for 8-node elements";
    for (int i = 0; i < numCubes; i++)
    {
        for (int j = 0; j < numCubes; j++)
            for (int k = 0; k < numCubes; k++)
            {
                if (voxels[i][j][k] == 0) // Skip empty cells
                    continue;

                // ix = i, iy = j, iz = k
                int original_1d_index = k * (numCubes * numCubes) + j * numCubes + i;
                ansys_to_voxel_map.push_back(original_1d_index);

                for (int l = 1; l <= 8; l++)
                {
                    key.data[0] = node_coordinates[l][0] + i;
                    key.data[1] = node_coordinates[l][1] + j;
                    key.data[2] = node_coordinates[l][2] + k;

                    if (nodes.contains(key))
                    {
                        tmp_elements[l - 1] = nodes[key];
                    }
                    else
                    {
                        nodes.insert(key, node_number);
                        reverse_nodes.insert(node_number, key);
                        tmp_elements[l - 1] = node_number;
                        node_number++;
                    }
                }
                elements.append(tmp_elements);
            }
        if (i % 3 == 0)
        {
            qDebug() << "Progress: " << i * 100 / numCubes << "%";
        }
    }

    int total_voxels = 0;
    int solid_voxels = 0;
    for (int i = 0; i < numCubes; i++)
        for (int j = 0; j < numCubes; j++)
            for (int k = 0; k < numCubes; k++)
            {
                total_voxels++;
                if (voxels[i][j][k] != 0)
                    solid_voxels++;
            }

    m_solid_fraction = (total_voxels > 0)
                           ? (double)solid_voxels / (double)total_voxels
                           : 1.0;
    m_porosity = 1.0 - m_solid_fraction;

    qDebug() << "Solid fraction (from voxels):" << m_solid_fraction;
    qDebug() << "Porosity:" << m_porosity;

    QTextStream apdl(&m_apdl);

    // Write nodes
    apdl << "NBLOCK,3,,13" << Qt::endl;
    apdl << "(1i9,3e20.9e3)" << Qt::endl;
    for (auto ni = nodes.constBegin(); ni != nodes.constEnd(); ni++)
    {
        apdl.setFieldWidth(9);
        apdl << ni.value() + 1;
        apdl.setFieldWidth(20);
        apdl << QString::number(ni.key().data[0], 'E', 9)
             << QString::number(ni.key().data[1], 'E', 9)
             << QString::number(ni.key().data[2], 'E', 9);
        apdl.setFieldWidth(0);
        apdl << Qt::endl;
    }
    apdl << -1 << Qt::endl;

    // Write element type
    apdl << "ET,1,185" << Qt::endl;

    // Write elements
    apdl << "EBLOCK,19,SOLID,,2" << Qt::endl;
    apdl << "(19i9)" << Qt::endl;
    size_t el_size = elements.size();
    int max_created_cs_id = m_lcs - 1;

    for (size_t ei = 0; ei < el_size; ei += 8)
    {
        key = reverse_nodes.value(elements[ei]);
        int kx = (int)key[0], ky = (int)key[1], kz = (int)key[2];

        // Multi-phase structures hand in a grain -> material table; without one
        // every element is material 1, as it always was.
        const int32_t grain_id = voxels[kx][ky][kz];
        int mat_id = 1;
        if (grain_id > 0 && grain_id < (int32_t)m_grainMaterial.size())
            mat_id = m_grainMaterial[grain_id];

        int el_id = 1;
        int real_const = 1;
        int sec_id = 1;
        int calculated_cs_id = voxels[kx][ky][kz] + 11; // 11 - first ansys user-def coord sys
        int coord_sys_id = (calculated_cs_id > max_created_cs_id) ? 0 : calculated_cs_id;
        int bd_flag = 0;
        int sld_ref = 0;
        int el_shape = 0;
        int el_num_nodes = 8;
        int exclude_key = 0;
        int el_number = ei / el_num_nodes + 1;

        apdl.setFieldWidth(9);
        apdl << mat_id << el_id << real_const << sec_id << coord_sys_id << bd_flag << sld_ref
             << el_shape << el_num_nodes << exclude_key << el_number;
        for (size_t j = ei; j < ei + 8; j++)
        {
            int node_id = elements[j] + 1; // ANSYS Node ID
            apdl << node_id;

            // We increase the weight of this node by +1.
            this->m_node_weights[node_id]++;
        }
        apdl.setFieldWidth(0);
        apdl << Qt::endl;

        if (el_size > 100 && ei % (el_size / 100) == 0)
            qDebug() << "Progress: " << ei * 100 / el_size << "%";
    }
    apdl << -1 << Qt::endl;

    // Switch to global coordinate system
    apdl << "CSYS, 0" << Qt::endl;

    QString FEM_info = "FE Model info:\n\t nodes:%1\n\t elements:%2";
    qInfo().noquote() << FEM_info.arg(nodes.size()).arg(elements.size() / 8);
}

void SharedMeshReference::applyPeriodicBC(double x1, double y1, double z1,
                                   double x2, double y2, double z2,
                                   double eps_x, double eps_y, double eps_z,
                                   double eps_xy, double eps_xz, double eps_yz,
                                   bool solveNow)
{
    this->prep7();
    this->clearBC();
    QTextStream apdl(&m_apdl);

    std::vector<float> eps_vec = {static_cast<float>(eps_x),
                                  static_cast<float>(eps_y),
                                  static_cast<float>(eps_z),
                                  static_cast<float>(eps_xy),
                                  static_cast<float>(eps_yz),
                                  static_cast<float>(eps_xz)};
    this->eps_as_loading.push_back(eps_vec);

    const double Lx = x2 - x1, Ly = y2 - y1, Lz = z2 - z1;

    // Displacement jump for a periodicity vector (dx,dy,dz) connecting a
    // boundary node to its image node: du = eps . (dx,dy,dz), same symmetric
    // tensor convention as EstimateDisplacement() above.
    auto jump = [&](double dx, double dy, double dz) -> std::array<double, 3> {
        return { eps_x  * dx + eps_xy * dy + eps_xz * dz,
                 eps_xy * dx + eps_y  * dy + eps_yz * dz,
                 eps_xz * dx + eps_yz * dy + eps_z  * dz };
    };

    apdl << "!-----Apply periodic (RVE) BC for 3D case -------" << Qt::endl;
    apdl << "CEDELE,ALL" << Qt::endl; // drop any CEs left over from a previous load case
    apdl << "/NOPR" << Qt::endl;

    int eqn = 0;
    // coupleNode(slave, master, d) enforces  u(master) - u(slave) = d,
    // eliminating the slave's DOFs. So d must always be the jump measured
    // FROM the slave TO the master: d = eps . (master_pos - slave_pos).
    // The face pass below has master = slave + (lattice vector), so it passes
    // +jump(...); the edge pass has it the other way round (the slave is the
    // offset node, the master is the reference edge it is an image of), so it
    // must pass the NEGATED offset. Getting that backwards flips the sign of
    // the jump on the 28 edge nodes of each face while the 49 face-interior
    // and 4 corner nodes stay correct, which drags the realised macroscopic
    // strain down to (49 + 1 - 14)/64 = 36/64 = 0.5625 of the applied value
    // (weights: 1 per interior node, 1/2 per edge node, 1/4 per corner) and
    // scales the whole effective stiffness by the same factor.
    auto coupleNode = [&](int slave_id, int master_id, const std::array<double, 3>& d) {
        // slave.Lab - master.Lab = -d  <=>  master.Lab - slave.Lab = d
        apdl << "CE," << ++eqn << "," << -d[0] << "," << slave_id << ",UX,1," << master_id << ",UX,-1" << Qt::endl;
        apdl << "CE," << ++eqn << "," << -d[1] << "," << slave_id << ",UY,1," << master_id << ",UY,-1" << Qt::endl;
        apdl << "CE," << ++eqn << "," << -d[2] << "," << slave_id << ",UZ,1," << master_id << ",UZ,-1" << Qt::endl;
    };

    // ── Corners: pin the reference corner (x1,y1,z1) to remove rigid-body
    //    translation; prescribe the other 7 directly since their offset from
    //    the reference corner is known exactly (no need for CE there). ──
    const double cornerOffsets[8][3] = {
        {x1,y1,z1}, {x2,y1,z1}, {x1,y2,z1}, {x2,y2,z1},
        {x1,y1,z2}, {x2,y1,z2}, {x1,y2,z2}, {x2,y2,z2}
    };

    n3d::node3d refKey;
    refKey.data[0] = static_cast<float>(x1);
    refKey.data[1] = static_cast<float>(y1);
    refKey.data[2] = static_cast<float>(z1);

    const int refId = nodes.contains(refKey) ? nodes[refKey] + 1 : 0;
    if (refId) {
        // Dense case: pin the reference corner -> removes rigid-body translation.
        apdl << "D," << refId << ",UX,0" << Qt::endl;
        apdl << "D," << refId << ",UY,0" << Qt::endl;
        apdl << "D," << refId << ",UZ,0" << Qt::endl;
    } else {
        // Porous case: the reference corner lies in a pore. Tie the nearest
        // existing node to an extra "ground" node with three very weak
        // COMBIN14 springs (one per direction). The springs only remove the
        // rigid-body translation; their stiffness is ~1e-6 of the material,
        // so they carry practically no load.
        int nearId = 0;
        double nearPos[3] = {0, 0, 0}, best = 1e300;
        for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
            const double dx = it.key()[0] - x1, dy = it.key()[1] - y1, dz = it.key()[2] - z1;
            const double r2 = dx * dx + dy * dy + dz * dz;
            if (r2 < best) {
                best = r2; nearId = it.value() + 1;
                nearPos[0] = it.key()[0]; nearPos[1] = it.key()[1]; nearPos[2] = it.key()[2];
            }
        }
        if (!nearId) {
            qWarning() << "[applyPeriodicBC] Mesh has no nodes -- skipping periodic BC.";
            return;
        }
        const int groundId = nodes.size() + 1;  // first free node number

        if (!m_weakSpringDone) {               // model edits: once per mesh
            const double kWeak = 1e-6 * (m_maxC11 > 0 ? m_maxC11 : 1e11);
            apdl << "N," << groundId << "," << nearPos[0] << "," << nearPos[1] << "," << nearPos[2] << Qt::endl;
            for (int dir = 1; dir <= 3; ++dir) {   // ET/REAL 2,3,4 = UX,UY,UZ springs
                const int et = dir + 1;
                apdl << "ET," << et << ",COMBIN14" << Qt::endl;
                apdl << "KEYOPT," << et << ",2," << dir << Qt::endl;  // 1-D spring along UX/UY/UZ
                apdl << "R," << et << "," << kWeak << Qt::endl;
                apdl << "TYPE," << et << Qt::endl << "REAL," << et << Qt::endl;
                apdl << "E," << nearId << "," << groundId << Qt::endl;  // auto element number
            }
            apdl << "TYPE,1" << Qt::endl << "REAL,1" << Qt::endl;
            m_weakSpringDone = true;
            qDebug() << "[applyPeriodicBC] Reference corner in a pore: weak springs (k =" << kWeak
                     << ") from node" << nearId << "at" << nearPos[0] << nearPos[1] << nearPos[2]
                     << "to ground node" << groundId;
        }

        // Ground follows the affine field u = eps . (x - x1): re-applied every
        // load case, because clearBC() (LSCLEAR,ALL) deletes all constraints.
        const auto g = jump(nearPos[0] - x1, nearPos[1] - y1, nearPos[2] - z1);
        apdl << "D," << groundId << ",UX," << g[0] << Qt::endl;
        apdl << "D," << groundId << ",UY," << g[1] << Qt::endl;
        apdl << "D," << groundId << ",UZ," << g[2] << Qt::endl;
    }

    int nCorner = refId ? 1 : 0, nCornerMissing = refId ? 0 : 1;
    for (int c = 1; c < 8; ++c) {
        n3d::node3d k;
        k.data[0] = static_cast<float>(cornerOffsets[c][0]);
        k.data[1] = static_cast<float>(cornerOffsets[c][1]);
        k.data[2] = static_cast<float>(cornerOffsets[c][2]);
        if (!nodes.contains(k)) { ++nCornerMissing; continue; }
        int id = nodes[k] + 1;
        auto d = jump(cornerOffsets[c][0] - x1, cornerOffsets[c][1] - y1, cornerOffsets[c][2] - z1);
        apdl << "D," << id << ",UX," << d[0] << Qt::endl;
        apdl << "D," << id << ",UY," << d[1] << Qt::endl;
        apdl << "D," << id << ",UZ," << d[2] << Qt::endl;
        ++nCorner;
    }

    // ── Edges: for every position t along each edge direction there are 4
    //    periodic images (one per parallel edge). Couple ALL existing images
    //    to the first existing one. The old scheme coupled only to the fixed
    //    reference edge; in a porous RVE that image is often missing, the
    //    remaining images stayed free and acted as hinges -> small pivot. ──
    int nEdgeSlave = 0, nEdgeGroups = 0, nEdgeLone = 0;
    const double lo[3] = {x1, y1, z1}, hi[3] = {x2, y2, z2};
    for (int axis = 0; axis < 3; ++axis) {               // free axis of the edge
        const int a = (axis + 1) % 3, b = (axis + 2) % 3; // the two fixed axes
        for (int t = int(lo[axis]) + 1; t < int(hi[axis]); ++t) {  // corners excluded
            double pos[4][3];
            int id[4], master = -1, nExist = 0;
            for (int i = 0; i < 4; ++i) {
                pos[i][axis] = t;
                pos[i][a] = (i & 1) ? hi[a] : lo[a];
                pos[i][b] = (i & 2) ? hi[b] : lo[b];
                n3d::node3d k;
                k.data[0] = float(pos[i][0]); k.data[1] = float(pos[i][1]); k.data[2] = float(pos[i][2]);
                const auto f = nodes.constFind(k);
                id[i] = (f == nodes.constEnd()) ? 0 : f.value() + 1;
                if (id[i]) { ++nExist; if (master < 0) master = i; }
            }
            if (nExist == 0) continue;
            if (nExist == 1) { ++nEdgeLone; continue; }   // nothing to tie it to
            ++nEdgeGroups;
            for (int i = 0; i < 4; ++i) {
                if (!id[i] || i == master) continue;
                // d = eps . (master_pos - slave_pos), see coupleNode()
                coupleNode(id[i], id[master],
                           jump(pos[master][0] - pos[i][0],
                                pos[master][1] - pos[i][1],
                                pos[master][2] - pos[i][2]));
                ++nEdgeSlave;
            }
        }
    }

    // ── Faces: single pass over all nodes, classified by how many of the
    //    6 bounding planes each one sits on (edges handled above). ──
    int nFaceSlave = 0, nFaceMissing = 0, nFaceFree = 0;
    int nInterior = 0;
    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        const n3d::node3d& key = it.key();
        double nx = key[0], ny = key[1], nz = key[2];

        bool onX1 = (nx == x1), onX2 = (nx == x2);
        bool onY1 = (ny == y1), onY2 = (ny == y2);
        bool onZ1 = (nz == z1), onZ2 = (nz == z2);
        int numPlanes = (onX1 || onX2) + (onY1 || onY2) + (onZ1 || onZ2);

        if (numPlanes == 0) { ++nInterior; continue; }
        if (numPlanes == 3) continue; // corner, handled above
        if (numPlanes == 2) continue; // edge, handled by the edge pass above

        // numPlanes == 1: face node. Only emit from the min-plane side,
        // referencing its exact counterpart on the opposite (max) face --
        // the max-plane side needs no CE of its own, it's already the
        // master referenced here.
        if (onX1) {
            n3d::node3d mk; mk.data[0] = static_cast<float>(x2); mk.data[1] = key[1]; mk.data[2] = key[2];
            if (!nodes.contains(mk)) { ++nFaceMissing; continue; }
            coupleNode(it.value() + 1, nodes[mk] + 1, jump(Lx, 0, 0)); ++nFaceSlave;
        } else if (onY1) {
            n3d::node3d mk; mk.data[0] = key[0]; mk.data[1] = static_cast<float>(y2); mk.data[2] = key[2];
            if (!nodes.contains(mk)) { ++nFaceMissing; continue; }
            coupleNode(it.value() + 1, nodes[mk] + 1, jump(0, Ly, 0)); ++nFaceSlave;
        } else if (onZ1) {
            n3d::node3d mk; mk.data[0] = key[0]; mk.data[1] = key[1]; mk.data[2] = static_cast<float>(z2);
            if (!nodes.contains(mk)) { ++nFaceMissing; continue; }
            coupleNode(it.value() + 1, nodes[mk] + 1, jump(0, 0, Lz)); ++nFaceSlave;
        } else {
            // lone max-side face node (onX2/onY2/onZ2) -- already covered
            // as the master reference from the corresponding min-side node.
            ++nFaceFree;
        }
    }

    qDebug() << "[applyPeriodicBC] [DEBUG] nodes total =" << nodes.size()
             << " interior =" << nInterior
             << " | corners: pinned+prescribed =" << nCorner << " missing =" << nCornerMissing
             << " | edges: slave(CE) =" << nEdgeSlave << " groups =" << nEdgeGroups << " lone =" << nEdgeLone
             << " | faces: slave(CE) =" << nFaceSlave << " free(master) =" << nFaceFree << " missing =" << nFaceMissing
             << " | CE equations written =" << eqn;

    apdl << "/GOPR" << Qt::endl;
    apdl << "!-----END periodic BC -------" << Qt::endl;
    apdl << "NSEL,S, , ,all" << Qt::endl;
    if (solveNow) {
        // Solve against the CEs just written, before the next load case
        // deletes them. Appends one result set to the .rst.
        //
        // TIME must be set explicitly: saveAll()/saveElementAverages() name
        // their per-set output ls_%current_time%.csv / lse_%current_time%.csv,
        // and load_loadstep(n) reads ls_<n>.csv. LSSOLVE supplies TIME = load
        // step number on its own; a bare SOLVE would leave every set at the
        // static default TIME = 1, so all six would land in ls_1.csv and
        // overwrite each other. eps_as_loading was just push_back'd, so its
        // size is this load case's 1-based index.
        apdl << "FINISH" << Qt::endl;
        apdl << "/SOL" << Qt::endl;
        apdl << "TIME," << (int)this->eps_as_loading.size() << Qt::endl;
        apdl << "SOLVE" << Qt::endl;
        // Leave the stream in /POST1 with this case's (single) result set
        // loaded. Editing the model in /PREP7 between solves restarts the
        // analysis, so the .rst is REWRITTEN rather than appended to -- the
        // caller must therefore extract this case's results now, before the
        // next applyPeriodicBC() overwrites them.
        apdl << "FINISH" << Qt::endl;
        apdl << "/POST1" << Qt::endl;
    } else {
        apdl << "LSWRITE," << Qt::endl;
    }
}

