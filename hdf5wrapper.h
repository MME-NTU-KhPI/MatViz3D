#ifndef HDF5WRAPPER_H
#define HDF5WRAPPER_H

#include <vector>
#include <string>
#include <hdf5.h>
#include <QString>
#include <QVariantMap>

struct GeomMetadata {
    QString algorithm;
    QString solver;
    int seed = 0;
    int cubeSize = 0;
    int numPoints = 0;
    QString pointsMode;
    bool isPeriodic = false;
    double minkowskiP = 2.0;
    QString summary;
    QString parametersJson;
    QVariantMap parameters;
};

class HDF5Wrapper {
public:
    /// Opens (appending) or creates the file; with readOnly = true an existing
    /// file is opened read-only and a missing one is not created.
    explicit HDF5Wrapper(const std::string& fileName, bool readOnly = false);
    ~HDF5Wrapper();

    void write(const std::string& dataGroup, const std::string& dataSetName, const std::vector<float>& data);
    void write(const std::string& dataGroup, const std::string& dataSetName, const std::vector<std::vector<float>>& data);
    void write(const std::string& dataGroup, const std::string& dataSetName, float data);
    void write(const std::string& dataGroup, const std::string& dataSetName, double data);
    void write(const std::string& dataGroup, const std::string& dataSetName, int data);
    void write(const std::string& dataGroup, const std::string& dataSetName, const QString& data);
    void write(const std::string& dataGroup, const std::string& dataSetName, int32_t ***voxels , int size);

    std::vector<float> readVectorFloat(const std::string& dataGroup, const std::string& dataSetName);
    std::vector<std::vector<float>> readVectorVectorFloat(const std::string& dataGroup, const std::string& dataSetName);
    float readFloat(const std::string& dataGroup, const std::string& dataSetName);
    double readDouble(const std::string& dataGroup, const std::string& dataSetName);
    int readInt(const std::string& dataGroup, const std::string& dataSetName);
    QString readQString(const std::string& dataGroup, const std::string& dataSetName);
    std::vector<std::vector<std::vector<int32_t>>> readVoxels(const std::string& dataGroup, const std::string& dataSetName);

    // True if the dataset is present. Probing with this instead of letting
    // H5Dopen fail keeps HDF5's default error handler from dumping a ten-frame
    // error stack for outcomes that are entirely expected -- "last_set" does
    // not exist until the first write to a fresh file, and a stiffness-only
    // result group deliberately has no voxels.
    bool datasetExists(const std::string& dataGroup, const std::string& dataSetName);

    // String attribute on an existing dataset. Reading returns an empty string
    // when the dataset or the attribute is absent.
    void writeStringAttribute(const std::string& dataGroup, const std::string& dataSetName,
                              const std::string& attrName, const QString& value);
    QString readStringAttribute(const std::string& dataGroup, const std::string& dataSetName,
                                const std::string& attrName);

    // Numeric attribute on an existing dataset. Reading returns fallback when
    // the dataset or the attribute is absent.
    void writeDoubleAttribute(const std::string& dataGroup, const std::string& dataSetName,
                              const std::string& attrName, double value);
    double readDoubleAttribute(const std::string& dataGroup, const std::string& dataSetName,
                               const std::string& attrName, double fallback = 0.0);

    // Integer attribute on an existing dataset or group.
    void writeIntAttribute(const std::string& dataGroup, const std::string& objectName,
                           const std::string& attrName, int value);

    std::vector<std::string> listDataGroups(const std::string& path);
    std::vector<std::string> listDataGroups();

    void update(const std::string& dataGroup, const std::string& dataSetName, int newValue);

    // The writers above log a failure and go on; these say afterwards whether
    // anything went wrong, so a caller can turn it into an error (BUG-017).
    bool isOpen() const { return file >= 0; }
    /// Open, and no HDF5 call has failed since (writes, groups, attributes).
    bool ok() const { return file >= 0 && !m_failed; }
    /// Pushes everything written to disk; false when that fails or ok() is false.
    bool flush();

private:
    bool m_failed = false;
    herr_t track(herr_t status) { if (status < 0) m_failed = true; return status; }
    // Initialised: the constructor returns early on an empty filename, and both
    // the destructor's H5Fclose and datasetExists()'s guard read this.
    hid_t file = -1;
    hid_t createGroupIfNotExists(const std::string& groupName);
    bool checkError(hid_t id, const std::string& message);
    static std::string fullPath(const std::string& dataGroup, const std::string& dataSetName);
};

/// cubeSize: the edge of the cube written in the same group (<= 0: the Size field, for
/// metadata written without voxels). voxels: that cube; its grains are counted into
/// geometry/numGrains (null: not written).
void saveGeometryMetadataToHDF5(HDF5Wrapper& hdf5, const std::string& prefix, const QString& solver = QString(),
                                int cubeSize = 0, int32_t*** voxels = nullptr);
GeomMetadata readGeometryMetadataFromHDF5(HDF5Wrapper& hdf5, const std::string& prefix);
bool applyGeometryMetadataToParameters(const GeomMetadata& meta);

/// geometry/fem_connectivity: which contacts shared nodes in an ANSYS solve of a DLCA
/// structure ("face" | "shared"). An empty mode writes nothing, so the files of every
/// other algorithm keep their layout. Call after saveGeometryMetadataToHDF5().
void writeFemConnectivity(HDF5Wrapper& hdf5, const std::string& prefix, const QString& mode);
/// Empty when the file does not say (nodes shared by coordinate).
QString readFemConnectivity(HDF5Wrapper& hdf5, const std::string& prefix);

// S_matrix / C_matrix carry a "shear_basis" attribute. Current files are
// "engineering" (gamma = 2*eps, C44 = G); files written before it was added
// have no attribute and hold the TENSOR shear basis.
void writeShearBasisAttribute(HDF5Wrapper& hdf5, const std::string& prefix);

// Reads S_matrix / C_matrix from `prefix` into the engineering shear basis.
// A legacy file (no attribute) is taken as tensor basis and converted:
// S_eng = D*S, D = diag(1,1,1,2,2,2); C_eng = inv(S_eng). Returns false when
// either matrix is missing or malformed, or S_eng is singular.
bool readElasticMatricesEngineering(HDF5Wrapper& hdf5, const std::string& prefix,
                                    double S[6][6], double C[6][6]);

#endif // HDF5WRAPPER_H
