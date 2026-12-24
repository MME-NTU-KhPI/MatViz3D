#include "hdf5wrapper.h"
#include "grainclean.hpp"
#include "stressresult.h"
#include "parameters.h"
#include "latticefamily.h"
#include "algorithmfactory.h"
#include "openglwidgetqml.h"
#include <QFile>
#include <QDebug>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonValue>

HDF5Wrapper::HDF5Wrapper(const std::string& fileName, bool readOnly)
{
    // Silence HDF5's default error stack printing to stderr.
    // Missing datasets during probes are completely expected and handled by return codes.
    H5Eset_auto(H5E_DEFAULT, NULL, NULL);

    if (fileName.empty()) {
        qDebug() << "Error: HDF5 file name is empty!";
        return;
    }

    bool is_file_exist = QFile::exists(QString::fromStdString(fileName));

    if (readOnly) {
        // Viewers: never write, never create, so a file another process is
        // writing (a dataset run) or a read-only one can still be read.
        if (!is_file_exist) {
            qDebug() << "Error: HDF5 file does not exist:" << fileName.c_str();
            return;
        }
        file = H5Fopen(fileName.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
        if (file < 0) {
            qDebug() << "Error: Cannot open HDF5 file read-only:" << fileName.c_str();
        }
        return;
    }

    if (is_file_exist) {
        qDebug() << "HDF5 file already exists, opening for appending:" << fileName.c_str();
        file = H5Fopen(fileName.c_str(), H5F_ACC_RDWR, H5P_DEFAULT);
        if (file < 0) {
            qDebug() << "Error: Cannot open existing file:" << fileName.c_str();
        }
        return;
    }

    file = H5Fcreate(fileName.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    if (file < 0) {
        qDebug() << "Error: Failed to create new HDF5 file:" << fileName.c_str();
        return;
    }
}


bool HDF5Wrapper::flush()
{
    if (file < 0) return false;
    if (H5Fflush(file, H5F_SCOPE_GLOBAL) < 0) {
        qCritical() << "HDF5: flushing the file to disk failed";
        m_failed = true;
    }
    return !m_failed;
}

HDF5Wrapper::~HDF5Wrapper()
{
    // A failed open leaves a negative id, which "if (file)" treated as valid.
    if (file >= 0)
        H5Fclose(file);
}

void writeShearBasisAttribute(HDF5Wrapper& hdf5, const std::string& prefix)
{
    hdf5.writeStringAttribute(prefix, "S_matrix", "shear_basis", QStringLiteral("engineering"));
    hdf5.writeStringAttribute(prefix, "C_matrix", "shear_basis", QStringLiteral("engineering"));
}

bool readElasticMatricesEngineering(HDF5Wrapper& hdf5, const std::string& prefix,
                                    double S[6][6], double C[6][6])
{
    const auto mat_S = hdf5.readVectorVectorFloat(prefix, "S_matrix");
    const auto mat_C = hdf5.readVectorVectorFloat(prefix, "C_matrix");
    if (mat_S.size() != 6 || mat_C.size() != 6) return false;
    for (int i = 0; i < 6; ++i) {
        if (mat_S[i].size() != 6 || mat_C[i].size() != 6) return false;
        for (int j = 0; j < 6; ++j) { S[i][j] = mat_S[i][j]; C[i][j] = mat_C[i][j]; }
    }

    const QString basis = hdf5.readStringAttribute(prefix, "S_matrix", "shear_basis");
    if (basis == QLatin1String("engineering"))
        return true;

    qWarning().noquote() << QString("HDF5 %1: S_matrix has no shear_basis attribute; "
                                    "treating it as legacy TENSOR shear basis and converting "
                                    "to engineering (S_eng = D*S, C_eng = inv(S_eng))")
                                .arg(QString::fromStdString(prefix));
    for (int i = 3; i < 6; ++i)
        for (int j = 0; j < 6; ++j) S[i][j] *= 2.0;
    return invert6x6(S, C);
}

// See stressresult.h for what this writes and why it lives here.
QString saveStiffnessMatrixToHDF5(const QString& filename,
                                  const StiffnessMatrixResult& r,
                                  const QString& solver,
                                  unsigned int seed)
{
    if (!r.ok) {
        qWarning() << "saveStiffnessMatrixToHDF5: refusing to write a failed result";
        return {};
    }

    HDF5Wrapper hdf5(filename.toStdString());
    if (!hdf5.isOpen()) {
        qCritical() << "Cannot open or create" << filename;
        return {};
    }

    int last_set = hdf5.readInt("/", "last_set");
    if (last_set == -1) { last_set = 1; hdf5.write("/", "last_set", last_set); }
    else                { last_set += 1; hdf5.update("/", "last_set", last_set); }

    const QString     group  = "/" + QString::number(last_set);
    const std::string prefix = group.toStdString();

    // Persist geometry if voxels are available so the dataset has a valid geometry section
    if (const std::shared_ptr<const VoxelGrid> grid = Parameters::grid()) {
        const int size = grid->size();
        const int points = Parameters::instance()->getPoints();
        hdf5.write(prefix, "voxels", grid->rows(), size);
        hdf5.write(prefix, "cubeSize", size);
        hdf5.write(prefix, "numPoints", points);

        if (!r.local_cs.empty()) {
            hdf5.write(prefix, "local_cs", r.local_cs);
        } else if (OpenGLWidgetQML* ogl = OpenGLWidgetQML::getInstance()) {
            const auto& orientations = ogl->getGrainOrientations();
            if (!orientations.empty()) {
                std::vector<std::vector<float>> local_cs;
                local_cs.reserve(orientations.size());
                for (const auto& arr : orientations) {
                    local_cs.push_back({arr[0], arr[1], arr[2]});
                }
                hdf5.write(prefix, "local_cs", local_cs);
            }
        }
        saveGeometryMetadataToHDF5(hdf5, prefix, solver, grid->size(), grid->rows());
        writeFemConnectivity(hdf5, prefix, r.femConnectivity);
    }

    std::vector<std::vector<float>> mat_S(6, std::vector<float>(6));
    std::vector<std::vector<float>> mat_C(6, std::vector<float>(6));
    std::vector<std::vector<float>> mat_P(6, std::vector<float>(6));
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) {
            mat_S[i][j] = float(r.S[i][j]);
            mat_C[i][j] = float(r.C[i][j]);
            mat_P[i][j] = float(r.P[i][j]);
        }
    std::vector<float> moduli(r.moduli, r.moduli + 6);

    hdf5.write(prefix, "S_matrix",         mat_S);
    hdf5.write(prefix, "C_matrix",         mat_C);
    hdf5.write(prefix, "P_matrix",         mat_P);
    writeShearBasisAttribute(hdf5, prefix);
    hdf5.write(prefix, "Effective_Moduli", moduli);
    hdf5.write(prefix, "seed",             int(seed));
    hdf5.write(prefix, "solver",           solver);
    if (r.isFFT) {
        hdf5.write(prefix, "iterations_total", r.totalIterations);
        // The sensitivity index lives next to the geometry metadata when that
        // group exists: the dataset tools read every scalar of /geometry.
        const std::string sensGroup = hdf5.datasetExists(prefix, "geometry") ? prefix + "/geometry" : prefix;
        hdf5.write(sensGroup, "sensitivity_index", r.sensitivityIndex);
        hdf5.write(sensGroup, "sensitivity_index_loads",
                   std::vector<float>(r.sensitivityLoads, r.sensitivityLoads + 6));
        hdf5.write(sensGroup, "solid_strain_ratio", r.solidStrainRatio);
        hdf5.write(sensGroup, "solid_strain_ratio_loads",
                   std::vector<float>(r.solidStrainRatioLoads, r.solidStrainRatioLoads + 6));
        hdf5.write(sensGroup, "solid_energy_share", r.solidEnergyShare);
        hdf5.write(sensGroup, "solid_energy_share_loads",
                   std::vector<float>(r.solidEnergyShareLoads, r.solidEnergyShareLoads + 6));
        if (r.sensitivityTensor.size() == 1296) {
            // 36 x 36: row = i*6 + j (stiffness entry), column = a*6 + b (Mandel law entry)
            std::vector<std::vector<float>> T(36, std::vector<float>(36));
            for (int row = 0; row < 36; ++row)
                for (int col = 0; col < 36; ++col)
                    T[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)] =
                        r.sensitivityTensor[static_cast<std::size_t>(row * 36 + col)];
            hdf5.write(sensGroup, "sensitivity_tensor", T);
        }
    }

    if (!r.load_steps.empty()) {
        hdf5.write(prefix, "num_samples", int(r.load_steps.size()));
        for (size_t ls = 0; ls < r.load_steps.size(); ++ls) {
            const auto& step = r.load_steps[ls];
            const std::string ls_str = prefix + "/ls_" + std::to_string(ls + 1);
            if (!step.results.empty() && Parameters::instance()->getHdf5Fields()) {
                hdf5.write(ls_str, "results", step.results);   // per-voxel fields; off for dataset runs
            }
            if (!step.results_avg.empty()) {
                hdf5.write(ls_str, "results_avg", step.results_avg);
            }
            if (!step.results_max.empty()) {
                hdf5.write(ls_str, "results_max", step.results_max);
            }
            if (!step.results_min.empty()) {
                hdf5.write(ls_str, "results_min", step.results_min);
            }
            if (!step.eps_as_loading.empty()) {
                hdf5.write(ls_str, "eps_as_loading", step.eps_as_loading);
            }
        }
    }

    if (!hdf5.flush()) {
        qCritical() << "Writing" << filename << "group" << group << "failed";
        return {};
    }
    qDebug() << "Stiffness matrix ->" << filename << group;
    return group;
}

QString saveSingleShotResultToHDF5(const QString& filename,
                                   const struct SingleShotResult& r,
                                   const QString& solver,
                                   unsigned int seed,
                                   const double* eps)
{
    if (!r.ok) {
        qWarning() << "saveSingleShotResultToHDF5: refusing to write a failed result";
        return {};
    }

    HDF5Wrapper hdf5(filename.toStdString());
    if (!hdf5.isOpen()) {
        qCritical() << "Cannot open or create" << filename;
        return {};
    }

    int last_set = hdf5.readInt("/", "last_set");
    if (last_set == -1) { last_set = 1; hdf5.write("/", "last_set", last_set); }
    else                { last_set += 1; hdf5.update("/", "last_set", last_set); }

    const QString     group  = "/" + QString::number(last_set);
    const std::string prefix = group.toStdString();

    const std::shared_ptr<const VoxelGrid> grid = Parameters::grid();
    const int numCubes = grid ? grid->size() : 0;
    const int numPoints = Parameters::instance()->getPoints();

    if (grid) {
        hdf5.write(prefix, "voxels",    grid->rows(), numCubes);
        hdf5.write(prefix, "cubeSize",  numCubes);
        hdf5.write(prefix, "numPoints", numPoints);
        hdf5.write(prefix, "seed",      int(seed));
        hdf5.write(prefix, "solver",    solver);

        if (r.ansysField && !r.ansysField->local_cs.empty()) {
            hdf5.write(prefix, "local_cs", r.ansysField->local_cs);
        } else if (OpenGLWidgetQML* ogl = OpenGLWidgetQML::getInstance()) {
            const auto& orientations = ogl->getGrainOrientations();
            if (!orientations.empty()) {
                std::vector<std::vector<float>> local_cs;
                local_cs.reserve(orientations.size());
                for (const auto& arr : orientations) {
                    local_cs.push_back({arr[0], arr[1], arr[2]});
                }
                hdf5.write(prefix, "local_cs", local_cs);
            }
        }
        saveGeometryMetadataToHDF5(hdf5, prefix, solver, grid->size(), grid->rows());
        writeFemConnectivity(hdf5, prefix, r.femConnectivity);
    }

    const int total_columns = EpsEQV + 1; // 22
    std::vector<std::vector<float>> results;
    std::vector<float> avg;
    std::vector<float> mx;
    std::vector<float> mn;

    if (r.fftField) {
        const int N = r.fftField->numCubes;
        const size_t totalVoxels = static_cast<size_t>(N) * N * N;
        results.assign(totalVoxels, std::vector<float>(total_columns, 0.0f));
        avg.assign(total_columns, 0.0f);
        mx.assign(total_columns, -3.0e38f);
        mn.assign(total_columns,  3.0e38f);

        for (size_t idx = 0; idx < totalVoxels; ++idx) {
            const int iz = int(idx / (N * N)), iy = int((idx / N) % N), ix = int(idx % N);
            auto& row = results[idx];
            row[ID] = float(idx + 1);
            row[X]  = float(ix); row[Y] = float(iy); row[Z] = float(iz);

            row[SX]  = r.fftField->perVoxel[SX][idx];
            row[SY]  = r.fftField->perVoxel[SY][idx];
            row[SZ]  = r.fftField->perVoxel[SZ][idx];
            row[SXY] = r.fftField->perVoxel[SXY][idx];
            row[SYZ] = r.fftField->perVoxel[SYZ][idx];
            row[SXZ] = r.fftField->perVoxel[SXZ][idx];

            row[EpsX]  = r.fftField->perVoxel[EpsX][idx];
            row[EpsY]  = r.fftField->perVoxel[EpsY][idx];
            row[EpsZ]  = r.fftField->perVoxel[EpsZ][idx];
            row[EpsXY] = r.fftField->perVoxel[EpsXY][idx];
            row[EpsYZ] = r.fftField->perVoxel[EpsYZ][idx];
            row[EpsXZ] = r.fftField->perVoxel[EpsXZ][idx];

            row[SEQV]   = r.fftField->perVoxel[SEQV][idx];
            row[EpsEQV] = r.fftField->perVoxel[EpsEQV][idx];

            // displacement integrated from the strain field (FFTSolverSession::last_displacement), when the
            // field has it; voxel edges
            if (r.fftField->componentValid[UX]) {
                row[UX]   = r.fftField->perVoxel[UX][idx];
                row[UY]   = r.fftField->perVoxel[UY][idx];
                row[UZ]   = r.fftField->perVoxel[UZ][idx];
                row[USUM] = r.fftField->perVoxel[USUM][idx];
            }

            for (int c = 0; c < total_columns; ++c) {
                avg[c] += row[c];
                mx[c]  = std::max(mx[c], row[c]);
                mn[c]  = std::min(mn[c], row[c]);
            }
        }
        if (totalVoxels > 0) {
            for (int c = 0; c < total_columns; ++c) avg[c] /= float(totalVoxels);
        }
    } else if (r.ansysField) {
        results = r.ansysField->loadstep_results;
        avg     = r.ansysField->loadstep_results_avg;
        mx      = r.ansysField->loadstep_results_max;
        mn      = r.ansysField->loadstep_results_min;
    } else {
        avg.assign(total_columns, 0.0f);
        avg[SX]  = float(r.macro_stress[0]);
        avg[SY]  = float(r.macro_stress[1]);
        avg[SZ]  = float(r.macro_stress[2]);
        avg[SXY] = float(r.macro_stress[3]);
        avg[SYZ] = float(r.macro_stress[4]);
        avg[SXZ] = float(r.macro_stress[5]);
        avg[SEQV] = float(r.von_mises);
        results.push_back(avg);
        mx = avg;
        mn = avg;
    }

    std::vector<float> eps_load(6, 0.0f);
    if (eps) {
        for (int i = 0; i < 6; ++i) eps_load[i] = float(eps[i]);
    } else if (r.fftField) {
        for (int i = 0; i < 6; ++i) eps_load[i] = float(r.fftField->macroStrain[i]);
    }

    hdf5.write(prefix, "num_samples", 1);
    const std::string ls_str = prefix + "/ls_1";
    hdf5.write(ls_str, "results",        results);
    hdf5.write(ls_str, "results_avg",    avg);
    hdf5.write(ls_str, "results_max",    mx);
    hdf5.write(ls_str, "results_min",    mn);
    hdf5.write(ls_str, "eps_as_loading", eps_load);

    if (!hdf5.flush()) {
        qCritical() << "Writing" << filename << "group" << group << "failed";
        return {};
    }
    qDebug() << "Single shot result ->" << filename << group;
    return group;
}

// "/" + "last_set" would otherwise give "//last_set".
std::string HDF5Wrapper::fullPath(const std::string& dataGroup, const std::string& dataSetName)
{
    if (dataGroup.empty() || dataGroup == "/")
        return "/" + dataSetName;
    if (dataGroup.back() == '/')
        return dataGroup + dataSetName;
    return dataGroup + "/" + dataSetName;
}

bool HDF5Wrapper::datasetExists(const std::string& dataGroup, const std::string& dataSetName)
{
    if (file < 0) return false;
    // Suppress HDF5's default error stack printer to stderr so intermediate
    // component traversal failures return <= 0 silently without terminal spam.
    H5Eset_auto(H5E_DEFAULT, NULL, NULL);
    return H5Lexists(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT) > 0;
}

void HDF5Wrapper::writeStringAttribute(const std::string& dataGroup, const std::string& dataSetName,
                                       const std::string& attrName, const QString& value)
{
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str()
                   << "-- cannot write attribute" << attrName.c_str();
        return;
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (checkError(dataset, "writeStringAttribute: Failed to open dataset"))
        return;

    if (H5Aexists(dataset, attrName.c_str()) > 0)
        H5Adelete(dataset, attrName.c_str());

    const QByteArray bytes = value.toUtf8();
    hid_t type = H5Tcopy(H5T_C_S1);
    H5Tset_size(type, std::max<size_t>(1, static_cast<size_t>(bytes.size())));
    H5Tset_strpad(type, H5T_STR_NULLPAD);
    hid_t space = H5Screate(H5S_SCALAR);
    hid_t attr = H5Acreate2(dataset, attrName.c_str(), type, space, H5P_DEFAULT, H5P_DEFAULT);
    if (!checkError(attr, "writeStringAttribute: Failed to create attribute " + attrName)) {
        track(H5Awrite(attr, type, bytes.constData()));
        H5Aclose(attr);
    }
    H5Sclose(space);
    H5Tclose(type);
    H5Dclose(dataset);
}

QString HDF5Wrapper::readStringAttribute(const std::string& dataGroup, const std::string& dataSetName,
                                         const std::string& attrName)
{
    if (!datasetExists(dataGroup, dataSetName))
        return {};
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (dataset < 0)
        return {};

    QString out;
    if (H5Aexists(dataset, attrName.c_str()) > 0) {
        hid_t attr = H5Aopen(dataset, attrName.c_str(), H5P_DEFAULT);
        hid_t type = H5Aget_type(attr);
        if (H5Tget_class(type) == H5T_STRING && !H5Tis_variable_str(type)) {
            QByteArray buf(static_cast<int>(H5Tget_size(type)), 0);
            H5Aread(attr, type, buf.data());
            out = QString::fromUtf8(buf.constData(), static_cast<int>(qstrnlen(buf.constData(), buf.size())));
        }
        H5Tclose(type);
        H5Aclose(attr);
    }
    H5Dclose(dataset);
    return out;
}

void HDF5Wrapper::writeDoubleAttribute(const std::string& dataGroup, const std::string& dataSetName,
                                       const std::string& attrName, double value)
{
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str()
                   << "-- cannot write attribute" << attrName.c_str();
        return;
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (checkError(dataset, "writeDoubleAttribute: Failed to open dataset"))
        return;

    if (H5Aexists(dataset, attrName.c_str()) > 0)
        H5Adelete(dataset, attrName.c_str());

    hid_t space = H5Screate(H5S_SCALAR);
    hid_t attr = H5Acreate2(dataset, attrName.c_str(), H5T_NATIVE_DOUBLE, space, H5P_DEFAULT, H5P_DEFAULT);
    if (!checkError(attr, "writeDoubleAttribute: Failed to create attribute " + attrName)) {
        track(H5Awrite(attr, H5T_NATIVE_DOUBLE, &value));
        H5Aclose(attr);
    }
    H5Sclose(space);
    H5Dclose(dataset);
}

double HDF5Wrapper::readDoubleAttribute(const std::string& dataGroup, const std::string& dataSetName,
                                        const std::string& attrName, double fallback)
{
    if (!datasetExists(dataGroup, dataSetName))
        return fallback;
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (dataset < 0)
        return fallback;

    double out = fallback;
    if (H5Aexists(dataset, attrName.c_str()) > 0) {
        hid_t attr = H5Aopen(dataset, attrName.c_str(), H5P_DEFAULT);
        double value = 0.0;
        if (H5Aread(attr, H5T_NATIVE_DOUBLE, &value) >= 0)
            out = value;
        H5Aclose(attr);
    }
    H5Dclose(dataset);
    return out;
}

void HDF5Wrapper::writeIntAttribute(const std::string& dataGroup, const std::string& objectName,
                                    const std::string& attrName, int value)
{
    if (!datasetExists(dataGroup, objectName)) {
        qWarning() << "HDF5: no object" << fullPath(dataGroup, objectName).c_str()
                   << "-- cannot write attribute" << attrName.c_str();
        return;
    }
    hid_t object = H5Oopen(file, fullPath(dataGroup, objectName).c_str(), H5P_DEFAULT);
    if (checkError(object, "writeIntAttribute: Failed to open object"))
        return;

    if (H5Aexists(object, attrName.c_str()) > 0)
        H5Adelete(object, attrName.c_str());

    hid_t space = H5Screate(H5S_SCALAR);
    hid_t attr = H5Acreate2(object, attrName.c_str(), H5T_NATIVE_INT, space, H5P_DEFAULT, H5P_DEFAULT);
    if (!checkError(attr, "writeIntAttribute: Failed to create attribute " + attrName)) {
        track(H5Awrite(attr, H5T_NATIVE_INT, &value));
        H5Aclose(attr);
    }
    H5Sclose(space);
    H5Oclose(object);
}

bool HDF5Wrapper::checkError(hid_t id, const std::string& message)
{
    if (id == H5I_INVALID_HID) {
        qCritical() << message.c_str();
        m_failed = true;
        return true;
    }
    return false;
}

hid_t HDF5Wrapper::createGroupIfNotExists(const std::string& groupName)
{
    if (file < 0) return H5I_INVALID_HID;
    if (groupName.empty() || groupName == "/") {
        return H5Gopen2(file, "/", H5P_DEFAULT);
    }

    H5Eset_auto(H5E_DEFAULT, NULL, NULL);

    hid_t group_id = H5Gopen2(file, groupName.c_str(), H5P_DEFAULT);
    if (group_id < 0)
    {
        hid_t lcpl = H5Pcreate(H5P_LINK_CREATE);
        H5Pset_create_intermediate_group(lcpl, 1);
        group_id = H5Gcreate2(file, groupName.c_str(), lcpl, H5P_DEFAULT, H5P_DEFAULT);
        H5Pclose(lcpl);
        if (group_id < 0)
        {
            qCritical() << "Failed to create group: " << QString::fromStdString(groupName);
        }
    }

    return group_id;
}


void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, const std::vector<float>& data) {
    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write vector<float>: Failed to create group"))
        return;

    hsize_t dims[1] = { data.size() };
    hid_t dataspace = H5Screate_simple(1, dims, nullptr);
    if (checkError(dataspace, "write vector<float>: Failed to create dataspace"))
    {
        H5Gclose(group_id);
        return;
    }

    hid_t dataset = H5Dcreate(file, (dataGroup + "/" + dataSetName).c_str(), H5T_NATIVE_FLOAT, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (checkError(dataset, "write vector<float>: Failed to create dataset " + dataGroup + "/" + dataSetName))
    {
        H5Sclose(dataspace);
        H5Gclose(group_id);
        return;
    }
    track(H5Dwrite(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, data.data()));

    H5Dclose(dataset);
    H5Sclose(dataspace);
    H5Gclose(group_id);

}

void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, const std::vector<std::vector<float>>& data) {
    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write vector<vector<float>: Failed to create group"))
        return;
    hsize_t dims[2] = { data.size(), data[0].size() };
    hid_t dataspace = H5Screate_simple(2, dims, nullptr);

    if (checkError(dataspace, "write vector<vector<float>>: Failed to create dataspace"))
    {
        H5Gclose(group_id);
        return;
    }
    hid_t dataset = H5Dcreate(file, (dataGroup + "/" + dataSetName).c_str(), H5T_NATIVE_FLOAT, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (checkError(dataset, "write vector<vector<float>>: Failed to create dataset " + dataGroup + "/" + dataSetName))
    {
        H5Dclose(dataset);
        H5Gclose(group_id);
        return;
    }
    std::vector<float> flatData;
    for (const auto& row : data) {
        flatData.insert(flatData.end(), row.begin(), row.end());
    }

    track(H5Dwrite(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, flatData.data()));

    H5Dclose(dataset);
    H5Sclose(dataspace);
    H5Gclose(group_id);
}

void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, int data)
{
    if (file < 0) {
        qCritical() << "HDF5 file is not opened correctly.";
        return;
    }

    qDebug() << "HDF5 file opened for writing: " << file;

    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write int: Failed to create group")) {
        qCritical() << "Error creating group: " << QString::fromStdString(dataGroup);
        return;
    }

    // Create or open dataset
    hid_t dataset = -1;
    if (H5Lexists(group_id, dataSetName.c_str(), H5P_DEFAULT)) {
        // Dataset exists, open it
        dataset = H5Dopen(group_id, dataSetName.c_str(), H5P_DEFAULT);
        if (checkError(dataset, "write int: Failed to open existing dataset")) {
            H5Gclose(group_id);
            return;
        }
    } else {
        // Dataset doesn't exist, create a new one
        qDebug() << "Creating scalar dataspace...";
        hid_t dataspace = H5Screate(H5S_SCALAR);
        if (checkError(dataspace, "write int: Failed to create dataspace")) {
            H5Gclose(group_id);
            return;
        }

        qDebug() << "Creating dataset: " << QString::fromStdString(dataGroup + "/" + dataSetName);
        dataset = H5Dcreate(group_id, dataSetName.c_str(), H5T_NATIVE_INT, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
        if (checkError(dataset, "write int: Failed to create dataset " + dataGroup + "/" + dataSetName)) {
            H5Sclose(dataspace);
            H5Gclose(group_id);
            return;
        }

        H5Sclose(dataspace);
    }

    qDebug() << "Writing integer value to dataset...";
    herr_t status = track(H5Dwrite(dataset, H5T_NATIVE_INT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data));
    if (status < 0) {
        qCritical() << "Error writing to dataset.";
    } else {
        qDebug() << "Integer value successfully written: " << data;
    }

    // Close resources
    H5Dclose(dataset);
    H5Gclose(group_id);

    qDebug() << "HDF5 file closed, writing process completed.";
}


void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, float data)
{
    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write float: Failed to create group"))
        return;

    if (H5Lexists(group_id, dataSetName.c_str(), H5P_DEFAULT)) {
        H5Ldelete(group_id, dataSetName.c_str(), H5P_DEFAULT);
    }

    hid_t dataspace = H5Screate(H5S_SCALAR);
    if (checkError(dataspace, "write float: Failed to create dataspace"))
    {
        H5Gclose(group_id);
        return;
    }
    hid_t dataset = H5Dcreate(group_id, dataSetName.c_str(), H5T_NATIVE_FLOAT, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (checkError(dataset, "write float: Failed to create dataset " + dataGroup + "/" + dataSetName))
    {
        H5Sclose(dataspace);
        H5Gclose(group_id);
        return;
    }
    track(H5Dwrite(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data));
    H5Dclose(dataset);
    H5Sclose(dataspace);
    H5Gclose(group_id);
}

void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, double data)
{
    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write double: Failed to create group"))
        return;

    if (H5Lexists(group_id, dataSetName.c_str(), H5P_DEFAULT)) {
        H5Ldelete(group_id, dataSetName.c_str(), H5P_DEFAULT);
    }

    hid_t dataspace = H5Screate(H5S_SCALAR);
    if (checkError(dataspace, "write double: Failed to create dataspace"))
    {
        H5Gclose(group_id);
        return;
    }
    hid_t dataset = H5Dcreate(group_id, dataSetName.c_str(), H5T_NATIVE_DOUBLE, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (checkError(dataset, "write double: Failed to create dataset " + dataGroup + "/" + dataSetName))
    {
        H5Sclose(dataspace);
        H5Gclose(group_id);
        return;
    }
    track(H5Dwrite(dataset, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data));
    H5Dclose(dataset);
    H5Sclose(dataspace);
    H5Gclose(group_id);
}

void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, const QString& data)
{
    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write QString: Failed to create group"))
        return;

    if (H5Lexists(group_id, dataSetName.c_str(), H5P_DEFAULT)) {
        H5Ldelete(group_id, dataSetName.c_str(), H5P_DEFAULT);
    }

    QByteArray byteArray = data.toUtf8();
    hsize_t dims[1] = { static_cast<hsize_t>(byteArray.size()) };
    hid_t dataspace = H5Screate_simple(1, dims, nullptr);
    if (checkError(dataspace, "write QString: Failed to create dataspace"))
    {
        H5Gclose(group_id);
        return;
    }
    hid_t dataset = H5Dcreate(group_id, dataSetName.c_str(), H5T_NATIVE_CHAR, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (checkError(dataset, "write QString: Failed to create dataset " + dataGroup + "/" + dataSetName))
    {
        H5Sclose(dataspace);
        H5Gclose(group_id);
        return;
    }
    track(H5Dwrite(dataset, H5T_NATIVE_CHAR, H5S_ALL, H5S_ALL, H5P_DEFAULT, byteArray.data()));

    H5Dclose(dataset);
    H5Sclose(dataspace);
    H5Gclose(group_id);
}

void HDF5Wrapper::write(const std::string& dataGroup, const std::string& dataSetName, int32_t ***voxels, int size)
{
    if (file < 0) {
        qCritical() << "HDF5 file is not opened correctly.";
        return;
    }
    if (!voxels || size <= 0) {
        qWarning() << "write voxels: null voxels or invalid size" << size;
        return;
    }

    qDebug() << "HDF5 file opened for writing: " << file;

    hid_t group_id = createGroupIfNotExists(dataGroup);
    if (checkError(group_id, "write int32_t ***voxels: Failed to create group")) {
        qCritical() << "Error creating group: " << QString::fromStdString(dataGroup);
        return;
    }

    hsize_t dims[3];  // assuming a 3D array
    dims[0] = size;
    dims[1] = size;
    dims[2] = size;

    // Create dataspace
    hid_t dataspace = H5Screate_simple(3, dims, NULL);
    if (checkError(dataspace, "write int32_t ***voxels: Failed to create dataspace")) {
        H5Gclose(group_id);
        return;
    }

    // Check if dataset exists, if so, open it
    hid_t dataset_id = -1;
    if (H5Lexists(group_id, dataSetName.c_str(), H5P_DEFAULT)) {
        // Dataset exists, open it
        dataset_id = H5Dopen(group_id, dataSetName.c_str(), H5P_DEFAULT);
        if (checkError(dataset_id, "write int32_t ***voxels: Failed to open existing dataset")) {
            H5Sclose(dataspace);
            H5Gclose(group_id);
            return;
        }
    } else {
        // Dataset doesn't exist, create a new one
        qDebug() << "Creating dataset: " << QString::fromStdString(dataGroup + "/" + dataSetName);
        dataset_id = H5Dcreate(group_id, dataSetName.c_str(), H5T_STD_I32LE, dataspace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
        if (checkError(dataset_id, "write int32_t ***voxels: Failed to create dataset " + dataGroup + "/" + dataSetName)) {
            H5Sclose(dataspace);
            H5Gclose(group_id);
            return;
        }
    }

    // Create buffer to store data in continuous memory
    std::vector<int32_t> buffer(size * size * size);
    for (int i = 0; i < size; i++)
        for (int j = 0; j < size; j++)
            for (int k = 0; k < size; k++)
                buffer[i * size * size + j * size + k] = voxels[i][j][k];

    qDebug() << "Writing data to dataset...";
    herr_t status = track(H5Dwrite(dataset_id, H5T_STD_I32LE, H5S_ALL, H5S_ALL, H5P_DEFAULT, buffer.data()));
    if (status < 0) {
        qCritical() << "Error writing to dataset.";
    } else {
        qDebug() << "Data successfully written to dataset: " << QString::fromStdString(dataGroup + "/" + dataSetName);
    }

    // Close resources
    H5Dclose(dataset_id);
    H5Sclose(dataspace);
    H5Gclose(group_id);

    qDebug() << "HDF5 file closed, writing process completed.";
}


std::vector<float> HDF5Wrapper::readVectorFloat(const std::string& dataGroup, const std::string& dataSetName) {
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str() << "-- returning empty";
        return {};
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    hid_t dataspace = H5Dget_space(dataset);

    hsize_t dims[1];
    H5Sget_simple_extent_dims(dataspace, dims, nullptr);

    std::vector<float> data(dims[0]);
    H5Dread(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, data.data());

    H5Sclose(dataspace);
    H5Dclose(dataset);

    return data;
}

std::vector<std::vector<float>> HDF5Wrapper::readVectorVectorFloat(const std::string& dataGroup, const std::string& dataSetName) {
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str() << "-- returning empty";
        return {};
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    hid_t dataspace = H5Dget_space(dataset);

    hsize_t dims[2];
    H5Sget_simple_extent_dims(dataspace, dims, nullptr);

    std::vector<float> flatData(dims[0] * dims[1]);
    H5Dread(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, flatData.data());

    std::vector<std::vector<float>> data(dims[0], std::vector<float>(dims[1]));
    for (hsize_t i = 0; i < dims[0]; ++i) {
        for (hsize_t j = 0; j < dims[1]; ++j) {
            data[i][j] = flatData[i * dims[1] + j];
        }
    }

    H5Sclose(dataspace);
    H5Dclose(dataset);

    return data;
}

float HDF5Wrapper::readFloat(const std::string& dataGroup, const std::string& dataSetName)
{
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str() << "-- returning 0";
        return 0.0f;
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    float data = 0.0f;
    H5Dread(dataset, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data);
    H5Dclose(dataset);
    return data;
}

double HDF5Wrapper::readDouble(const std::string& dataGroup, const std::string& dataSetName)
{
    if (!datasetExists(dataGroup, dataSetName)) {
        return 0.0;
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    double data = 0.0;
    H5Dread(dataset, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data);
    H5Dclose(dataset);
    return data;
}

int HDF5Wrapper::readInt(const std::string& dataGroup, const std::string& dataSetName)
{
    // -1 means "not there". Callers rely on it (the last_set counter starts at
    // 1 when absent), so an absent dataset is a normal answer, not an error:
    // probe the link rather than letting H5Dopen fail and print a stack.
    if (!datasetExists(dataGroup, dataSetName))
        return -1;

    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (dataset < 0) {
        qCritical() << "Can not open dataset " << fullPath(dataGroup, dataSetName).c_str();
        return -1;
    }
    int data = -1;
    H5Dread(dataset, H5T_NATIVE_INT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &data);
    H5Dclose(dataset);
    return data;
}

QString HDF5Wrapper::readQString(const std::string& dataGroup, const std::string& dataSetName)
{
    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str() << "-- returning empty";
        return {};
    }
    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    hid_t dataspace = H5Dget_space(dataset);

    hsize_t dims[1];
    H5Sget_simple_extent_dims(dataspace, dims, nullptr);

    QByteArray byteArray(dims[0], 0);
    H5Dread(dataset, H5T_NATIVE_CHAR, H5S_ALL, H5S_ALL, H5P_DEFAULT, byteArray.data());

    H5Sclose(dataspace);
    H5Dclose(dataset);

    return QString::fromUtf8(byteArray);
}

std::vector<std::vector<std::vector<int32_t>>> HDF5Wrapper::readVoxels(const std::string& dataGroup, const std::string& dataSetName) {
    if (file < 0) {
        qCritical() << "HDF5 file is not opened correctly.";
        return {};
    }

    if (!datasetExists(dataGroup, dataSetName)) {
        qWarning() << "HDF5: no dataset" << fullPath(dataGroup, dataSetName).c_str()
                   << "-- this group holds no geometry";
        return {};
    }

    hid_t dataset = H5Dopen(file, fullPath(dataGroup, dataSetName).c_str(), H5P_DEFAULT);
    if (checkError(dataset, "readVoxels: Failed to open dataset")) {
        return {};
    }

    hid_t dataspace = H5Dget_space(dataset);
    if (checkError(dataspace, "readVoxels: Failed to get dataspace")) {
        H5Dclose(dataset);
        return {};
    }

    hsize_t dims[3];
    int ndims = H5Sget_simple_extent_dims(dataspace, dims, nullptr);
    if (ndims != 3) {
        qCritical() << "readVoxels: Dataset is not 3D.";
        H5Sclose(dataspace);
        H5Dclose(dataset);
        return {};
    }

    std::vector<int32_t> flatData(dims[0] * dims[1] * dims[2]);
    H5Dread(dataset, H5T_STD_I32LE, H5S_ALL, H5S_ALL, H5P_DEFAULT, flatData.data());

    std::vector<std::vector<std::vector<int32_t>>> voxels(dims[0],
        std::vector<std::vector<int32_t>>(dims[1], std::vector<int32_t>(dims[2])));

    for (hsize_t i = 0; i < dims[0]; ++i) {
        for (hsize_t j = 0; j < dims[1]; ++j) {
            for (hsize_t k = 0; k < dims[2]; ++k) {
                voxels[i][j][k] = flatData[i * dims[1] * dims[2] + j * dims[2] + k];
            }
        }
    }

    H5Sclose(dataspace);
    H5Dclose(dataset);

    return voxels;
}

herr_t groupIterationCallback(hid_t loc_id, const char* name, const H5L_info_t* info, void* opdata)
{
    Q_UNUSED(loc_id);
    Q_UNUSED(info);
    std::vector<std::string>* groups = static_cast<std::vector<std::string>*>(opdata);
    groups->emplace_back(name);
    return 0;
}

// Updated listDataGroups to allow listing groups at a specific path
std::vector<std::string> HDF5Wrapper::listDataGroups(const std::string& path)
{
    std::vector<std::string> groups;

    hid_t group_id = H5Gopen(file, path.c_str(), H5P_DEFAULT);
    if (group_id < 0) {
        qCritical() << "Failed to open group:" << QString::fromStdString(path);
        return groups;
    }

    H5Literate(group_id, H5_INDEX_NAME, H5_ITER_NATIVE, nullptr, groupIterationCallback, &groups);

    H5Gclose(group_id);
    return groups;
}

// Overloaded version of listDataGroups for root-level groups
std::vector<std::string> HDF5Wrapper::listDataGroups()
{
    return listDataGroups("/");
}

void HDF5Wrapper::update(const std::string& dataGroup, const std::string& dataSetName, int newValue)
{
    hid_t dataset = H5Dopen(file, (dataGroup + "/" + dataSetName).c_str(), H5P_DEFAULT);
    track(H5Dwrite(dataset, H5T_NATIVE_INT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &newValue));
    H5Dclose(dataset);
}

void saveGeometryMetadataToHDF5(HDF5Wrapper& hdf5, const std::string& prefix, const QString& solver, int cubeSizeIn,
                                int32_t*** voxels)
{
    Parameters* p = Parameters::instance();
    if (!p) return;

    // The algorithm that made the voxels, not the one the panel shows now: the file is read
    // back after a solve in the GUI, and its name decides how ANSYS nodes are shared. The
    // panel's name stays for an unknown structure and for a Neural cell, which no reader
    // of the name knows (the cell's material and "Load into generator" depend on it).
    QString algo = p->getAlgorithm();
    if (const std::shared_ptr<const VoxelGrid> grid = Parameters::grid();
        grid && (!voxels || voxels == grid->rows()) && !grid->algorithm().empty()
        && grid->algorithm() != VoxelGrid::kNeural)
        algo = QString::fromStdString(grid->algorithm());
    if (algo.isEmpty()) algo = QStringLiteral("Voronoi");
    // The edge of the cube written next to this metadata, not the Size field.
    const int cubeSize = cubeSizeIn > 0 ? cubeSizeIn : p->getSize();

    // Top-level dataset identification
    hdf5.write(prefix, "algorithm", algo);
    hdf5.write(prefix, "seed",      int(p->getSeed()));
    hdf5.write(prefix, "cubeSize",  cubeSize);
    hdf5.write(prefix, "numPoints", p->getPoints());
    if (!solver.isEmpty()) {
        hdf5.write(prefix, "solver", solver);
    }

    // Structured /geometry subgroup
    const std::string geomGroup = prefix + "/geometry";
    hdf5.write(geomGroup, "algorithm",    algo);
    hdf5.write(geomGroup, "seed",         int(p->getSeed()));
    hdf5.write(geomGroup, "cubeSize",     cubeSize);
    hdf5.write(geomGroup, "numPoints",    p->getPoints());
    // Ids present in the cube. numPoints stays the number of seeds: readers size their colour and
    // orientation tables by it, and a cleaned or overgrown structure keeps the ids of its seeds.
    const int numGrains = voxels && cubeSizeIn > 0 ? static_cast<int>(grainclean::countGrains(voxels, cubeSizeIn)) : 0;
    if (numGrains > 0) hdf5.write(geomGroup, "numGrains", numGrains);
    hdf5.write(geomGroup, "points_mode",  p->getPointsMode());
    hdf5.write(geomGroup, "is_periodic",  p->getIsPeriodic() ? 1 : 0);
    hdf5.write(geomGroup, "minkowski_p",  float(p->getMinkowskiP()));
    hdf5.write(geomGroup, "seed_method",
               QString(p->getSeedMethod() == Parameters::Sobol ? "sobol" : "random"));
    hdf5.write(geomGroup, "seed_sigma",   float(p->getSeedSigma()));

    if (!solver.isEmpty()) {
        hdf5.write(geomGroup, "solver", solver);
    }

    QJsonObject rootObj;
    rootObj["algorithm"]    = algo;
    rootObj["seed"]         = static_cast<qint64>(p->getSeed());
    rootObj["cubeSize"]     = cubeSize;
    rootObj["numPoints"]    = p->getPoints();
    if (numGrains > 0) rootObj["numGrains"] = numGrains;
    rootObj["points_mode"]  = p->getPointsMode();
    rootObj["is_periodic"]  = p->getIsPeriodic();
    rootObj["minkowski_p"]  = p->getMinkowskiP();
    if (!solver.isEmpty()) rootObj["solver"] = solver;

    QJsonObject paramsObj;
    QString summaryStr = QString("%1 (Size: %2³, Points: %3, Seed: %4")
        .arg(algo).arg(cubeSize).arg(p->getPoints()).arg(p->getSeed());

    std::vector<ParamField> schema = AlgorithmFactory::instance().schemaFor(algo);
    for (const auto& f : schema) {
        if (f.key.isEmpty() || f.type == ParamField::Action) continue;
        QVariant val = p->property(f.key.toUtf8().constData());
        if (!val.isValid()) continue;

        if (f.type == ParamField::Int || f.type == ParamField::Bool) {
            int v = val.toInt();
            hdf5.write(geomGroup, f.key.toStdString(), v);
            paramsObj[f.key] = v;
            summaryStr += QString(", %1: %2").arg(f.label).arg(v);
        } else if (f.type == ParamField::Double) {
            double v = val.toDouble();
            hdf5.write(geomGroup, f.key.toStdString(), float(v));
            paramsObj[f.key] = v;
            summaryStr += QString(", %1: %2").arg(f.label).arg(QString::number(v, 'g', 4));
        } else if (f.type == ParamField::Enum || f.type == ParamField::PointsMode) {
            QString v = val.toString();
            hdf5.write(geomGroup, f.key.toStdString(), v);
            paramsObj[f.key] = v;
            summaryStr += QString(", %1: %2").arg(f.label, v);
        }
    }

    if (!p->getDbMaterial().isEmpty()) {
        hdf5.write(geomGroup, "db_material", p->getDbMaterial());
        paramsObj["db_material"] = p->getDbMaterial();
    }
    if (!p->getTexturePreset().isEmpty()) {
        hdf5.write(geomGroup, "texture_preset", p->getTexturePreset());
        paramsObj["texture_preset"] = p->getTexturePreset();
    }
    hdf5.write(geomGroup, "texture_scatter", float(p->getTextureScatter()));
    paramsObj["texture_scatter"] = p->getTextureScatter();

    // Lattice: what the density solve actually reached, next to the target
    // the schema loop wrote above, so a dataset can be filtered on both.
    if (algo.compare("Lattice", Qt::CaseInsensitive) == 0) {
        hdf5.write(geomGroup, "lattice_family_key", Parameters::latticeFamilyKeyStored());
        // The material the cell was solved with, as numbers: from the override
        // or from the database row's cubic constants.
        {
            double E = Parameters::instance()->getMatEGpa(), nu = Parameters::instance()->getMatNu(), an = Parameters::instance()->getMatAniso();
            QString src = QStringLiteral("override");
            if (!Parameters::materialOverrideActive()) {
                double c11, c12, c44;
                Parameters::cubicConstantsPa(c11, c12, c44);
                // Isotropic read-back of a cubic row: E = c44(3c12+2c44)/(c12+c44), nu = c12/(2(c12+c44)).
                E  = (c12 + c44) > 0.0 ? c44 * (3.0 * c12 + 2.0 * c44) / (c12 + c44) / 1e9 : 0.0;
                nu = (c12 + c44) > 0.0 ? c12 / (2.0 * (c12 + c44)) : 0.0;
                an = 1.0;
                src = "db:" + p->getDbMaterial();
            }
            hdf5.write(geomGroup, "mat_e_gpa",  float(E));
            hdf5.write(geomGroup, "mat_nu",     float(nu));
            hdf5.write(geomGroup, "mat_aniso",  float(an));
            hdf5.write(geomGroup, "mat_source", src);
            paramsObj["mat_e_gpa"]  = E;
            paramsObj["mat_nu"]     = nu;
            paramsObj["mat_aniso"]  = an;
            paramsObj["mat_source"] = src;
        }
        paramsObj["lattice_family_key"] = Parameters::latticeFamilyKeyStored();
        hdf5.write(geomGroup, "lattice_achieved_density", float(Parameters::lattice_achieved_density));
        hdf5.write(geomGroup, "lattice_wall_voxels",      float(Parameters::lattice_wall_voxels));
        paramsObj["lattice_achieved_density"] = Parameters::lattice_achieved_density;
        paramsObj["lattice_wall_voxels"]      = Parameters::lattice_wall_voxels;
        if (!p->getFourierFile().isEmpty()) {
            hdf5.write(geomGroup, "fourier_file", p->getFourierFile());
            paramsObj["fourier_file"] = p->getFourierFile();
        }
        hdf5.write(geomGroup, "fourier_symmetry", p->getFourierSymmetry());
        hdf5.write(geomGroup, "plate_hole",       float(p->getPlateHole()));
        hdf5.write(geomGroup, "lattice_union",    Parameters::latticeUnionKeyStored().isEmpty() ? QStringLiteral("none") : Parameters::latticeUnionKeyStored());
        paramsObj["fourier_symmetry"] = p->getFourierSymmetry();
        paramsObj["plate_hole"]       = p->getPlateHole();
        paramsObj["lattice_union"]    = Parameters::latticeUnionKeyStored().isEmpty() ? QStringLiteral("none") : Parameters::latticeUnionKeyStored();
        hdf5.write(geomGroup, "lattice_subtract",      Parameters::latticeSubtractKeyStored().isEmpty() ? QStringLiteral("none") : Parameters::latticeSubtractKeyStored());
        hdf5.write(geomGroup, "lattice_subtract_size", float(p->getLatticeSubtractSize()));
        hdf5.write(geomGroup, "lattice_smooth",        float(p->getLatticeSmooth()));
        paramsObj["lattice_subtract"]      = Parameters::latticeSubtractKeyStored().isEmpty() ? QStringLiteral("none") : Parameters::latticeSubtractKeyStored();
        paramsObj["lattice_subtract_size"] = p->getLatticeSubtractSize();
        paramsObj["lattice_smooth"]        = p->getLatticeSmooth();
        // Smoothed noise: seed + noise_smooth + this grid fix the cell on any cube size.
        if (Parameters::latticeFamilyKeyStored().startsWith(QLatin1String("noise_"))) {
            hdf5.write(geomGroup, "noise_grid", kNoiseGrid);
            paramsObj["noise_grid"] = kNoiseGrid;
        }
        hdf5.write(geomGroup, "honeycomb_custom", p->getHoneycombCustom() ? 1 : 0);
        hdf5.write(geomGroup, "honeycomb_angle",  float(p->getHoneycombAngle()));
        hdf5.write(geomGroup, "honeycomb_rib",    float(p->getHoneycombRib()));
        paramsObj["honeycomb_custom"] = p->getHoneycombCustom();
        paramsObj["honeycomb_angle"]  = p->getHoneycombAngle();
        paramsObj["honeycomb_rib"]    = p->getHoneycombRib();
        hdf5.write(geomGroup, "assembly_struts", p->getAssemblyStruts());
        hdf5.write(geomGroup, "assembly_plates", p->getAssemblyPlates());
        hdf5.write(geomGroup, "assembly_shells", p->getAssemblyShells());
        hdf5.write(geomGroup, "assembly_holes",  p->getAssemblyHoles());
        hdf5.write(geomGroup, "assembly_spread", float(p->getAssemblySpread()));
        paramsObj["assembly_struts"] = p->getAssemblyStruts();
        paramsObj["assembly_plates"] = p->getAssemblyPlates();
        paramsObj["assembly_shells"] = p->getAssemblyShells();
        paramsObj["assembly_holes"]  = p->getAssemblyHoles();
        paramsObj["assembly_spread"] = p->getAssemblySpread();
        if (!p->getAssemblyFile().isEmpty()) {
            hdf5.write(geomGroup, "assembly_file", p->getAssemblyFile());
            paramsObj["assembly_file"] = p->getAssemblyFile();
        }
        hdf5.write(geomGroup, "foam_mode",    p->getFoamMode());
        hdf5.write(geomGroup, "foam_frame",   float(p->getFoamFrame()));
        hdf5.write(geomGroup, "foam_bubbles", p->getFoamBubbles());
        paramsObj["foam_mode"]    = p->getFoamMode();
        paramsObj["foam_frame"]   = p->getFoamFrame();
        paramsObj["foam_bubbles"] = p->getFoamBubbles();
        if (!p->getFoamFile().isEmpty()) {
            hdf5.write(geomGroup, "foam_file", p->getFoamFile());
            paramsObj["foam_file"] = p->getFoamFile();
        }
        // Printability of the rasterized cube (printability.h).
        const PrintabilityReport& pr = Parameters::printability;
        if (pr.computed) {
            hdf5.write(geomGroup, "voxel_mm",                  float(Parameters::lattice_voxel_mm));
            hdf5.write(geomGroup, "lattice_wall_mm",           float(Parameters::lattice_wall_voxels * Parameters::lattice_voxel_mm));
            hdf5.write(geomGroup, "print_ok",                  pr.ok ? 1 : 0);
            hdf5.write(geomGroup, "print_components",          pr.components);
            hdf5.write(geomGroup, "print_connected_directions", pr.connected_directions);
            hdf5.write(geomGroup, "print_islands",             pr.islands);
            hdf5.write(geomGroup, "print_largest_island_vox",  int(pr.largest_island_vox));
            hdf5.write(geomGroup, "print_island_fraction",     float(pr.island_fraction));
            hdf5.write(geomGroup, "print_island_fraction_box", float(pr.island_fraction_box));
            if (p->getLatticeMetricY() != 1.0 || p->getLatticeMetricZ() != 1.0) {   // only in cells made with the thickness metric
                hdf5.write(geomGroup, "lattice_metric_y", float(p->getLatticeMetricY()));
                hdf5.write(geomGroup, "lattice_metric_z", float(p->getLatticeMetricZ()));
                paramsObj["lattice_metric_y"] = p->getLatticeMetricY();
                paramsObj["lattice_metric_z"] = p->getLatticeMetricZ();
            }
            if (p->getLatticeRemoveIslands()) {   // only in runs that removed islands, so other files keep their layout
                hdf5.write(geomGroup, "remove_islands",        1);
                hdf5.write(geomGroup, "islands_removed",       Parameters::lattice_islands_removed);
                hdf5.write(geomGroup, "island_voxels_removed", int(Parameters::lattice_island_voxels_removed));
                paramsObj["islands_removed"]       = Parameters::lattice_islands_removed;
                paramsObj["island_voxels_removed"] = double(Parameters::lattice_island_voxels_removed);
            }
            paramsObj["print_islands"]              = pr.islands;
            paramsObj["print_largest_island_vox"]   = int(pr.largest_island_vox);
            paramsObj["print_island_fraction_box"]  = pr.island_fraction_box;
            hdf5.write(geomGroup, "print_closed_pore_fraction",float(pr.closed_pore_fraction));
            hdf5.write(geomGroup, "print_thin_fraction",       float(pr.thin_fraction));
            hdf5.write(geomGroup, "print_unsupported_best",    float(pr.unsupported_best));
            hdf5.write(geomGroup, "print_unsupported_z",       float(pr.unsupported[4]));
            hdf5.write(geomGroup, "print_best_direction",      QString::fromLatin1(PrintabilityReport::directionName(pr.best_direction)));
            hdf5.write(geomGroup, "print_verdict",             QString::fromStdString(pr.verdict));
            paramsObj["voxel_mm"]                   = Parameters::lattice_voxel_mm;
            paramsObj["lattice_wall_mm"]            = Parameters::lattice_wall_voxels * Parameters::lattice_voxel_mm;
            paramsObj["print_ok"]                   = pr.ok;
            paramsObj["print_components"]           = pr.components;
            paramsObj["print_connected_directions"] = pr.connected_directions;
            paramsObj["print_island_fraction"]      = pr.island_fraction;
            paramsObj["print_closed_pore_fraction"] = pr.closed_pore_fraction;
            paramsObj["print_thin_fraction"]        = pr.thin_fraction;
            paramsObj["print_unsupported_best"]     = pr.unsupported_best;
            paramsObj["print_best_direction"]       = QString::fromLatin1(PrintabilityReport::directionName(pr.best_direction));
            paramsObj["print_verdict"]              = QString::fromStdString(pr.verdict);
        }
        // The exact waves of a spinodoid / Fourier cell: one row per wave,
        // kx ky kz amplitude phase. This is the geometry vector of the sample.
        if (!Parameters::lattice_wave_terms.empty()) {
            std::vector<std::vector<float>> rows;
            rows.reserve(Parameters::lattice_wave_terms.size());
            for (const auto& t : Parameters::lattice_wave_terms)
                rows.push_back({ t[0], t[1], t[2], t[3], t[4] });
            hdf5.write(geomGroup, "lattice_wave_terms", rows);
            paramsObj["lattice_wave_count"] = static_cast<int>(rows.size());
        }
        // The members of a cubic-assembly cell: kind (0 strut, 1 plate, 2 shell,
        // 3 window), three points in the asymmetric unit, radius, weight.
        if (!Parameters::lattice_assembly_terms.empty()) {
            std::vector<std::vector<float>> rows;
            rows.reserve(Parameters::lattice_assembly_terms.size());
            for (const auto& t : Parameters::lattice_assembly_terms)
                rows.push_back(std::vector<float>(t.begin(), t.end()));
            hdf5.write(geomGroup, "lattice_assembly_terms", rows);
            paramsObj["lattice_assembly_count"] = static_cast<int>(rows.size());
        }
        // The sites of a foam cell, x y z in cell units: their Voronoi partition is the cell.
        if (!Parameters::lattice_foam_sites.empty()) {
            std::vector<std::vector<float>> rows;
            rows.reserve(Parameters::lattice_foam_sites.size());
            for (const auto& t : Parameters::lattice_foam_sites)
                rows.push_back({ t[0], t[1], t[2] });
            hdf5.write(geomGroup, "lattice_foam_sites", rows);
            paramsObj["lattice_foam_site_count"] = static_cast<int>(rows.size());
        }
        // A bio-inspired / architected form: its three shape knobs (cellforms.h).
        LatticeFamily fam = LatticeFamily::GyroidSheet;
        if (parseLatticeFamily(Parameters::latticeFamilyKeyStored(), fam) && isFormFamily(fam)) {
            hdf5.write(geomGroup, "form_a", p->getFormA());
            hdf5.write(geomGroup, "form_b", p->getFormB());
            hdf5.write(geomGroup, "form_c", p->getFormC());
            paramsObj["form_a"] = p->getFormA();
            paramsObj["form_b"] = p->getFormB();
            paramsObj["form_c"] = p->getFormC();
        }
        // A mycelium cell: its growth settings, its hyphae (ax ay az bx by bz weight per
        // piece, cell units, b not wrapped) and what the growth produced.
        if (!Parameters::lattice_mycelium_segments.empty()) {
            hdf5.write(geomGroup, "mycelium_mode",    p->getMyceliumMode());
            hdf5.write(geomGroup, "mycelium_length",  p->getMyceliumLength());
            hdf5.write(geomGroup, "mycelium_spores",  p->getMyceliumSpores());
            hdf5.write(geomGroup, "mycelium_unit",    p->getMyceliumUnit());
            hdf5.write(geomGroup, "mycelium_angle",   p->getMyceliumAngle());
            hdf5.write(geomGroup, "mycelium_wiggle",  p->getMyceliumWiggle());
            hdf5.write(geomGroup, "mycelium_fuse",    p->getMyceliumFuse());
            hdf5.write(geomGroup, "mycelium_taper",   p->getMyceliumTaper());
            hdf5.write(geomGroup, "mycelium_binding", p->getMyceliumBinding());
            hdf5.write(geomGroup, "mycelium_align",   p->getMyceliumAlign());
            hdf5.write(geomGroup, "mycelium_anchors", p->getMyceliumAnchors());
            hdf5.write(geomGroup, "mycelium_poor",    p->getMyceliumPoor());
            paramsObj["mycelium_mode"]    = p->getMyceliumMode();
            paramsObj["mycelium_length"]  = p->getMyceliumLength();
            paramsObj["mycelium_spores"]  = p->getMyceliumSpores();
            paramsObj["mycelium_unit"]    = p->getMyceliumUnit();
            paramsObj["mycelium_angle"]   = p->getMyceliumAngle();
            paramsObj["mycelium_wiggle"]  = p->getMyceliumWiggle();
            paramsObj["mycelium_fuse"]    = p->getMyceliumFuse();
            paramsObj["mycelium_taper"]   = p->getMyceliumTaper();
            paramsObj["mycelium_binding"] = p->getMyceliumBinding();
            paramsObj["mycelium_align"]   = p->getMyceliumAlign();
            paramsObj["mycelium_anchors"] = p->getMyceliumAnchors();
            paramsObj["mycelium_poor"]    = p->getMyceliumPoor();
            if (!p->getMyceliumFile().isEmpty()) {
                hdf5.write(geomGroup, "mycelium_file", p->getMyceliumFile());
                paramsObj["mycelium_file"] = p->getMyceliumFile();
            }
            std::vector<std::vector<float>> rows;
            rows.reserve(Parameters::lattice_mycelium_segments.size());
            for (const auto& t : Parameters::lattice_mycelium_segments)
                rows.push_back(std::vector<float>(t.begin(), t.end()));
            hdf5.write(geomGroup, "lattice_mycelium_segments", rows);
            paramsObj["lattice_mycelium_segment_count"] = static_cast<int>(rows.size());
            const mycelium::Stats& st = Parameters::lattice_mycelium_stats;
            hdf5.write(geomGroup, "mycelium_hypha_length", st.length);
            hdf5.write(geomGroup, "mycelium_fabric", std::vector<float>{ float(st.fabric[0]), float(st.fabric[1]), float(st.fabric[2]) });
            paramsObj["mycelium_hypha_length"] = st.length;
            if (st.grown) {
                hdf5.write(geomGroup, "mycelium_hyphae",        st.hyphae);
                hdf5.write(geomGroup, "mycelium_branchings",    st.branches);
                hdf5.write(geomGroup, "mycelium_fusions",       st.fusions);
                hdf5.write(geomGroup, "mycelium_free_ends",     st.freeEnds);
                hdf5.write(geomGroup, "mycelium_growth_unit",   st.growthUnit);
                hdf5.write(geomGroup, "mycelium_backbone_share", st.backbone);
                paramsObj["mycelium_hyphae"]         = st.hyphae;
                paramsObj["mycelium_branchings"]     = st.branches;
                paramsObj["mycelium_fusions"]        = st.fusions;
                paramsObj["mycelium_free_ends"]      = st.freeEnds;
                paramsObj["mycelium_growth_unit"]    = st.growthUnit;
                paramsObj["mycelium_backbone_share"] = st.backbone;
            }
        }
    }

    summaryStr += ")";

    rootObj["parameters"] = paramsObj;
    QJsonDocument doc(rootObj);
    QString jsonStr = QString::fromUtf8(doc.toJson(QJsonDocument::Indented));

    hdf5.write(geomGroup, "parameters_json",    jsonStr);
    hdf5.write(geomGroup, "parameters_summary", summaryStr);

    if (Parameters::percolation_rank6 >= 0)
        hdf5.writeIntAttribute(prefix, "geometry", "percolation_rank6", Parameters::percolation_rank6);

    qDebug() << "[HDF5] Saved geometry metadata for algorithm" << algo << "to" << geomGroup.c_str();
}

void writeFemConnectivity(HDF5Wrapper& hdf5, const std::string& prefix, const QString& mode)
{
    if (!mode.isEmpty()) hdf5.write(prefix + "/geometry", "fem_connectivity", mode);
}

QString readFemConnectivity(HDF5Wrapper& hdf5, const std::string& prefix)
{
    if (!hdf5.datasetExists(prefix, "geometry") || !hdf5.datasetExists(prefix + "/geometry", "fem_connectivity"))
        return {};
    return hdf5.readQString(prefix + "/geometry", "fem_connectivity");
}

GeomMetadata readGeometryMetadataFromHDF5(HDF5Wrapper& hdf5, const std::string& prefix)
{
    GeomMetadata meta;
    const std::string geomGroup = prefix + "/geometry";
    const bool hasGeomGroup = hdf5.datasetExists(prefix, "geometry");

    // 1. Algorithm
    if (hdf5.datasetExists(prefix, "algorithm")) {
        meta.algorithm = hdf5.readQString(prefix, "algorithm");
    } else if (hasGeomGroup && hdf5.datasetExists(geomGroup, "algorithm")) {
        meta.algorithm = hdf5.readQString(geomGroup, "algorithm");
    }

    // 2. Solver
    if (hdf5.datasetExists(prefix, "solver")) {
        meta.solver = hdf5.readQString(prefix, "solver");
    } else if (hasGeomGroup && hdf5.datasetExists(geomGroup, "solver")) {
        meta.solver = hdf5.readQString(geomGroup, "solver");
    }

    // 3. Seed
    if (hdf5.datasetExists(prefix, "seed")) {
        meta.seed = hdf5.readInt(prefix, "seed");
    } else if (hasGeomGroup && hdf5.datasetExists(geomGroup, "seed")) {
        meta.seed = hdf5.readInt(geomGroup, "seed");
    }

    // 4. Dimensions & Points
    if (hdf5.datasetExists(prefix, "cubeSize")) {
        meta.cubeSize = hdf5.readInt(prefix, "cubeSize");
    } else if (hasGeomGroup && hdf5.datasetExists(geomGroup, "cubeSize")) {
        meta.cubeSize = hdf5.readInt(geomGroup, "cubeSize");
    }

    if (hdf5.datasetExists(prefix, "numPoints")) {
        meta.numPoints = hdf5.readInt(prefix, "numPoints");
    } else if (hasGeomGroup && hdf5.datasetExists(geomGroup, "numPoints")) {
        meta.numPoints = hdf5.readInt(geomGroup, "numPoints");
    }

    if (hasGeomGroup) {
        if (hdf5.datasetExists(geomGroup, "points_mode")) {
            meta.pointsMode = hdf5.readQString(geomGroup, "points_mode");
        }
        if (hdf5.datasetExists(geomGroup, "is_periodic")) {
            meta.isPeriodic = (hdf5.readInt(geomGroup, "is_periodic") != 0);
        }
        if (hdf5.datasetExists(geomGroup, "minkowski_p")) {
            meta.minkowskiP = double(hdf5.readFloat(geomGroup, "minkowski_p"));
        }

        // 5. JSON & Summary
        if (hdf5.datasetExists(geomGroup, "parameters_json")) {
            meta.parametersJson = hdf5.readQString(geomGroup, "parameters_json");
            QJsonDocument doc = QJsonDocument::fromJson(meta.parametersJson.toUtf8());
            if (!doc.isNull() && doc.isObject()) {
                QJsonObject root = doc.object();
                if (root.contains("parameters") && root["parameters"].isObject()) {
                    meta.parameters = root["parameters"].toObject().toVariantMap();
                }
            }
        }

        if (hdf5.datasetExists(geomGroup, "parameters_summary")) {
            meta.summary = hdf5.readQString(geomGroup, "parameters_summary");
        }
    }

    if (meta.summary.isEmpty() && !meta.algorithm.isEmpty()) {
        meta.summary = QString("%1 (Size: %2³, Points: %3, Seed: %4)")
            .arg(meta.algorithm).arg(meta.cubeSize).arg(meta.numPoints).arg(meta.seed);
    }

    return meta;
}

bool applyGeometryMetadataToParameters(const GeomMetadata& meta)
{
    Parameters* p = Parameters::instance();
    if (!p) return false;

    if (!meta.algorithm.isEmpty()) p->setAlgorithm(meta.algorithm);
    if (meta.cubeSize > 0)         p->setSize(meta.cubeSize);
    if (meta.numPoints > 0)        p->setPoints(meta.numPoints);
    if (meta.seed > 0)             p->setSeed(static_cast<unsigned int>(meta.seed));
    if (!meta.pointsMode.isEmpty()) p->setPointsMode(meta.pointsMode);
    p->setIsPeriodic(meta.isPeriodic);
    if (meta.minkowskiP > 0.0)     p->setMinkowskiP(meta.minkowskiP);

    // A file written before the option existed holds a structure without cleanup.
    if (!meta.parameters.contains("grain_smooth")) p->setGrainSmooth(0);

    for (auto it = meta.parameters.begin(); it != meta.parameters.end(); ++it) {
        const QString& key = it.key();
        const QVariant& val = it.value();
        p->setProperty(key.toUtf8().constData(), val);
    }

    qDebug() << "[Parameters] Applied geometry metadata for algorithm" << meta.algorithm << "from HDF5";
    return true;
}

