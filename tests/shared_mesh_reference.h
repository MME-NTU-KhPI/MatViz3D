#ifndef SHARED_MESH_REFERENCE_H
#define SHARED_MESH_REFERENCE_H

#include "ansyswrapper.h"

// The mesher and the periodic boundary conditions of commit 0dc43d2, for byte-by-byte
// comparison (see shared_mesh_reference.cpp).
class SharedMeshReference : public ansysWrapper
{
public:
    SharedMeshReference() : ansysWrapper(true, false) {}
    const QString& apdl() const { return m_apdl; }

    void createFEfromArray8Node(int32_t*** voxels, short int numCubes, int numSeeds, bool is_random_orientation,
                                const std::vector<std::array<double, 3>>& sharedOrientations);
    void applyPeriodicBC(double x1, double y1, double z1, double x2, double y2, double z2,
                         double eps_x, double eps_y, double eps_z, double eps_xy, double eps_xz, double eps_yz,
                         bool solveNow);
};

#endif // SHARED_MESH_REFERENCE_H
