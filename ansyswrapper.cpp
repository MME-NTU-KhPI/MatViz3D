#include <QtGlobal>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <cfloat>
#include <random>
#include <array>
#include <algorithm>
#include "ansyswrapper.h"
#include "stressresult.h"
#include "parameters.h"

#ifndef ANSYSWRAPPER_CPP_INCLUDED
#define ANSYSWRAPPER_CPP_INCLUDED

#define ANS_HI_VER 300	// ANSYS 30.0
#define ANS_LOW_VER 50	// ANSYS 5.0
#define BUFLEN 255

#define ANSLIC "ansys"

#define INPUTFILE "input.dat"
#define OUTPUTFILE "output.dat"

static const int S_MAP[6][6] = {
    {0,  1,  2,  3,  4,  5},
    {1,  6,  7,  8,  9,  10},
    {2,  7,  11, 12, 13, 14},
    {3,  8,  12, 15, 16, 17},
    {4,  9,  13, 16, 18, 19},
    {5,  10, 14, 17, 19, 20}
};

ansysWrapper::ansysWrapper(bool isBatch, bool initAnsys,
                           const std::vector<TextureLibrary::Component>* texture)
{
    m_kpid = 1;
    m_apdl = "";
    prep7();
    m_isBatch = isBatch;
    if (initAnsys) {
        tempDir.setAutoRemove(true);
        m_projectPath = tempDir.path();
        m_projectPath = QDir::toNativeSeparators(m_projectPath);

        QDateTime date = QDateTime::currentDateTime();
        m_jobName = QString("MatViz3D-%1-%2-%3-%4")
                        .arg(date.date().year())
                        .arg(date.date().month())
                        .arg(date.date().day())
                        .arg(date.time().second());

        findNp();
        findPathVersion();
        defaultArgs();
    }
    this->seed = Parameters::instance()->getSeed();
    const std::vector<TextureLibrary::Component>& tex =
        texture ? *texture : Parameters::textureComponents;
    if (!tex.empty()) {
        setTextureComponents(tex);
        qDebug() << "ansysWrapper: texture applied,"
                 << tex.size() << "component(s)";
    }
}

void ansysWrapper::setWorkingDirectory(QString path)
{
    // QTemporaryDir uses `path` as a name *template*, so its parent has to
    // exist already -- callers that mkpath() the directory only afterwards get
    // an invalid temp dir and a run() that fails with "cannot find the path".
    QDir().mkpath(QFileInfo(path).path());

    #if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
        tempDir = QTemporaryDir(path);
    #endif

    if (!tempDir.isValid()) {
        qCritical() << "Failed to create temporary directory at path:" << path;
        return;
    }
    // Debug aid: keep input.dat/output.dat/ls_*.csv around for inspection.
    if (qEnvironmentVariableIsSet("MATVIZ_KEEP_ANSYS_TMP"))
        tempDir.setAutoRemove(false);
    m_projectPath = tempDir.path();
    m_projectPath = QDir::toNativeSeparators(m_projectPath);
    qDebug() << "Woring directory is set to: " << m_projectPath;
    defaultArgs();
}

void ansysWrapper::setSeed(unsigned int seed)
{
    this->seed = seed;
}

bool ansysWrapper::clear_temp_data()
{
    if (qEnvironmentVariableIsSet("MATVIZ_KEEP_ANSYS_TMP")) {
        qDebug() << "MATVIZ_KEEP_ANSYS_TMP set -- keeping" << m_projectPath;
        return false;
    }
    bool res = tempDir.remove();
    qDebug() << "Ansys tmp dir has been removed :" << res;
    return res;
}

bool ansysWrapper::run()
{
    return this->run(m_apdl);
}

bool ansysWrapper::run(QString apdl)
{
    QString fileName;

    if (m_isBatch)
        fileName = m_projectPath + "/" + QString::fromLatin1(INPUTFILE);
    else
    {
        QString ansVersionStr;
        ansVersionStr = QString::number(m_ansVersion);
        fileName = m_projectPath + "/start.ans";
    }

    qDebug() << "temp dir path" << m_projectPath;
    if (!tempDir.isValid())
    {
        qDebug() <<"Temp dir error: " << tempDir.errorString();
        return false;
    }

    QFile f(fileName);
    if(!f.open(QFile::WriteOnly|QFile::Text))
    {
        qDebug() << "Could not open the file for writing:" << fileName;
        return false;
    }
    f.write(apdl.toLatin1());
    f.close();

    qDebug() << "Ansys project path " << m_projectPath;
    qDebug() << "Ansys path and arguments: " << m_arg;
    qDebug() << "Ansys executable " << m_pathToAns;

    if (m_pathToAns.isEmpty())
    {
        qCritical() << "ANSYS is not available; the input file was written, nothing was run:" << fileName;
        return false;
    }

    QProcess pr;
    pr.setWorkingDirectory(m_projectPath);
    pr.start(m_pathToAns, m_arg);

    // A program that never started used to send the loop below spinning at
    // 100 % CPU (waitForFinished() returns false at once for it), and its exit
    // code 0 would then have counted as success.
    if (!pr.waitForStarted(60000))
    {
        qCritical().noquote() << "ANSYS did not start:" << m_pathToAns << "-" << pr.errorString();
        return false;
    }

    QString monitorFilePath = m_projectPath + "/" + m_jobName + ".mntr";
    QFile monitorFile(monitorFilePath);

    QString lastLine, oldLastLine;
    while (!pr.waitForFinished(1000)) // Check every second
    {
        if (pr.state() == QProcess::NotRunning)
            break;   // ended without "finished" (crash, read error): waitForFinished() no longer waits
        if (monitorFile.exists() && monitorFile.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            QTextStream in(&monitorFile);

            while (!in.atEnd())
            {
                lastLine = in.readLine();
            }
            monitorFile.close();

            if (!lastLine.isEmpty() && oldLastLine != lastLine)
            {
                oldLastLine = lastLine;
                qDebug().noquote() << "ANSYS Progress: " << lastLine;
            }
        }
    }

    qDebug().noquote() << "Ansys process output:\n" + pr.readAll();
    qDebug() << "Ansys process finished with code: " << pr.exitCode() << " Status: " << exitCodeToText(pr.exitCode());

    QFile ans_output(tempDir.filePath(m_jobName+".err"));
    if(ans_output.open(QFile::ReadOnly | QFile::Text))
    {
        qDebug().noquote() << ans_output.readAll();
        ans_output.close();
    }

    // output.dat is ANSYS's own solver log (batch stdout redirect) -- notes
    // and warnings about constraint equations (duplicates, conflicts with a
    // D constraint on the same DOF, etc.) show up here, not in the .err file.
    QFile ans_stdout(m_projectPath + "/" + OUTPUTFILE);
    if (ans_stdout.open(QFile::ReadOnly | QFile::Text)) {
        QTextStream in(&ans_stdout);
        QStringList flagged;
        while (!in.atEnd()) {
            QString line = in.readLine();
            if (line.contains("WARNING", Qt::CaseInsensitive) ||
                line.contains("ERROR", Qt::CaseInsensitive) ||
                line.contains("CONSTRAINT EQUATION", Qt::CaseInsensitive) ||
                line.contains("NOTE", Qt::CaseInsensitive))
                flagged << line;
        }
        ans_stdout.close();
        qDebug() << "[applyPeriodicBC/run] [DEBUG] output.dat flagged lines:" << flagged.size();
        for (const QString& l : flagged)
            qDebug().noquote() << "  " << l;
    } else {
        qDebug() << "[applyPeriodicBC/run] [DEBUG] could not open output.dat at" << (m_projectPath + "/" + OUTPUTFILE);
    }

    if (pr.exitStatus() != QProcess::NormalExit)
    {
        qCritical().noquote() << "ANSYS ended abnormally:" << pr.errorString();
        return false;
    }
    bool status = pr.exitCode() == 0 || pr.exitCode() == 8;
    return status;
}

QString ansysWrapper::exitCodeToText(int retcode)
{
    QMap<int, QString> exitcodes;

    exitcodes[0] = "Normal Exit";
    exitcodes[1] = "Stack Error";
    exitcodes[2] = "Stack Error";
    exitcodes[3] = "Stack Error";
    exitcodes[4] = "Stack Error";
    exitcodes[5] = "Command Line Argument Error";
    exitcodes[6] = "Accounting File Error";
    exitcodes[7] = "Auth File Verification Error";
    exitcodes[8] = "Error in ANSYS or End-of-run";
    exitcodes[11] = "User Routine Error";
    exitcodes[12] = "Macro STOP Command";
    exitcodes[14] = "XOX Error";
    exitcodes[15] = "Fatal Error";
    exitcodes[16] = "Possible Full Disk";
    exitcodes[17] = "Possible Corrupted or Missing File";
    exitcodes[18] = "Possible Corrupted DB File";
    exitcodes[21] = "Authorized Code Section Entered";
    exitcodes[25] = "Unable to Open X11 Server";
    exitcodes[30] = "Quit Signal";
    exitcodes[31] = "Failure to Get Signal";
    exitcodes[32] = "System-dependent Error";

    if (retcode > 32)
        exitcodes[retcode] = "Unknown Error. Check for *.lock files in working directory and delete it";

    return exitcodes[retcode];
}

QString ansysWrapper::ansysSysDir()
{
    QString sysdir = qEnvironmentVariable("ANSYS_SYSDIR");
    if (sysdir.isEmpty())
    {
        #if defined(_WIN32) || defined(_WIN64)
            sysdir = "winx64";
        #else
            sysdir = "";
        #endif
        qWarning() << "ANSYS_SYSDIR is empty. Use " << sysdir<< "as default value";
    }

    return sysdir;
}

void ansysWrapper::defaultArgs()
{
    m_arg.clear();

    m_arg << "-p"   << ANSLIC
          << "-np"  << QString::number(m_np)
          << "-dir" << m_projectPath
          << "-j"   << m_jobName;

    if (m_isBatch)
    {
        m_arg.prepend("-b");
        m_arg << "-i" << INPUTFILE
              << "-o" << OUTPUTFILE;
    }
    else
    {
        m_arg.prepend("-g");
        m_arg << "-s" << "read"
              << "-d" << ansysSysDir();
    }
}


void ansysWrapper::createFEfromArray(int32_t*** voxels, short int numCubes, int numSeeds, bool is_random_orientation)
{
    this->m_numCubes = numCubes;

    m_texture.setSeed(this->seed);
    if (!m_useCustomTexture) {
        m_texture.setMode(is_random_orientation ? TextureLibrary::Mode::Random
                                                : TextureLibrary::Mode::Cube);
    }

    for (int i = 0; i < numSeeds + 1; i++)
        this->createLocalCS(is_random_orientation);

    static const float node_coordinates[21][3] =
        {
            {-999, -999, -999},
            {0.0, 0.0, 0.0}, // 1
            {1.0, 0.0, 0.0}, // 2
            {1.0, 1.0, 0.0}, // 3
            {0.0, 1.0, 0.0}, // 4

            {0.0, 0.0, 1.0}, // 5
            {1.0, 0.0, 1.0}, // 6
            {1.0, 1.0, 1.0}, // 7
            {0.0, 1.0, 1.0}, // 8

            {0.5, 0.0, 0.0}, // 9
            {1.0, 0.5, 0.0}, // 10
            {0.5, 1.0, 0.0}, // 11
            {0.0, 0.5, 0.0}, // 12

            {0.5, 0.0, 1.0}, // 13
            {1.0, 0.5, 1.0}, // 14
            {0.5, 1.0, 1.0}, // 15
            {0.0, 0.5, 1.0}, // 16

            {0.0, 0.0, 0.5}, // 17
            {1.0, 0.0, 0.5}, // 18
            {1.0, 1.0, 0.5}, // 19
            {0.0, 1.0, 0.5}, // 20
            /*
            {0.0, 1.0, 0.0},
            {0.0, 0.0, 0.0},
            {0.0, 0.5, 0.0},
            {1.0, 1.0, 0.0},
            {0.5, 1.0, 0.0},
            {1.0, 0.0, 0.0},
            {1.0, 0.5, 0.0},
            {0.5, 0.0, 0.0},
            {0.0, 0.0, 1.0},
            {1.0, 0.0, 1.0},
            {0.5, 0.0, 1.0},
            {1.0, 1.0, 1.0},
            {1.0, 0.5, 1.0},
            {0.0, 1.0, 1.0},
            {0.5, 1.0, 1.0},
            {0.0, 0.5, 1.0},
            {0.0, 0.0, 0.5},
            {1.0, 0.0, 0.5},
            {1.0, 1.0, 0.5},
            {0.0, 1.0, 0.5},*/
        };

    n3d::node3d key;
    QVector<int> elemets;
    QVector<int> tmp_elemets(20);
    int node_number = 0;

    int approx_num_nodes = 4 * pow(numCubes,3) + 9 * pow(numCubes,2) + 6 * numCubes + 1; // this make by building regression
    nodes.reserve(approx_num_nodes); // allocate memory for 20*numCubes^3 nodes
    QHash<int, n3d::node3d> reverse_nodes;
    reverse_nodes.reserve(approx_num_nodes); // allocate memory for 20*numCubes^3 nodes
    qDebug() << "Creating nodes";
    for (int i = 0; i < numCubes; i++)
    {
        for (int j = 0; j < numCubes; j++)
            for (int k = 0; k < numCubes; k++)
            {
                if (voxels[i][j][k] == 0) // skip empty cells
                    continue;

                for (int l = 1; l <= 20; l++)
                {
                    key.data[0] = node_coordinates[l][0] + i;
                    key.data[1] = node_coordinates[l][1] + j;
                    key.data[2] = node_coordinates[l][2] + k;
                    int current_node = l - 1;
                    if (nodes.contains(key))
                    {
                        tmp_elemets[l-1] = nodes[key];
                    }
                    else
                    {
                        nodes.insert(key, node_number + current_node);
                        reverse_nodes.insert(node_number + current_node, key);
                        tmp_elemets[l-1] = node_number + current_node;
                    }

                }
                node_number += 20;
                elemets.append(tmp_elemets);
            }
        if (i%3 == 0)
        {
            qDebug() << "Progress: " << i * 100 / numCubes <<"%";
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


    apdl << "NBLOCK,6,SOLID,"<< Qt::endl;
    apdl <<"(3i9,6e21.13e3)" << Qt::endl ;
    qDebug() << "Adding apdl for nodes";
    for (auto ni = nodes.constBegin(); ni!=nodes.constEnd(); ni++)
    {
        apdl.setFieldWidth(9);
        apdl << ni.value()+1 << 0 << 0;
        apdl.setFieldWidth(21);
        apdl << QString::number(ni.key().data[0], 'E', 13)
             << QString::number(ni.key().data[1], 'E', 13)
             << QString::number(ni.key().data[2], 'E', 13);
        apdl.setFieldWidth(0);
        apdl << Qt::endl;
    }
    apdl <<"N,R5.3,LOC,-1," << Qt::endl;

    qDebug() << "Adding apdl for elements";
    apdl << "EBLOCK,19,SOLID" << Qt::endl;
    apdl << "(19i10)" << Qt::endl;
    size_t el_size = elemets.size();
    int max_created_cs_id = m_lcs - 1;

    for (size_t ei = 0; ei < el_size; ei += 8)
    {
        key = reverse_nodes.value(elemets[ei]);
        int kx = (int)key[0], ky = (int)key[1], kz = (int)key[2];
        int mat_id = 1;
        int el_id = 1;
        int real_const = 1;
        int sec_id = 1;

        int calculated_cs_id = voxels[kx][ky][kz] + 11;
        int coord_sys_id;

        if (calculated_cs_id > max_created_cs_id)
        {
            coord_sys_id = 0;
        } else {
            coord_sys_id = calculated_cs_id;
        }

        int bd_flag = 0;
        int sld_ref = 0;
        int el_shape = 0;
        int el_num_nodes = 8;
        int exclude_key = 0;
        int el_number = ei / el_num_nodes + 1;

        apdl.setFieldWidth(9);
        apdl << mat_id << el_id << real_const << sec_id << coord_sys_id << bd_flag << sld_ref
             << el_shape << el_num_nodes << exclude_key << el_number;
        for (size_t j = ei; j < ei+20; j++)
        {
            apdl << elemets[j] + 1;
            if (j - ei == 7)
            {
                apdl.setFieldWidth(0);
                apdl << Qt::endl;
                apdl.setFieldWidth(10);
            }
        }
        apdl.setFieldWidth(0);
        apdl << Qt::endl;

        if (ei%(el_size/100) == 0)
            qDebug() << "Progress: " << ei * 100 / el_size <<"%";

    }
    qDebug() << "Done";
    apdl << -1 << Qt::endl; // indicate end of the list
    apdl << Qt::endl;
    apdl << "CSYS, 0"<<Qt::endl; //switch to global coord system
    QString FEM_info = "FE Model info:\n\t nodes:%1\n\t elements:%2";
    qInfo().noquote() << FEM_info.arg(nodes.size()).arg(elemets.size()/20);
}

void ansysWrapper::createFEfromArray8Node(int32_t*** voxels, short int numCubes, int /*numSeeds*/, bool is_random_orientation,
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

    const bool faceNodes = m_connectivity == FemConnectivity::Face;
    m_faceMesh = {};
    if (faceNodes) {
        m_faceMesh = feconn::buildFaceMesh(voxels, numCubes);
        elements = QVector<int>(m_faceMesh.elementNodes.begin(), m_faceMesh.elementNodes.end());
        for (size_t id = 0; id < m_faceMesh.nodePos.size(); ++id) {
            const feconn::Pos& p = m_faceMesh.nodePos[id];
            reverse_nodes.insert(int(id), n3d::node3d{ { float(p[0]), float(p[1]), float(p[2]) } });
        }
        for (size_t v : m_faceMesh.voxelOfElement) {
            const feconn::Pos p = m_faceMesh.voxelPos(v);
            ansys_to_voxel_map.push_back((p[2] * numCubes + p[1]) * numCubes + p[0]);
        }
        const QString report = QString("%1 part(s), %2 % of the solid outside the largest, which crosses the cube in "
                                       "%3 direction(s)")
                                   .arg(m_faceMesh.parts)
                                   .arg(100.0 * m_faceMesh.outsideFraction(), 0, 'f', 4)
                                   .arg(m_faceMesh.wrapRank);
        qInfo().noquote() << "[FE mesh] nodes shared through common faces only:" << report;
        if (m_faceMesh.parts > 1 || m_faceMesh.wrapRank < 2)
            qWarning().noquote() << "[FE mesh] the solid is not held in place:" << report
                                 << "- free parts or a free rotation can make the stiffness matrix singular";
    }

    qDebug() << "Creating nodes for 8-node elements";
    if (!faceNodes)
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
    auto writeNode = [&apdl](int id, const n3d::node3d& at)
    {
        apdl.setFieldWidth(9);
        apdl << id + 1;
        apdl.setFieldWidth(20);
        apdl << QString::number(at.data[0], 'E', 9)
             << QString::number(at.data[1], 'E', 9)
             << QString::number(at.data[2], 'E', 9);
        apdl.setFieldWidth(0);
        apdl << Qt::endl;
    };
    for (auto ni = nodes.constBegin(); ni != nodes.constEnd(); ni++)
        writeNode(ni.value(), ni.key());
    for (int id = 0; id < int(m_faceMesh.nodePos.size()); ++id)
        writeNode(id, reverse_nodes.value(id));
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
    qInfo().noquote() << FEM_info.arg(reverse_nodes.size()).arg(elements.size() / 8);
}

int ansysWrapper::createLocalCS(bool /*is_random_orientation*/, double x, double y, double z)
{
    QTextStream apdl(&m_apdl);
    int cs_id = this->m_lcs;
    double eu_angles[3] = {0};
    // if (is_random_orientation)
    //     this->generate_random_angles(eu_angles, true);

    m_texture.sampleNext(eu_angles, true);

    this->local_cs.push_back(std::vector<float>(eu_angles, eu_angles + 3));

    qDebug() << "Creating local CS #" << cs_id;
    qDebug() << "    Position: (" << x << "," << y << "," << z << ")";
    qDebug() << "    phi1: " << eu_angles[0];
    qDebug() << "    phi: "  << eu_angles[1];
    qDebug() << "    phi2: " << eu_angles[2];

    apdl << "LOCAL," << cs_id << ","
         << 0 << "," << x << "," << y << ","
         << z << ","
         << eu_angles[0] << "," << eu_angles[1] << "," << eu_angles[2]
         << "," << 1 << "," << 1 << ",\n";

    this->m_lcs++;
    return cs_id;
}

int ansysWrapper::createLocalCS(double phi1_bunge, double Phi_bunge, double phi2_bunge, double x, double y, double z)
{
    QTextStream apdl(&m_apdl);
    int cs_id = this->m_lcs;

    // ANSYS's LOCAL command ends up applying the TRANSPOSE (= inverse, for a
    // rotation matrix) of the crystal orientation that bungeZXZtoAnsysZXY's
    // angles were derived to reproduce -- confirmed by comparing FFT vs ANSYS
    // effective stiffness under a forced single-crystal orientation (see
    // solver_compare / MATVIZ_FORCE_ORIENT_DEG). Feeding the INVERSE Bunge
    // ZXZ orientation here (reverse order, negate each angle: g(phi1,Phi,phi2)^-1
    // = g(-phi2,-Phi,-phi1)) cancels that transpose so the FE material axes end
    // up matching the FFT solver's g exactly.
    double thxy, thyz, thzx;
    bungeZXZtoAnsysZXY(-phi2_bunge, -Phi_bunge, -phi1_bunge, thxy, thyz, thzx);
    const double r2d = 180.0 / M_PI;
    double eu_angles[3] = { thxy * r2d, thyz * r2d, thzx * r2d };

    this->local_cs.push_back(std::vector<float>(eu_angles, eu_angles + 3));

    qDebug() << "Creating local CS #" << cs_id << "(shared Bunge orientation)";
    qDebug() << "    Position: (" << x << "," << y << "," << z << ")";
    qDebug() << "    THXY: " << eu_angles[0];
    qDebug() << "    THYZ: "  << eu_angles[1];
    qDebug() << "    THZX: " << eu_angles[2];

    apdl << "LOCAL," << cs_id << ","
         << 0 << "," << x << "," << y << ","
         << z << ","
         << eu_angles[0] << "," << eu_angles[1] << "," << eu_angles[2]
         << "," << 1 << "," << 1 << ",\n";

    this->m_lcs++;
    return cs_id;
}

void ansysWrapper::applyTensBC(double x1, double y1, double z1,
                               double x2, double y2, double z2,
                               double epsx, double epsy, double epsz)
{
    this->prep7();
    this->clearBC();
    QTextStream apdl(&m_apdl);
    apdl << "!-----Apply Tension BC -------"<< Qt::endl;
    apdl << "NSEL,S,LOC,X," << x1 << Qt::endl;
    apdl << "D, ALL, UX, 0" << Qt::endl;

    apdl << "NSEL,S,LOC,X," << x2 << Qt::endl;
    apdl << "D, ALL, UX," << x2 * epsx << Qt::endl;

    apdl << "NSEL,S,LOC,Y," << y1 << Qt::endl;
    apdl << "D, ALL, UY, 0" << Qt::endl;

    apdl << "NSEL,S,LOC,Y," << y2 << Qt::endl;
    apdl << "D, ALL, UY," << y2 * epsy<< Qt::endl;

    apdl << "NSEL,S,LOC,Z," << z1 << Qt::endl;
    apdl << "D, ALL, UZ, 0" << Qt::endl;
    apdl << "NSEL,S,LOC,Z," << z2 << Qt::endl;
    apdl << "D, ALL, UZ, " << z2*epsz<<Qt::endl;

    apdl << "NSEL,S, , ,all" << Qt::endl;
    apdl << "LSWRITE," << Qt::endl;
}

void ansysWrapper::applyPureShearBC(double x1, double y1, double z1, double x2, double y2, double z2, const QString& shear_plane, double shear_disp)
{
    this->prep7();
    this->clearBC();
    QTextStream apdl(&m_apdl);

    char load_direction_axis;
    double load_dir_min, load_dir_max, load_magnitude;
    char load_sliding_axis;
    double slide_min, slide_max;
    char free_axis;

    if (shear_plane == "XY") {
        load_direction_axis = 'X';
        load_dir_min = x1;
        load_dir_max = x2;
        load_magnitude = x2 * shear_disp;
        load_sliding_axis = 'Y';
        slide_min = y1;
        slide_max = y2;
        free_axis = 'Z';
    } else if (shear_plane == "XZ") {
        load_direction_axis = 'X';
        load_dir_min = x1;
        load_dir_max = x2;
        load_magnitude = x2 * shear_disp;
        load_sliding_axis = 'Z';
        slide_min = z1;
        slide_max = z2;
        free_axis = 'Y';
    } else if (shear_plane == "YZ") {
        load_direction_axis = 'Y';
        load_dir_min = y1;
        load_dir_max = y2;
        load_magnitude = y2 * shear_disp;
        load_sliding_axis = 'Z';
        slide_min = z1;
        slide_max = z2;
        free_axis = 'X';
    } else {
        throw std::invalid_argument("shear_plane should be one of 'XY', 'XZ', or 'YZ'");
    }

    QString load_direction_token = QString("U%1").arg(load_direction_axis);
    QString load_sliding_token = QString("U%1").arg(load_sliding_axis);
    QString free_displ_token = QString("U%1").arg(free_axis);

    apdl << "!-----Apply Pure Shear BC for 3D case -------" << Qt::endl;
    // Bottom face where sliding_axis = min: zero displacement in direction_axis, free in free_axis
    apdl << QString("NSEL,S,LOC,%1,%2").arg(load_sliding_axis).arg(slide_min)  << Qt::endl;
    apdl << QString("D,ALL,%1,0").arg(load_direction_token)  << Qt::endl;
    apdl << QString("D,ALL,%1,0").arg(free_displ_token)  << Qt::endl;
    apdl << "NSEL,ALL\n";

    // Top face where sliding_axis = max: displacement in direction_axis, free in free_axis
    apdl << QString("NSEL,S,LOC,%1,%2").arg(load_sliding_axis).arg(slide_max) << Qt::endl;
    apdl << QString("D,ALL,%1,%2").arg(load_direction_token).arg(load_magnitude) << Qt::endl;
    apdl << QString("D,ALL,%1,0").arg(free_displ_token) << Qt::endl;
    apdl << "NSEL,ALL\n";

    // Left and right faces where direction_axis = min and max: zero displacement in sliding_axis, free in free_axis
    apdl << QString("NSEL,S,LOC,%1,%2").arg(load_direction_axis).arg(load_dir_min) << Qt::endl;
    apdl << QString("NSEL,A,LOC,%1,%2").arg(load_direction_axis).arg(load_dir_max) << Qt::endl;
    apdl << QString("D,ALL,%1,0").arg(load_sliding_token) << Qt::endl;
    apdl << QString("D,ALL,%1,0").arg(free_displ_token) << Qt::endl;
    apdl << "NSEL,ALL" << Qt::endl;
    apdl << "LSWRITE," << Qt::endl;
}


n3d::node3d ansysWrapper::EstimateDisplacement(const n3d::node3d& node,
                                                          double x_origin, double y_origin, double z_origin,
                                                          double epsilon_x, double epsilon_y, double epsilon_z,
                                                          double epsilon_xy, double epsilon_xz, double epsilon_yz)
{
    double nx = node[0], ny = node[1], nz = node[2];
    double local_x = nx - x_origin;
    double local_y = ny - y_origin;
    double local_z = nz - z_origin;

    double u_x = epsilon_x * local_x + epsilon_xy * local_y + epsilon_xz * local_z;
    double u_y = epsilon_y * local_y + epsilon_xy * local_x + epsilon_yz * local_z;
    double u_z = epsilon_z * local_z + epsilon_xz * local_x + epsilon_yz * local_y;

    // return std::make_tuple(u_x, u_y, u_z);
    n3d::node3d displacement;

    displacement.data[0] = u_x;
    displacement.data[1] = u_y;
    displacement.data[2] = u_z;

    return displacement;
}

bool ansysWrapper::IsFaceNode(const n3d::node3d& node,
                              double x1, double y1, double z1,
                              double x2, double y2, double z2)
{
    // node_buffer is the tolerance for being "on the face"
    double node_buffer = 0.25;

    // Extract node coordinates for readability
    double nx = node[0], ny = node[1], nz = node[2];

    // Check proximity to each face of the cube in all three dimensions
    bool closeToXFace = std::abs(nx - x1) <= node_buffer || std::abs(nx - x2) <= node_buffer;
    bool closeToYFace = std::abs(ny - y1) <= node_buffer || std::abs(ny - y2) <= node_buffer;
    bool closeToZFace = std::abs(nz - z1) <= node_buffer || std::abs(nz - z2) <= node_buffer;

    // Node is on a face if it's close to at least one face in any dimension
    bool isOnFace = closeToXFace || closeToYFace || closeToZFace;

    // Additionally, the node must be within the bounds of the other two dimensions
    // to be considered on a face and not outside the cube
    bool withinBoundsX = nx >= std::min(x1, x2) && nx <= std::max(x1, x2);
    bool withinBoundsY = ny >= std::min(y1, y2) && ny <= std::max(y1, y2);
    bool withinBoundsZ = nz >= std::min(z1, z2) && nz <= std::max(z1, z2);

    return isOnFace && withinBoundsX && withinBoundsY && withinBoundsZ;
}

void ansysWrapper::applyComplexLoads(double x1, double y1, double z1,
                                     double x2, double y2, double z2,
                                     double eps_x, double eps_y, double eps_z,
                                     double eps_xy, double eps_xz, double eps_yz)
{
    this->prep7();
    this->clearBC();
    QTextStream apdl(&m_apdl);
    n3d::node3d displacement;

    std::vector<float> eps_vec = {static_cast<float>(eps_x),
                                  static_cast<float>(eps_y),
                                  static_cast<float>(eps_z),
                                  static_cast<float>(eps_xy),
                                  static_cast<float>(eps_yz),
                                  static_cast<float>(eps_xz)};

    this->eps_as_loading.push_back(eps_vec);

    apdl << "!-----Apply BC for 3D case -------" << Qt::endl;
    apdl <<"/NOPR" << Qt::endl;
    auto prescribe = [&](const n3d::node3d& at, int id)
    {
        bool is_on_face = ansysWrapper::IsFaceNode(at, x1, y1, z1, x2, y2, z2);
        int node_id = id + 1;

        if (is_on_face)
        {
            displacement = EstimateDisplacement(at, x1, y1, z1, eps_x, eps_y, eps_z, eps_xy, eps_xz, eps_yz);
            apdl << "D, "<< node_id <<", UX, " << displacement[0] << Qt::endl;
            apdl << "D, "<< node_id <<", UY, " << displacement[1] << Qt::endl;
            apdl << "D, "<< node_id <<", UZ, " << displacement[2] << Qt::endl;
        }

    };
    for (auto ni = nodes.constBegin(); ni != nodes.constEnd(); ni++)
        prescribe(ni.key(), ni.value());
    for (size_t id = 0; id < m_faceMesh.nodePos.size(); ++id) {
        const feconn::Pos& p = m_faceMesh.nodePos[id];
        prescribe(n3d::node3d{ { float(p[0]), float(p[1]), float(p[2]) } }, int(id));
    }
    apdl <<"/GOPR" << Qt::endl;
    apdl << "!-----END Apply BC for 3D case -------" << Qt::endl;
    apdl << "NSEL,S, , ,all" << Qt::endl;
    apdl << "LSWRITE," << Qt::endl;

    // qDebug() << "nodes size:" << nodes.size();

}

void ansysWrapper::applyPeriodicBC(double x1, double y1, double z1,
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

    if (m_connectivity == FemConnectivity::Face) {
        applyFacePeriodicBC(apdl, jump, coupleNode);
        finishPeriodicBC(apdl, solveNow);
        return;
    }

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

        if (!m_weakSpringDone)                 // model edits: once per mesh
            writeWeakSprings(apdl, nearId, nearPos, groundId);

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

    finishPeriodicBC(apdl, solveNow);
}

// Three COMBIN14 springs (one per direction) between a node and a ground node at the same
// place, 1e-6 of the largest C11 each. Model edits, so written once per mesh.
void ansysWrapper::writeWeakSprings(QTextStream& apdl, int nearId, const double nearPos[3], int groundId)
{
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

// Periodic conditions of a mesh with split nodes (FemConnectivity::Face). A group of voxels
// joined through faces at a boundary grid point has one node per place where the cube repeats
// that point; the copies are tied to the first of them, a star without chains or repeats.
// Groups that meet only along an edge or at a corner stay independent, also across the
// boundary. Exactly one copy is prescribed, u = eps . x, to stop the rigid translation: the
// other copies of its group follow through their equations, and no slave carries a D.
void ansysWrapper::applyFacePeriodicBC(QTextStream& apdl,
                                       const std::function<std::array<double, 3>(double, double, double)>& jump,
                                       const std::function<void(int, int, const std::array<double, 3>&)>& coupleNode)
{
    const feconn::FaceMesh& mesh = m_faceMesh;
    if (mesh.nodePos.empty()) {
        qWarning() << "[applyPeriodicBC] Mesh has no nodes -- skipping periodic BC.";
        return;
    }
    auto prescribe = [&](int id, const feconn::Pos& p) {
        const auto u = jump(p[0], p[1], p[2]);
        apdl << "D," << id << ",UX," << u[0] << Qt::endl;
        apdl << "D," << id << ",UY," << u[1] << Qt::endl;
        apdl << "D," << id << ",UZ," << u[2] << Qt::endl;
    };

    const std::vector<feconn::BoundaryGroup> groups = feconn::boundaryGroups(mesh);
    if (const feconn::BoundaryGroup* anchor = feconn::cornerAnchor(mesh, groups)) {
        prescribe(anchor->nodes.front() + 1, mesh.nodePos[size_t(anchor->nodes.front())]);
    } else {
        // The main part does not reach the corner in any of its 8 copies: weak springs, as
        // for shared nodes, but on the main part rather than on whatever is nearest.
        const int near = feconn::nearestMainNode(mesh);
        const feconn::Pos& p = mesh.nodePos[size_t(near)];
        const int groundId = int(mesh.nodePos.size()) + 1;
        const double at[3] = { double(p[0]), double(p[1]), double(p[2]) };
        if (!m_weakSpringDone) writeWeakSprings(apdl, near + 1, at, groundId);
        prescribe(groundId, p);
    }

    int ties = 0;
    for (const feconn::BoundaryGroup& g : groups) {
        const int master = g.nodes.front();
        const feconn::Pos& m = mesh.nodePos[size_t(master)];
        for (size_t c = 1; c < g.nodes.size(); ++c, ++ties) {
            const feconn::Pos& s = mesh.nodePos[size_t(g.nodes[c])];
            coupleNode(g.nodes[c] + 1, master + 1, jump(m[0] - s[0], m[1] - s[1], m[2] - s[2]));
        }
    }
    qDebug() << "[applyPeriodicBC] split nodes: total =" << mesh.nodePos.size() << " boundary groups =" << groups.size()
             << " tied copies =" << ties << " springs =" << m_weakSpringDone;
}

void ansysWrapper::finishPeriodicBC(QTextStream& apdl, bool solveNow)
{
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


void ansysWrapper::prep7()
{
    QTextStream(&m_apdl) << "FINISH" << Qt::endl;
    QTextStream(&m_apdl) << "/prep7" << Qt::endl;
}

void ansysWrapper::clearBC()
{
    QTextStream(&m_apdl) << "LSCLEAR,ALL" << Qt::endl;
}

void ansysWrapper::findNp()
{
    bool ok;
    m_np = qEnvironmentVariableIntValue("NUMBER_OF_PROCESSORS", &ok);
    qDebug() << "Deteced NUMBER_OF_PROCESSORS = " << m_np;
    if (ok == false)
    {
        m_np = 1;
        qDebug() << "Error due to NUMBER_OF_PROCESSORS detection \n";
        qDebug() << "set NUMBER_OF_PROCESSORS = " << m_np;
    }
}

bool ansysWrapper::locateAnsys(QString* executable, int* version, QString* reason)
{
    QString env;
    int found = -1;
    for (int i = ANS_HI_VER; i >= ANS_LOW_VER; i--)
    {
        const QString envName = "ANSYS" + QString::number(i) + "_DIR";
        if (qEnvironmentVariableIsSet(envName.toLatin1().data()))
        {
            env = qEnvironmentVariable(envName.toLatin1().data());
            found = i;
            break;
        }
    }
    if (version) *version = found;
    if (found == -1)
    {
        if (executable) executable->clear();
        if (reason)
            *reason = QString("ANSYS not found: none of ANSYS%1_DIR .. ANSYS%2_DIR is set")
                          .arg(ANS_HI_VER).arg(ANS_LOW_VER);
        return false;
    }

    QString exe = env + QString(QDir::separator()) + "bin" + QString(QDir::separator());
    exe += ansysSysDir();
    exe += QString(QDir::separator()) + "ansys" + QString::number(found);
    #if (defined (_WIN32) || defined (_WIN64))
        exe += ".exe";
    #endif
    if (executable) *executable = exe;

    const QFileInfo info(exe);
    if (!info.isFile() || !info.isExecutable())
    {
        if (reason)
            *reason = QString("ANSYS executable not found: %1 (from ANSYS%2_DIR)").arg(exe).arg(found);
        return false;
    }
    return true;
}

void ansysWrapper::findPathVersion()
{
    // No ANSYS used to be std::terminate() here, from inside the solver worker.
    // Now the wrapper is left without a path and run() refuses; the callers
    // check locateAnsys() before they start a solve at all.
    QString reason;
    locateAnsys(&m_pathToAns, &m_ansVersion, &reason);
    if (m_ansVersion == -1)
    {
        qCritical().noquote() << reason;
        return;
    }
    qDebug() << "Ansys is found";
    qDebug() << "\tAnsys version: " << m_ansVersion << "\n" <<
        "\tAnsys path: " << m_pathToAns;
}

int ansysWrapper::kp(double x, double y)
{
    m_apdl += QString::asprintf("k, %d, %g, %g\n", m_kpid, x, y);
    return m_kpid++;
}

int ansysWrapper::spline(std::vector<int> kps, int left_boundary, int right_boundary)
{
    if (kps.size() < 2) return -1;

    m_apdl += QString::asprintf("FLST,3,%zu,3\n", kps.size());

    for (size_t i = 0; i < kps.size(); i++)
    {
        m_apdl += QString::asprintf("FITEM,3,%d\n", kps[i]);
    }

    QString lbstr, rbstr;
    switch (left_boundary)
    {
    default:
    case 0: lbstr = ",,,";     break;
    case 1: lbstr = "-1,0,0,"; break;
    case 2: lbstr = "0,1,0,";  break;
    }

    switch (right_boundary)
    {
    default:
    case 0: rbstr = ",,,";    break;
    case 1: rbstr = "1,0,0,"; break;
    case 2: rbstr = "0,1,0,"; break;
    }

    //m_apdl += "BSPLIN, ALL,,,,,," + lbstr + rbstr +  "\n";
    m_apdl += "BSPLIN, ,P51X,,,,," + lbstr + rbstr +  "\n";
    //   m_apdl += "ALLSEL,ALL\n";
    return 1;
}

int ansysWrapper::spline(std::vector<double> x, std::vector<double> y, int left_boundary, int right_boundary)
{
    std::vector<int> kps;

    for (size_t i = 0; i < x.size(); i++)
    {
        kps.push_back(this->kp(x[i], y[i]));
    }

    this->spline(kps, left_boundary, right_boundary);
    return 1;
}

void ansysWrapper::setMaterial(double E, double nu, double rho = 0)
{
    m_apdl += "MPTEMP,,,,,,,,\n";
    m_apdl += "MPTEMP,1,0\n";
    m_apdl += QString::asprintf("MPDATA,EX,1,,%g \nMPDATA,PRXY,1,,%g \nMPDATA,DENS,1,,%g \n", E, nu, rho);
    m_maxC11 = std::max(m_maxC11, E);   // stiffness scale for the weak springs

}

void ansysWrapper::setAnisoMaterial(double c11, double c12, double c13, double c22, double c23, double c33, double c44, double c55, double c66)
{
    // Orthotropic special case of the general form below, kept as its own entry
    // point because every single-material caller uses it.
    double C[6][6] = {{0}};
    C[0][0] = c11; C[0][1] = C[1][0] = c12; C[0][2] = C[2][0] = c13;
    C[1][1] = c22; C[1][2] = C[2][1] = c23; C[2][2] = c33;
    C[3][3] = c44; C[4][4] = c55; C[5][5] = c66;
    setAnisoMaterial(1, C);
}

// General anisotropic material `matId`, from a full symmetric Voigt 6x6
// (order 11,22,33,23,13,12) in Pa.
//
// TB,ANEL with 21 constants takes the upper triangle written row by row:
//   D11 D12 D13 D14 D15 D16  D22 D23 D24 D25 D26  D33 D34 D35 D36
//   D44 D45 D46  D55 D56  D66
// which is the slot layout the previous hardcoded version emitted -- confirmed
// against a real solve: an isotropic material fed through here comes back with
// its own E, which it could not if the constants landed in the wrong slots
// (the ANSYS-documented column-wise order would put 0 in D33 and the material
// would be singular).
//
// The shear BLOCK still has to be permuted. ANSYS orders the shear components
// (xy, yz, xz), while Voigt -- and therefore this matrix, the material
// database and the FFT solver -- orders them (yz, xz, xy). Writing Voigt
// straight through put a transversely isotropic fiber's in-plane shear modulus
// into Gxz instead of Gxy. It went unnoticed for as long as it did because a
// cubic material has all three shear moduli equal and no normal-shear
// coupling, which makes the permutation invisible.
void ansysWrapper::setAnisoMaterial(int matId, const double C[6][6])
{
    m_maxC11 = std::max(m_maxC11, C[0][0]);   // stiffness scale for the weak springs

    QString block;
    QTextStream s(&block);
    s << "\n!*\nTB,ANEL," << matId << ",1,21,0\nTBTEMP,0\n";

    // ANSYS slot -> Voigt index: 3(xy) <- 5(12), 4(yz) <- 3(23), 5(xz) <- 4(13).
    static const int A2V[6] = { 0, 1, 2, 5, 3, 4 };

    // Flatten the upper triangle in the order above, then emit six per line.
    double d[21];
    int n = 0;
    for (int i = 0; i < 6; ++i)
        for (int j = i; j < 6; ++j)
            d[n++] = C[A2V[i]][A2V[j]];

    for (int k = 0; k < 21; k += 6) {
        s << "TBDATA,";
        for (int c = 0; c < 6 && k + c < 21; ++c)
            s << ", " << QString::number(d[k + c], 'g', 10);
        s << "\n";
    }

    m_apdl += block;
}

void ansysWrapper::setSectionASEC(double area, double Ix, double r_out)
{
    m_apdl += "SECTYPE,   1, BEAM, ASEC, , 0 \n";
    m_apdl += "SECOFFSET, CENT \n";
    m_apdl += QString::asprintf("SECDATA, %g, %g, 0, %g, 0,  %g, 0, 0, 0, 0, %g, %g  \n", area, Ix, Ix, Ix*2, r_out, r_out);
}

void ansysWrapper::setSectionCTUBE(double r_Out, double r_In)
{
    m_apdl += "SECTYPE,   1, BEAM, CTUBE, , 0  \n";
    m_apdl += "SECOFFSET, CENT \n";
    m_apdl += QString::asprintf("SECDATA, %g, %g, 20  \n", r_In, r_Out);
}

void ansysWrapper::setAccelGlobal(double gx, double gy, double gz)
{
    m_apdl += QString::asprintf("ACEL, %g, %g, %g \n", gx, gy, gz);
}

void ansysWrapper::DKAll(int kp_num)
{
    m_apdl += QString::asprintf("DK, %d, , , ,0, ALL \n", kp_num);
}

void ansysWrapper::setLDiv(int ndiv)
{
    m_apdl += QString::asprintf("LESIZE, ALL, , , %d, , , , ,1   \n", ndiv);
}

QString ansysWrapper::mergeVector(QString prefix, std::vector<double> vec)
{
    QString retVal;
    const size_t vec_div_size = 6;
    for (size_t i = 0; i < vec.size(); i += vec_div_size)
    {
        QString data = prefix;
        for (size_t j = i; j < i + vec_div_size && j < vec.size(); j++)
        {
            data += ", " + QString::number(vec[j]);
        }
        retVal += data + "\n";
    }
    return retVal;
}

void ansysWrapper::setSeismicSpectrum(std::vector<double> freq, std::vector<double> ax, std::vector<double> ay, std::vector<double> az)
{
    if (!freq.size()) return;

    //m_apdl += "FINISH  \n/SOLU   \nANTYPE,MODAL \nMODOPT,LANB,10 \nMXPAND,ALL,0,400,YES \nSOLVE \nFINISH \n/SOLU  \n";

    m_apdl += "FINISH \n";
    m_apdl += "/SOLU \n";
    m_apdl += "ANTYPE,MODAL \n";
    m_apdl += "MODOPT,LANB,100 \n";
    m_apdl += "MXPAND,ALL,0,400,YES \n";
    m_apdl += "SOLVE \n";
    m_apdl += "FINISH \n";
    m_apdl += "/SOLU  \n";
    m_apdl += "\n";
    m_apdl += "\n";
    m_apdl += "\n";

    m_apdl +="antype,spectr \nspopt, sprs, 10, 1, 0\n";


    m_apdl += "SED,1,0,0 \nSVTYPE,2\n"; // X - direction
    m_apdl += mergeVector("freq",freq);
    m_apdl += mergeVector("sv,",ax);
    m_apdl +="srss,0.0,disp \nsolve\nfreq \n";

    m_apdl += "SED,0,1,0 \n SVTYPE,2\n"; // Y - direction
    m_apdl += mergeVector("freq",freq);
    m_apdl += mergeVector("sv,",ay);
    m_apdl +="srss,0.0,disp \nsolve \nfreq\n";

    m_apdl += "SED,0,0,1 \nSVTYPE,2\n"; // Z - direction
    m_apdl += mergeVector("freq",freq);
    m_apdl += mergeVector("sv,",az);
    m_apdl +="srss,0.0,disp \nsolve \nfreq\n";


    m_apdl +="FINISH \n/POST1\n";
    m_apdl +="/POST1\n";
    m_apdl +="SAVE\n";

    m_apdl +="/INPUT,'" + m_jobName + "','mcom'\n";
    m_apdl +="LCDEF,88,,,\n";
    m_apdl +="LCWRITE,88,,,\n";

    m_apdl +="LCZERO\n";
    m_apdl +="LCDEF,99,,,\n";
    m_apdl +="LCASE,88,\n";
    m_apdl +="LCOPER,ADD,77,,,\n";
    m_apdl +="LCWRITE,99,,,\n";

    m_apdl +="*ABBR, STAT_NUE, LCASE, 77\n";
    m_apdl +="*ABBR, SEIS_MRZ, LCASE, 88\n";
    m_apdl +="*ABBR, MRZ_NUE, LCASE, 99\n";

    m_apdl +="SAVE\n";

    QString apdl = R"(
SET,FIRST
*get,fr1,active,0,set,freq
SET,next
*get,fr2,active,0,set,freq
SET,next
*get,fr3,active,0,set,freq
eplot
lcase,77

/SHRINK,0
/ESHAPE,1.0
/EFACET,1
/RATIO,1,1,1
/CFORMAT,32,0
/REPLOT

/SHOW,JPEG,,0
/SHRINK,0
/ESHAPE,1.0
/EFACET,1
/RATIO,1,1,1
/CFORMAT,32,0
/REPLOT
PLESOL, S,EQV, 0,1.0
*GET, static_stress, PLNSOL, 0, MAX
/SHOW,CLOSE

/SHOW,JPEG,,0
PLNSOL, U, SUM, 0,1.0
*GET, static_displ, PLNSOL, 0, MAX
/SHOW,CLOSE

lcase,88

/SHOW,JPEG,,0
/SHRINK,0
/ESHAPE,1.0
/EFACET,1
/RATIO,1,1,1
/CFORMAT,32,0
/REPLOT
PLESOL, S,EQV, 0,1.0
*GET, seism_stress, PLNSOL, 0, MAX
/SHOW,CLOSE

/SHOW,JPEG,,0
PLNSOL, U, SUM, 0,1.0
*GET, seism_displ, PLNSOL, 0, MAX
/SHOW,CLOSE

lcase, 99

/SHOW,JPEG,,0
/SHRINK,0
/ESHAPE,1.0
/EFACET,1
/RATIO,1,1,1
/CFORMAT,32,0
/REPLOT
PLESOL, S,EQV, 0,1.0
*GET, static_seism_stress, PLNSOL, 0, MAX
/SHOW,CLOSE

/SHOW,JPEG,,0
PLNSOL, U, SUM, 0,1.0
*GET, static_seism_displ, PLNSOL, 0, MAX
/SHOW,CLOSE

*CFOPEN, result, csv, , APPEND
*VWRITE, fr1, fr2, fr3, static_displ, seism_displ, static_seism_displ, static_stress, seism_stress, static_seism_stress
%G;%G;%G;%G;%G;%G;%G;%G;%G

*CFCLOS
               )";

    m_apdl += apdl;

}

void ansysWrapper::setElem(bool linear)
{
    if (linear)
        m_apdl += "ET,1,BEAM188 \n";
    else
        m_apdl += "ET,1,BEAM189 \n";

    m_apdl +="KEYOPT,1,1,1 \n";
}

void ansysWrapper::setElemByNum(int num)
{
    m_apdl += "ET,1," + QString::number(num) + "\n";
}

void ansysWrapper::mesh()
{
    m_apdl += "LMESH,       ALL \n";
}

QString ansysWrapper::getAnsExec()
{
    return m_pathToAns;
}

void ansysWrapper::setAnsExec(QString exec)
{
    m_pathToAns = exec;
}

QString ansysWrapper::getJobName()
{
    return m_jobName;
}

void ansysWrapper::setJobName(QString jobName)
{
    m_jobName = jobName;
    this->defaultArgs();
}

QString ansysWrapper::getProjectPath()
{
    return m_projectPath;
}

void ansysWrapper::setProjectPath(QString path)
{
    m_projectPath = path;
    this->defaultArgs();
}

void ansysWrapper::clear()
{
    m_apdl = "/prep7 \n";
    m_kpid = 1;
}

void ansysWrapper::solve()
{
    m_apdl += "FINISH\n";
    m_apdl += "/SOL\n";
    m_apdl += "SOLVE\n";
    m_apdl += "SAVE\n";
    m_apdl += "FINISH\n";
    m_apdl += "/POST1\n";
    m_apdl += "\n";
    m_apdl += "\n";
}
void ansysWrapper::solveLS(int start, int end)
{
    m_apdl += "FINISH\n";
    m_apdl += "/SOL\n";
    m_apdl += "LSSOLVE," +QString::number(start) + "," +QString::number(end) + ",";
    m_apdl += "SAVE\n";
    m_apdl += "FINISH\n";
    m_apdl += "/POST1\n";
    m_apdl += "\n";
    m_apdl += "\n";
}

//LSSOLVE,1,3,1,
void ansysWrapper::setNP(int np)
{
    m_np = np;
    defaultArgs();
}

/**
 * @brief Generates uniformly distributed random orientations (Euler angles).
 *
 * This function generates uniformly distributed random orientations in SO(3)
 * using the method of sampling uniformly distributed quaternions. It then
 * converts the quaternion to Bunge ZXZ Euler angles (phi1, Phi, phi2).
 *
 * @param angl Pointer to a double array of size 3 where the calculated
 * Euler angles (phi1, Phi, phi2) in radians will be stored.
 * @param in_deg If true, converts the output angles to degrees.
 * @param epsilon Tolerance for checking singularity conditions (gimbal lock).
 */
void ansysWrapper::generate_random_angles(double *angl, bool in_deg, double epsilon)
{
    if (!angl) return;

    static std::mt19937 re(this->seed);
    std::normal_distribution<double> norm_dist(0.0, 1.0);

    double q0 = norm_dist(re); // w
    double q1 = norm_dist(re); // x
    double q2 = norm_dist(re); // y
    double q3 = norm_dist(re); // z

    double norm = std::sqrt(q0*q0 + q1*q1 + q2*q2 + q3*q3);
    if (norm < epsilon) {
        angl[0] = 0.0; angl[1] = 0.0; angl[2] = 0.0;
        return;
    }
    double w = q0 / norm;
    double x = q1 / norm;
    double y = q2 / norm;
    double z = q3 / norm;

    //2(xy - wz)
    double m12 = 2.0 * (x * y - w * z);

    // 1 - 2(x^2 + z^2)
    double m22 = 1.0 - 2.0 * (x * x + z * z);

    // 2(yz + wx)
    double m32 = 2.0 * (y * z + w * x);

    // 2(xz - wy)
    double m31 = 2.0 * (x * z - w * y);

    // 1 - 2(x^2 + y^2)
    double m33 = 1.0 - 2.0 * (x * x + y * y);

    //(Sequence 3,1,2 = ZXY)
    double theta1, theta2, theta3;

    if (m32 > 1.0) m32 = 1.0;
    if (m32 < -1.0) m32 = -1.0;

    // tan^-1( -m12 / m22 )
    // atan2(Y, X) = tan^-1(Y/X)
    theta1 = std::atan2(-m12, m22);

    // tan^-1( m32 / sqrt(1 - m32^2) )
    double cos_theta2 = std::sqrt(1.0 - m32 * m32);

    if (cos_theta2 < epsilon)
    {
        // Gimbal Lock: X rotated by 90 degrees.
        theta2 = (m32 > 0) ? (M_PI / 2.0) : (-M_PI / 2.0);

        theta1 = 0.0;

        // Alternative formula for Y in the lock:
        // m31 = sin(th2)*sin(th3) -> +/- sin(th3)
        // m33 = 0
        // It is more reliable using a quaternion: Y = 2 * atan2(x, w) * sign
        double sign = (m32 > 0) ? 1.0 : -1.0;
        theta3 = sign * 2.0 * std::atan2(x, w);
    }
    else
    {
        theta2 = std::atan2(m32, cos_theta2);

        //tan^-1( -m31 / m33 )
        theta3 = std::atan2(-m31, m33);
    }

    //THXY (Z), THYZ (X), THZX (Y)
    angl[0] = theta1; // Z
    angl[1] = theta2; // X
    angl[2] = theta3; // Y

    if (in_deg)
    {
        double rad_to_deg = 180.0 / M_PI;
        angl[0] *= rad_to_deg;
        angl[1] *= rad_to_deg;
        angl[2] *= rad_to_deg;
    }
}

bool ansysWrapper::load_loadstep(int num)
{
    const int num_columns = 19;   // ID;X;Y;Z;UX;UY;UZ;SX;SY;SZ;SXY;SYZ;SXZ;EpsX;EpsY;EpsZ;EpsXY;EpsYZ;EpsXZ (raw CSV)
    // SEQV/USUM/EpsEQV (tensor_components indices 19-21) aren't in the CSV --
    // they're derived per node below and appended so getValByCoord()/
    // scaleValue01() can address them like any other column instead of
    // reading out of bounds.
    const int total_columns = EpsEQV + 1; // 22
    QString path_to_file = tempDir.filePath(QString("ls_")+QString::number(num)+".csv");

    // A failed read leaves no table behind: the callers index the averages
    // (SX..SXZ), and an empty or stale table there read out of bounds - ANSYS
    // ending with 0 / 8 but writing no results crashed calculateElasticProperties().
    this->loadstep_results.clear();
    this->loadstep_results_avg.clear();
    this->loadstep_results_max.clear();
    this->loadstep_results_min.clear();

    QFile file(path_to_file);
    if (!file.exists() || file.size() == 0)
    {
        qCritical() << "ANSYS results missing or empty:" << path_to_file;
        return false;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qCritical() << "Can not open file to read results. Path to file: " << path_to_file;
        return false;
    }
    int i = 0;
    QByteArray parts[num_columns]; // ID;X;Y;Z;UX;UY;UZ;SX;SY;SZ;SXY;SYZ;SXZ;EpsX;EpsY;EpsZ;EpsXY;EpsYZ;EpsXZ

    this->loadstep_results.clear();

    while (!file.atEnd()) {
        i++;
        QByteArray line = file.readLine();
        if (i == 1) //skip header line
            continue;

        this->loadstep_results.push_back(std::vector<float>(total_columns, 0.0f));
        for (int j = 0; j < num_columns; j++)
        {
            parts[j] = line.sliced(j*17, 16).trimmed();
            this->loadstep_results[i-2][j] = parts[j].toFloat();
        }
    }
    file.close();

    // Derive SEQV/USUM/EpsEQV for every node from the columns just read.
    for (auto& row : this->loadstep_results)
    {
        const double s[6] = {row[SX], row[SY], row[SZ], row[SXY], row[SYZ], row[SXZ]};
        const double e[6] = {row[EpsX], row[EpsY], row[EpsZ], row[EpsXY], row[EpsYZ], row[EpsXZ]};
        row[SEQV]   = float(vonMisesPipeline(s));
        row[USUM]   = float(std::sqrt(double(row[UX])*row[UX] + double(row[UY])*row[UY] + double(row[UZ])*row[UZ]));
        row[EpsEQV] = float(eqvStrainPipeline(e));
    }

    if (this->loadstep_results.empty())
    {
        qCritical() << "ANSYS results have no data rows:" << path_to_file;
        return false;
    }

    this->loadstep_results_avg.clear();
    this->loadstep_results_avg.resize(total_columns);

    this->loadstep_results_max.clear();
    this->loadstep_results_max.resize(total_columns);
    std::fill(this->loadstep_results_max.begin(), this->loadstep_results_max.end(), -FLT_MAX);

    this->loadstep_results_min.clear();
    this->loadstep_results_min.resize(total_columns);
    std::fill(this->loadstep_results_min.begin(), this->loadstep_results_min.end(), FLT_MAX);

    this->result_nodes.clear();

    double total_weight = 0.0;
    int valid_count = 0;

    for (size_t i = 0; i < this->loadstep_results.size(); i++)
    {
        valid_count++;

        // Retrieve the node ID and its weight (number of elements).
        int node_id = static_cast<int>(this->loadstep_results[i][0]);
        int weight = this->m_node_weights.value(node_id, 1);

        total_weight += weight;
        for (int j = 0; j < total_columns; j++)
        {
            // Weighted averaging
            this->loadstep_results_avg[j] += (this->loadstep_results[i][j] * weight);
            this->loadstep_results_min[j] = std::min(this->loadstep_results_min[j], this->loadstep_results[i][j]);
            this->loadstep_results_max[j] = std::max(this->loadstep_results_max[j], this->loadstep_results[i][j]);
        }
        n3d::node3d key;
        key.data[0] = this->loadstep_results[i][X];
        key.data[1] = this->loadstep_results[i][Y];
        key.data[2] = this->loadstep_results[i][Z];
        int line_id = i;
        this->result_nodes.insert(key, line_id);
    }
    indexResultRows();

    if (total_weight <= 0.0)
    {
        qCritical() << "load_loadstep: total_weight <= 0! Check the filtering or the CSV file.";
        return false;
    }

    for (int j = 0; j < total_columns; j++)
    {
        this->loadstep_results_avg[j] /= total_weight;
    }

    // The node-weighted average above uses ANSYS's *nodally extrapolated and
    // averaged* S/EPTO, which is a biased proxy for the true RVE volume
    // average (confirmed via direct displacement-jump verification: the BC
    // is exact, but this metric read 23% low under periodic BC). Every
    // element here has identical volume (uniform voxel grid), so a plain
    // arithmetic mean of the *per-element* (ETABLE) S/EPTO values -- written
    // by saveAll() alongside the nodal table -- is an exact volume average.
    // Overwrite just the SX..EpsXZ macroscopic averages with that; leave the
    // nodal table (loadstep_results / result_nodes) untouched since the
    // per-vertex 3D visualization still needs it.
    {
        const int nElemCols = 12; // SX,SY,SZ,SXY,SYZ,SXZ,EpsX,EpsY,EpsZ,EpsXY,EpsYZ,EpsXZ
        QString elemPath = tempDir.filePath(QString("lse_") + QString::number(num) + ".csv");
        QFile elemFile(elemPath);
        if (elemFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            std::vector<double> elemSum(nElemCols, 0.0);
            int elemCount = 0;
            int li = 0;
            while (!elemFile.atEnd()) {
                ++li;
                QByteArray line = elemFile.readLine();
                if (li == 1) continue; // header
                if (line.trimmed().isEmpty()) continue;
                for (int j = 0; j < nElemCols; ++j)
                    elemSum[j] += line.sliced(j * 17, 16).trimmed().toDouble();
                ++elemCount;
            }
            elemFile.close();
            if (elemCount > 0) {
                for (int j = 0; j < nElemCols; ++j)
                    this->loadstep_results_avg[SX + j] = float(elemSum[j] / elemCount);
                qDebug() << "[load_loadstep] [DEBUG] element-averaged SX..EpsXZ from" << elemCount
                         << "elements (replaces node-weighted average for the macroscopic avg).";
            } else {
                qWarning() << "[load_loadstep] element results file was empty, keeping node-weighted average:" << elemPath;
            }
        } else {
            qWarning() << "[load_loadstep] could not open element results file, keeping node-weighted average:" << elemPath;
        }
    }

    auto &avg = this->loadstep_results_avg;
    // auto &max = this->loadstep_results_max;
    // auto &min = this->loadstep_results_min;
    auto &load = this->eps_as_loading[num - 1];
    qDebug() << QString("------ LS NUM %1 ------- ").arg(num);
    qDebug() << "Total nodes:" << (int)this->loadstep_results.size()
             << "| Valid (solid) nodes:" << valid_count
             << "| Excluded (void):" << ((int)this->loadstep_results.size() - valid_count);
    qDebug() << "AVG S tensor: ";
    qDebug() << "  "<< avg[SX]  << avg[SXY] << avg[SXZ];
    qDebug() << "  "<< avg[SXY] << avg[SY]  << avg[SYZ];
    qDebug() << "  "<< avg[SXZ] << avg[SYZ] << avg[SZ] << "\n";


    qDebug() << "AVG EPS tensor: ";
    qDebug() << "  "<< avg[EpsX]  << avg[EpsXY] << avg[EpsXZ];
    qDebug() << "  "<< avg[EpsXY] << avg[EpsY]  << avg[EpsYZ];
    qDebug() << "  "<< avg[EpsXZ] << avg[EpsYZ] << avg[EpsZ] << "\n";


    qDebug() << "AVG EPS Load tensor: ";
    qDebug() << "  "<< load[0] << load[3] << load[5];
    qDebug() << "  "<< load[3] << load[1] << load[4];
    qDebug() << "  "<< load[5] << load[4] << load[2] << "\n";


    auto eps_err = [](float e1, float e2) { return std::round(e2 ? (e2 - e1) / e2 * 10000 : 0) / 100; };
    qDebug() << "AVG EPS Error tensor, %: ";
    qDebug() << "  "<< eps_err(avg[EpsX],    load[0]) << eps_err(avg[EpsXY]/2, load[3]) << eps_err(avg[EpsXZ]/2, load[5]);
    qDebug() << "  "<< eps_err(avg[EpsXY]/2, load[3]) << eps_err(avg[EpsY],    load[1]) << eps_err(avg[EpsYZ]/2, load[4]);
    qDebug() << "  "<< eps_err(avg[EpsXZ]/2, load[5]) << eps_err(avg[EpsYZ]/2, load[4]) << eps_err(avg[EpsZ],    load[2]) << "\n";

    // qDebug() << "MAX S tensor: ";
    // qDebug() << "  "<< max[SX]  << max[SXY] << max[SXZ];
    // qDebug() << "  "<< max[SXY] << max[SY]  << max[SYZ];
    // qDebug() << "  "<< max[SXZ] << max[SYZ] << max[SZ];
    // qDebug() << "\n";
    // qDebug() << "MIN S tensor: ";
    // qDebug() << "  "<< min[SX]  << min[SXY] << min[SXZ];
    // qDebug() << "  "<< min[SXY] << min[SY]  << min[SYZ];
    // qDebug() << "  "<< min[SXZ] << min[SYZ] << min[SZ];
    // qDebug() << "\n";
    return true;
}

float ansysWrapper::scaleValue01(float val, int component)
{
    auto &maxVal = this->loadstep_results_max;
    auto &minVal = this->loadstep_results_min;
    if (component < 0 || component >= static_cast<int>(maxVal.size()) || component >= static_cast<int>(minVal.size()))
        return 1.0f;

    float range = maxVal[component] - minVal[component];
    if (std::fabs(range) > 1e-12f)
    {
        return (val - minVal[component]) / range;
    }

    return 1.0f; // return 1 for case max == min
}

float ansysWrapper::getValByCoord(float x, float y, float z, int component)
{
    n3d::node3d key;
    key.data[0] = x;
    key.data[1] = y;
    key.data[2] = z;

    return getValByCoord(key, component);
}

float ansysWrapper::getValByCoord(n3d::node3d &key, int component)
{
    auto it = this->result_nodes.constFind(key);
    if (it != this->result_nodes.constEnd())
    {
        int line_id = it.value();
        if (line_id >= 0 && line_id < static_cast<int>(this->loadstep_results.size())) {
            const auto& row = this->loadstep_results[line_id];
            if (component >= 0 && component < static_cast<int>(row.size())) {
                return row[component];
            }
        }
    }
    return 0.0f;
}

void ansysWrapper::createResultNodesHash()
{
    this->result_nodes.clear();
    for (size_t i = 0; i < this->loadstep_results.size(); i++)
    {
        n3d::node3d key;
        key.data[0] = this->loadstep_results[i][X];
        key.data[1] = this->loadstep_results[i][Y];
        key.data[2] = this->loadstep_results[i][Z];
        this->result_nodes.insert(key, static_cast<int>(i));
    }
}

void ansysWrapper::indexResultRows()
{
    m_rowOfNode.clear();
    if (m_connectivity != FemConnectivity::Face) return;
    m_rowOfNode.assign(m_faceMesh.nodePos.size(), -1);
    for (size_t i = 0; i < loadstep_results.size(); ++i) {
        const int node = int(loadstep_results[i][ID]) - 1;
        if (node >= 0 && node < int(m_rowOfNode.size())) m_rowOfNode[size_t(node)] = int(i);
    }
}

bool ansysWrapper::restoreFaceMesh(int32_t*** voxels, int n)
{
    feconn::FaceMesh mesh = feconn::buildFaceMesh(voxels, n);
    bool fits = !mesh.nodePos.empty() && !loadstep_results.empty();
    for (size_t i = 0; fits && i < loadstep_results.size(); ++i) {
        const auto& row = loadstep_results[i];
        const int node = row.size() > size_t(Z) ? int(row[ID]) - 1 : -1;
        if (node == int(mesh.nodePos.size())) continue;   // ground node of the weak springs
        fits = node >= 0 && node < int(mesh.nodePos.size())
               && row[X] == float(mesh.nodePos[size_t(node)][0])
               && row[Y] == float(mesh.nodePos[size_t(node)][1])
               && row[Z] == float(mesh.nodePos[size_t(node)][2]);
    }
    if (!fits) {
        qWarning() << "The stored nodal results do not match the mesh rebuilt from the voxels ("
                   << loadstep_results.size() << "rows," << mesh.nodePos.size()
                   << "nodes): values are looked up by coordinate";
        return false;
    }
    m_connectivity = FemConnectivity::Face;
    m_faceMesh = std::move(mesh);
    indexResultRows();
    return true;
}

float ansysWrapper::getValAtCorner(int x, int y, int z, int cx, int cy, int cz, int component)
{
    if (m_connectivity != FemConnectivity::Face)
        return getValByCoord(float(x + cx), float(y + cy), float(z + cz), component);
    const int node = m_faceMesh.nodeAt(x, y, z, cx, cy, cz);
    if (node < 0 || node >= int(m_rowOfNode.size()) || m_rowOfNode[size_t(node)] < 0) return 0.0f;
    const auto& row = loadstep_results[size_t(m_rowOfNode[size_t(node)])];
    return component >= 0 && component < int(row.size()) ? row[size_t(component)] : 0.0f;
}

std::array<int, 3> ansysWrapper::voxelOfRow(size_t row, int n) const
{
    const auto& r = loadstep_results[row];
    const std::array<int, 3> v = { std::clamp(int(r[X]), 0, n - 1), std::clamp(int(r[Y]), 0, n - 1),
                                   std::clamp(int(r[Z]), 0, n - 1) };
    if (m_connectivity != FemConnectivity::Face) return v;
    const int node = int(r[ID]) - 1;
    if (node < 0 || node >= int(m_faceMesh.elementOfNode.size())
        || m_faceMesh.nodeAt(v[0], v[1], v[2], 0, 0, 0) == node)
        return v;
    return m_faceMesh.voxelPos(m_faceMesh.voxelOfElement[size_t(m_faceMesh.elementOfNode[size_t(node)])]);
}

ansysWrapper::ElasticProperties ansysWrapper::calculateElasticProperties()
{
    ElasticProperties res{};
    res.isValid = false;

    int numSteps = this->eps_as_loading.size();
    if (numSteps < 1) return res;

    // Formation of a system of normal equations (A^T * A * x = A^T * b)
    // We are looking for 21 components of the S matrix.
    // Equation: Eps = S * Sigma
    double ATA[21][21] = {0};
    double ATb[21] = {0};

    for (int k = 0; k < numSteps; ++k) {
        // Let's make sure that the data is loaded for the step k+1
        if (!this->load_loadstep(k + 1) || (int)this->loadstep_results_avg.size() <= SXZ) {
            qCritical() << "Elastic properties: no results for load step" << (k + 1);
            return res;
        }
        auto& avg = this->loadstep_results_avg;     // Stresses (Sigma) - these are our ‘coefficients’
        auto& load = this->eps_as_loading[k];       // Deformations (Eps) - these are our ‘values’

        LoadStepData stepData;
        stepData.results = this->loadstep_results;
        stepData.results_avg = this->loadstep_results_avg;
        stepData.results_max = this->loadstep_results_max;
        stepData.results_min = this->loadstep_results_min;
        stepData.eps_as_loading.assign(load.begin(), load.end());
        res.load_steps.push_back(std::move(stepData));

        double sigma[6] = {
            avg[SX]  * m_solid_fraction,
            avg[SY]  * m_solid_fraction,
            avg[SZ]  * m_solid_fraction,
            avg[SXY] * m_solid_fraction,
            avg[SYZ] * m_solid_fraction,
            avg[SXZ] * m_solid_fraction
        };

        double eps[6] = {
            (double)load[0],
            (double)load[1],
            (double)load[2],
            2 * (double)load[3],   // tensor shear -> engineering gamma = 2*eps
            2 * (double)load[4],
            2 * (double)load[5]
        };

        // We construct a row of the design matrix for each of the 6 tensor equations.
        for (int row = 0; row < 6; ++row) {
            // In this line, non-zero elements are located where the indices correspond to S_MAP[row][col]
            double A_row[21] = {0};
            for (int col = 0; col < 6; ++col) {
                int param_idx = S_MAP[row][col];
                A_row[param_idx] = sigma[col];
            }

            // We are accumulating funds for the MNC
            for (int i = 0; i < 21; ++i) {
                for (int j = 0; j < 21; ++j) {
                    ATA[i][j] += A_row[i] * A_row[j];
                }
                ATb[i] += A_row[i] * eps[row];
            }
        }
    }

    // System solution
    double x[21] = {0};
    if (!solveSystem21x21(ATA, ATb, x)) {
        qCritical() << "Matrix calculation failed: Singular matrix in Least Squares.";
        return res;
    }

    // Filling in the S matrix
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) {
            res.S[i][j] = x[S_MAP[i][j]];
        }
    }

    // Inversion S -> C
    if (!invert6x6(res.S, res.C)) {
        qCritical() << "Matrix calculation failed: Cannot invert S matrix.";
        return res;
    }

    // Calculation of P (Poisson's ratios)
    // P_matrix[i, :] *= -modulus (where modulus = 1/S_diag)
    for (int i = 0; i < 6; ++i) {
        double diag = res.S[i][i];
        double modulus_inv = (std::abs(diag) > 1e-20) ? (1.0 / diag) : 0.0;
        for (int j = 0; j < 6; ++j) {
            res.P[i][j] = -res.S[i][j] * modulus_inv;
        }
    }

    res.isValid = true;
    res.local_cs = this->local_cs;
    return res;
}

// Solving a system of linear equations using Gauss's method with selection of the principal element
bool ansysWrapper::solveSystem21x21(double A[21][21], double b[21], double x[21]) {
    const int N = 21;
    double M[N][N + 1];

    // Copy to the extended matrix
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < N; ++j) M[i][j] = A[i][j];
        M[i][N] = b[i];
    }

    // Straight run
    for (int i = 0; i < N; ++i) {
        int pivot = i;
        for (int j = i + 1; j < N; ++j) {
            if (std::abs(M[j][i]) > std::abs(M[pivot][i])) pivot = j;
        }
        // Swap rows
        for (int k = 0; k <= N; ++k) std::swap(M[i][k], M[pivot][k]);

        if (std::abs(M[i][i]) < 1e-18) return false; // Singular matrix

        for (int j = i + 1; j < N; ++j) {
            double factor = M[j][i] / M[i][i];
            for (int k = i; k <= N; ++k) M[j][k] -= factor * M[i][k];
        }
    }

    // Reverse gear
    for (int i = N - 1; i >= 0; --i) {
        double sum = 0;
        for (int j = i + 1; j < N; ++j) sum += M[i][j] * x[j];
        x[i] = (M[i][N] - sum) / M[i][i];
    }
    return true;
}

// Inversion of a 6x6 matrix using the Gauss-Jordan method
bool ansysWrapper::invert6x6(const double A[6][6], double inv[6][6]) {
    double temp[6][12];

    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) {
            temp[i][j] = A[i][j];
            temp[i][j + 6] = (i == j) ? 1.0 : 0.0;
        }
    }

    for (int i = 0; i < 6; ++i) {
        double pivot = temp[i][i];
        if (std::abs(pivot) < 1e-18) return false;

        for (int j = 0; j < 12; ++j) temp[i][j] /= pivot;

        for (int k = 0; k < 6; ++k) {
            if (k != i) {
                double factor = temp[k][i];
                for (int j = 0; j < 12; ++j) temp[k][j] -= factor * temp[i][j];
            }
        }
    }

    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) inv[i][j] = temp[i][j + 6];
    }
    return true;
}


float ansysWrapper::calc_avg(QVector<float> &x)
{
    if (x.size() > 0)
        return std::accumulate(x.begin(), x.end(), 0.0f) / (float)x.size();

    qWarning() << "Zero sized vector in calc_avg()";
    return 0;
}

void ansysWrapper::saveAll()
{
    auto s = R"(

alls     !this selects everything, good place to start

!
set,first
*GET,numb_sets,ACTIVE,0,SET,NSET !get number of results sets

NSEL,S,S,EQV,,, ,0 !- Select nodes with results

*get,nummax,NODE,,num,max !Max Node id in selected nodes
*get,numnode,NODE,,count !Number of selected nodes
*dim,mask,array,nummax
*vget,mask(1),NODE,,NSEL !mask for selected nodes
*dim,nodal_data_full,array,nummax,18 !array for pressures of all 1-to-nummax nodes
*dim,nodal_data_comp,array,numnode,18 !array for pressures of ONLY selected nodes
*dim,nodeid_full,array,nummax !array for containing NODE ID
*dim,nodeid_comp,array,numnode !array for containing NODE ID for ONLY selected nodes
*vfill,nodeid_full,ramp,1,1 !array from 1-to-nummnode (1,2,3,....)
!
*do,i_set,1,numb_sets,1
    *GET,current_time,ACTIVE,0,SET,TIME
    !Retrieving DATA
    *vmask,mask(1)
    *vget,nodal_data_full(1,1),node,,LOC,X
    *vmask,mask(1)
    *vget,nodal_data_full(1,2),node,,LOC,Y
    *vmask,mask(1)
    *vget,nodal_data_full(1,3),node,,LOC,Z
    *vmask,mask(1)
    *vget,nodal_data_full(1,4),node,,U,X !*VGET,ParR,Entity,ENTNUM,Item1,IT1NUM,Item2,IT2NUM,KLOOP
    *vmask,mask(1)
    *vget,nodal_data_full(1,5),node,,U,Y
    *vmask,mask(1)
    *vget,nodal_data_full(1,6),node,,U,Z
    *vmask,mask(1)
    *vget,nodal_data_full(1,7),node,,S,X
    *vmask,mask(1)
    *vget,nodal_data_full(1,8),node,,S,Y
    *vmask,mask(1)
    *vget,nodal_data_full(1,9),node,,S,Z
    *vmask,mask(1)
    *vget,nodal_data_full(1,10),node,,S,XY
    *vmask,mask(1)
    *vget,nodal_data_full(1,11),node,,S,YZ
    *vmask,mask(1)
    *vget,nodal_data_full(1,12),node,,S,XZ

    *vmask,mask(1)
    *vget,nodal_data_full(1,13),node,,EPTO,X
    *vmask,mask(1)
    *vget,nodal_data_full(1,14),node,,EPTO,Y
    *vmask,mask(1)
    *vget,nodal_data_full(1,15),node,,EPTO,Z
    *vmask,mask(1)
    *vget,nodal_data_full(1,16),node,,EPTO,XY
    *vmask,mask(1)
    *vget,nodal_data_full(1,17),node,,EPTO,YZ
    *vmask,mask(1)
    *vget,nodal_data_full(1,18),node,,EPTO,XZ

!
!COMPRESSING ARRAYS TO ONLY SELECTED NODES for the coordinate locations and displacements:
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,1),COMP,nodal_data_full(1,1)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,2),COMP,nodal_data_full(1,2)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,3),COMP,nodal_data_full(1,3)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,4),COMP,nodal_data_full(1,4)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,5),COMP,nodal_data_full(1,5)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,6),COMP,nodal_data_full(1,6)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,7),COMP,nodal_data_full(1,7)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,8),COMP,nodal_data_full(1,8)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,9),COMP,nodal_data_full(1,9)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,10),COMP,nodal_data_full(1,10)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,11),COMP,nodal_data_full(1,11)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,12),COMP,nodal_data_full(1,12)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,13),COMP,nodal_data_full(1,13)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,14),COMP,nodal_data_full(1,14)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,15),COMP,nodal_data_full(1,15)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,16),COMP,nodal_data_full(1,16)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,17),COMP,nodal_data_full(1,17)
    *vmask,mask(1)
    *vfun,nodal_data_comp(1,18),COMP,nodal_data_full(1,18)
!
!GETTING THE SELECTED NODE ID LIST !only necessary if you also want to keep the node numbers
    *vmask,mask(1)
    *vfun,nodeid_comp(1),COMP,nodeid_full(1)
!
!WRITING TO A FILE: !set the file name as desired.  includes the time step in the file name as a variable

*cfopen,ls_%current_time%,csv

*vwrite,'ID','X','Y','Z','UX','UY','UZ','SX','SY','SZ','SXY','SYZ','SXZ','EpsX','EpsY','EpsZ','EpsXY','EpsYZ','EpsXZ'
%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C

*vwrite,nodeid_comp(1),nodal_data_comp(1,1),nodal_data_comp(1,2),nodal_data_comp(1,3),nodal_data_comp(1,4), nodal_data_comp(1,5), nodal_data_comp(1,6), nodal_data_comp(1,7), nodal_data_comp(1,8), nodal_data_comp(1,9), nodal_data_comp(1,10), nodal_data_comp(1,11), nodal_data_comp(1,12), nodal_data_comp(1,13),  nodal_data_comp(1,14), nodal_data_comp(1,15), nodal_data_comp(1,16), nodal_data_comp(1,17), nodal_data_comp(1,18)
(F16.0";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8)
*cfclos
!(18E16.8)
!%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8;%E16.8
!
set,next !read next set
*ENDDO !end loop
!
!DELETING USED VARIABLES
*del,nodal_data_full,nopr
*del,nodeid_full,nopr
*del,nodal_data_comp,nopr
*del,nodeid_comp,nopr
*del,mask,nopr
*del,nummax,nopr
*del,numnode,nopr
ALLS

                )";

    m_apdl += s;
}

void ansysWrapper::saveElementAverages()
{
    // Independent of saveAll()'s nodal extraction -- own result-set loop,
    // own ETABLE columns, own output file (lse_<time>.csv). Every element in
    // this mesh has identical volume (uniform voxel grid), so summing each
    // element's own (unmixed) S/EPTO and dividing by element count gives an
    // exact volume average, unlike saveAll()'s nodal table which is
    // extrapolated-and-averaged across neighboring elements (biased near the
    // RVE boundary, where nodes have fewer neighbors to average over).
    auto s = R"(

alls

! PowerGraphics (the default) makes ETABLE pull already nodally-averaged
! data back down to element level -- i.e. the SAME smoothed values as the
! nodal table, defeating the point. FULL graphics makes ETABLE use each
! element's own unaveraged Gauss-point data instead.
/GRAPHICS,FULL

set,first
*GET,numb_sets_e,ACTIVE,0,SET,NSET

*do,i_set_e,1,numb_sets_e,1
    *GET,current_time,ACTIVE,0,SET,TIME

    ! solid elements only (TYPE 1): weak COMBIN14 springs must not enter the averages
    ESEL,S,TYPE,,1
    *get,nummax_e,ELEM,,num,max
    *get,numelem,ELEM,,count
    *dim,mask_e,array,nummax_e
    *vget,mask_e(1),ELEM,,ESEL

    ETABLE,ERAS
    ETABLE,SX_,S,X
    ETABLE,SY_,S,Y
    ETABLE,SZ_,S,Z
    ETABLE,SXY_,S,XY
    ETABLE,SYZ_,S,YZ
    ETABLE,SXZ_,S,XZ
    ETABLE,EPX_,EPTO,X
    ETABLE,EPY_,EPTO,Y
    ETABLE,EPZ_,EPTO,Z
    ETABLE,EPXY_,EPTO,XY
    ETABLE,EPYZ_,EPTO,YZ
    ETABLE,EPXZ_,EPTO,XZ

    *dim,elem_data_full,array,nummax_e,12
    *dim,elem_data_comp,array,numelem,12

    *vmask,mask_e(1)
    *vget,elem_data_full(1,1),elem,,etab,SX_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,2),elem,,etab,SY_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,3),elem,,etab,SZ_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,4),elem,,etab,SXY_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,5),elem,,etab,SYZ_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,6),elem,,etab,SXZ_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,7),elem,,etab,EPX_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,8),elem,,etab,EPY_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,9),elem,,etab,EPZ_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,10),elem,,etab,EPXY_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,11),elem,,etab,EPYZ_
    *vmask,mask_e(1)
    *vget,elem_data_full(1,12),elem,,etab,EPXZ_

    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,1),COMP,elem_data_full(1,1)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,2),COMP,elem_data_full(1,2)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,3),COMP,elem_data_full(1,3)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,4),COMP,elem_data_full(1,4)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,5),COMP,elem_data_full(1,5)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,6),COMP,elem_data_full(1,6)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,7),COMP,elem_data_full(1,7)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,8),COMP,elem_data_full(1,8)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,9),COMP,elem_data_full(1,9)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,10),COMP,elem_data_full(1,10)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,11),COMP,elem_data_full(1,11)
    *vmask,mask_e(1)
    *vfun,elem_data_comp(1,12),COMP,elem_data_full(1,12)

*cfopen,lse_%current_time%,csv
*vwrite,'SX','SY','SZ','SXY','SYZ','SXZ','EpsX','EpsY','EpsZ','EpsXY','EpsYZ','EpsXZ'
%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C;%C

*vwrite,elem_data_comp(1,1),elem_data_comp(1,2),elem_data_comp(1,3),elem_data_comp(1,4),elem_data_comp(1,5),elem_data_comp(1,6),elem_data_comp(1,7),elem_data_comp(1,8),elem_data_comp(1,9),elem_data_comp(1,10),elem_data_comp(1,11),elem_data_comp(1,12)
(E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8";"E16.8)
*cfclos

*del,elem_data_full,nopr
*del,elem_data_comp,nopr
*del,mask_e,nopr
*del,nummax_e,nopr
*del,numelem,nopr

set,next
*ENDDO

ALLS

                )";

    m_apdl += s;
}

void ansysWrapper::loadElementAveragedResults(int num)
{
    const int nElemCols = 12; // SX,SY,SZ,SXY,SYZ,SXZ,EpsX,EpsY,EpsZ,EpsXY,EpsYZ,EpsXZ
    QString elemPath = tempDir.filePath(QString("lse_") + QString::number(num) + ".csv");
    QFile elemFile(elemPath);
    if (!elemFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "[loadElementAveragedResults] could not open" << elemPath
                   << "-- keeping load_loadstep()'s node-weighted average.";
        return;
    }

    std::vector<double> elemSum(nElemCols, 0.0);
    int elemCount = 0;
    int li = 0;
    while (!elemFile.atEnd()) {
        ++li;
        QByteArray line = elemFile.readLine();
        if (li == 1) continue; // header
        if (line.trimmed().isEmpty()) continue;
        for (int j = 0; j < nElemCols; ++j)
            elemSum[j] += line.sliced(j * 17, 16).trimmed().toDouble();
        ++elemCount;
    }
    elemFile.close();

    if (elemCount == 0) {
        qWarning() << "[loadElementAveragedResults] empty results file, keeping node-weighted average:" << elemPath;
        return;
    }
    if ((int)this->loadstep_results_avg.size() < SX + nElemCols) {
        qWarning() << "[loadElementAveragedResults] loadstep_results_avg too small -- call load_loadstep() first.";
        return;
    }

    // Keep the NODE-weighted values (already computed by load_loadstep())
    // around so both averaging techniques can be printed side by side,
    // before this overwrites loadstep_results_avg with the element average.
    std::vector<float> nodeAvg(this->loadstep_results_avg.begin() + SX,
                                this->loadstep_results_avg.begin() + SX + nElemCols);
    // nodeAvg layout: 0=SX 1=SY 2=SZ 3=SXY 4=SYZ 5=SXZ 6=EpsX 7=EpsY 8=EpsZ 9=EpsXY 10=EpsYZ 11=EpsXZ

    for (int j = 0; j < nElemCols; ++j)
        this->loadstep_results_avg[SX + j] = float(elemSum[j] / elemCount);
    const auto& elemAvg = this->loadstep_results_avg;

    qDebug() << "[loadElementAveragedResults] [DEBUG] element-averaged SX..EpsXZ from" << elemCount
             << "elements (replaces load_loadstep()'s node-weighted average).";

    qDebug() << "[loadElementAveragedResults] ── NODE-weighted vs ELEMENT-averaged comparison ──";
    qDebug() << "  S tensor   [NODE] (Pa): " << nodeAvg[0] << nodeAvg[3] << nodeAvg[5];
    qDebug() << "                          " << nodeAvg[3] << nodeAvg[1] << nodeAvg[4];
    qDebug() << "                          " << nodeAvg[5] << nodeAvg[4] << nodeAvg[2];
    qDebug() << "  S tensor   [ELEM] (Pa): " << elemAvg[SX] << elemAvg[SXY] << elemAvg[SXZ];
    qDebug() << "                          " << elemAvg[SXY] << elemAvg[SY] << elemAvg[SYZ];
    qDebug() << "                          " << elemAvg[SXZ] << elemAvg[SYZ] << elemAvg[SZ];
    qDebug() << "  EPS tensor [NODE]:      " << nodeAvg[6] << nodeAvg[9] << nodeAvg[11];
    qDebug() << "                          " << nodeAvg[9] << nodeAvg[7] << nodeAvg[10];
    qDebug() << "                          " << nodeAvg[11] << nodeAvg[10] << nodeAvg[8];
    qDebug() << "  EPS tensor [ELEM]:      " << elemAvg[EpsX] << elemAvg[EpsXY] << elemAvg[EpsXZ];
    qDebug() << "                          " << elemAvg[EpsXY] << elemAvg[EpsY] << elemAvg[EpsYZ];
    qDebug() << "                          " << elemAvg[EpsXZ] << elemAvg[EpsYZ] << elemAvg[EpsZ];
}

void ansysWrapper::addStrainToBCMacro(double eps_xx, double eps_yy, double eps_zz,
                                      double eps_xy, double eps_xz, double eps_yz, int CubeSize)
{
    this->prep7();
    this->clearBC();

    std::vector<float> eps_vec = {static_cast<float>(eps_xx),
                                  static_cast<float>(eps_yy),
                                  static_cast<float>(eps_zz),
                                  static_cast<float>(eps_xy),
                                  static_cast<float>(eps_yz),
                                  static_cast<float>(eps_xz)};

    this->eps_as_loading.push_back(eps_vec);

    this->m_apdl += "!-----Apply BC for 3D case -------\n";

    this->m_apdl += QString("ApplyStrainAsDisp, %1, %2, %3, %4, %5, %6, %7\n").\
                    arg(eps_xx).arg(eps_yy).arg(eps_zz).arg(eps_xy).arg(eps_yz).arg(eps_xz).arg(CubeSize);

    this->m_apdl += "!-----END Apply BC for 3D case -------\n";
    this->m_apdl += "NSEL,S, , ,all\n";
    this->m_apdl += "LSWRITE,\n";
}

void ansysWrapper::addStrainToBCMacroBlob()
{
    auto s = R"(

*CREATE, ApplyStrainAsDisp, mac
!---------------------------------------------------------------------
! Macro: ApplyStrainAsDisp
! Purpose: Create loading tables and apply displacements based on
!          the given strain components and cube size.
!
! Input:
!   epsxx, epsyy, epszz - Normal strain components
!   epsxy, epsyz, epsxz - Shear strain components
!   cubeSize          - Size of the cube along X, Y, and Z directions
!---------------------------------------------------------------------

epsxx = ARG1
epsyy = ARG2
epszz = ARG3
epsxy = ARG4
epsyz = ARG5
epsxz = ARG6
cubeSize = ARG7

*DEL,loadtableUX

loadtableUX=
*dim,loadtableUX(1),table,2,2,2,x,y,z !-- Define loading table
*taxis, loadtableUX(1), 1, 0, cubeSize !-- Set range [0, cubeSize] for X-axis
*taxis, loadtableUX(1), 2, 0, cubeSize !-- Set range [0, cubeSize] for Y-axis
*taxis, loadtableUX(1), 3, 0, cubeSize !-- Set range [0, cubeSize] for X-axis

loadtableUX(1,1,1) = 0

loadtableUX(2,1,1) = epsxx
loadtableUX(2,2,1) = epsxx + epsxy
loadtableUX(2,2,2) = epsxx + epsxy + epsxz

loadtableUX(1,2,1) = epsxy
loadtableUX(1,2,2) = epsxy + epsxz
loadtableUX(1,1,2) = epsxz

loadtableUX(2,1,2) = epsxx + epsxz


*DEL,loadtableUY
loadtableUY=
*dim,loadtableUY(1),table,2,2,2,x,y,z
*taxis, loadtableUY(1), 1, 0, cubeSize
*taxis, loadtableUY(1), 2, 0, cubeSize
*taxis, loadtableUY(1), 3, 0, cubeSize

loadtableUY(1,1,1) = 0

loadtableUY(2,1,1) = epsxy
loadtableUY(2,2,1) = epsxy + epsyy
loadtableUY(2,2,2) = epsxy + epsyy + epsyz

loadtableUY(1,2,1) = epsyy
loadtableUY(1,2,2) = epsyy + epsyz
loadtableUY(1,1,2) = epsyz

loadtableUY(2,1,2) = epsxy + epsyz


*DEL,loadtableUZ
loadtableUZ=
*dim,loadtableUZ(1),table,2,2,2,x,y,z
*taxis, loadtableUZ(1), 1, 0, cubeSize
*taxis, loadtableUZ(1), 2, 0, cubeSize
*taxis, loadtableUZ(1), 3, 0, cubeSize

loadtableUZ(1,1,1) = 0

loadtableUZ(2,1,1) = epsxz
loadtableUZ(2,2,1) = epsxz + epsyz
loadtableUZ(2,2,2) = epsxz + epsyz + epszz

loadtableUZ(1,2,1) = epsyz
loadtableUZ(1,2,2) = epsyz + epszz
loadtableUZ(1,1,2) = epszz

loadtableUZ(2,1,2) = epsxz + epszz

!--- Selecing nodes on faces
NSEL,S,LOC,X,0
NSEL,A,LOC,X,cubeSize

NSEL,A,LOC,Y,0
NSEL,A,LOC,Y,cubeSize

NSEL,A,LOC,Z,0
NSEL,A,LOC,Z,cubeSize

!- Appling displacement
D,All,UX,%loadtableUX%
D,All,UY,%loadtableUY%
D,All,UZ,%loadtableUZ%

Allsel,all

*END



                )";

    m_apdl += s;
}

#endif // ANSYSWRAPPER_CPP_INCLUDED

