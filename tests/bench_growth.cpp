// Benchmark and regression probe of the cellular automata. One CSV row per run:
// the hash identifies the structure (equal hashes = the same voxels), id_bias is the mean
// volume of the first quarter of the grain ids over that of the last quarter (1 = unbiased),
// volume_cv is the coefficient of variation of the grain volumes. active_sum, front_sum and
// sort_work are the work of all steps, *_s the time of the stages (GrowthStepCost, Probability only).
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QDebug>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
#include <omp.h>
#include "parameters.h"
#include "polycrystall.h"
#include "probability_algorithm.h"

static void quiet(QtMsgType type, const QMessageLogContext&, const QString& msg)
{
    if (type != QtDebugMsg && type != QtInfoMsg)
        std::fprintf(stderr, "%s\n", qPrintable(msg));
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser cli;
    cli.addHelpOption();
    auto opt = [&](const char* name, const char* text, const char* def) {
        cli.addOption(QCommandLineOption(name, text, name, def));
    };
    opt("algorithm", "Probability | Moore | Neumann | Radial", "Probability");
    opt("size", "Lattice edge L", "64");
    opt("points", "Number of grains", "64");
    opt("stefan", "Stefan parameter, 0 = no thermal limit (Probability)", "0");
    opt("axes", "Half-axes a,b,c (Probability)", "1.5,1.5,1.5");
    opt("order", "Superellipsoid exponent q (Probability)", "2");
    opt("kernel", "volume = radial | surface = flux (Probability)", "volume");
    opt("wave", "Initial nuclei of the wave nucleation, 0 = off (Probability)", "0");
    opt("seed", "First seed", "1");
    opt("seeds", "Number of consecutive seeds", "1");
    opt("repeat", "Runs per seed", "1");
    opt("np", "OpenMP threads", "1");
    cli.addOption(QCommandLineOption("free", "Free boundaries instead of periodic ones"));
    cli.process(app);
    qInstallMessageHandler(quiet);

    const QString algorithm = cli.value("algorithm");
    const int L = cli.value("size").toInt(), N = cli.value("points").toInt(), np = cli.value("np").toInt();
    const int wave = cli.value("wave").toInt();
    const QStringList axes = cli.value("axes").split(',');
    const size_t V = static_cast<size_t>(L) * L * L;

    std::printf("algorithm,L,N,St,wave,seed,np,steps,init_s,growth_s,active_sum,hash,id_bias,volume_cv,front_sum,front_max,sort_work,select_s,claim_s,apply_s,clear_s,merge_s,sort_s\n");
    for (int s = 0; s < cli.value("seeds").toInt(); ++s)
        for (int r = 0; r < cli.value("repeat").toInt(); ++r)
        {
            Parameters::resetDefaults();
            Parameters::seed = cli.value("seed").toUInt() + s;
            Parameters::num_threads = np;
            Parameters::stefan_number = cli.value("stefan").toFloat();
            Parameters::halfaxis_a = axes.value(0).toFloat();
            Parameters::halfaxis_b = axes.value(1).toFloat();
            Parameters::halfaxis_c = axes.value(2).toFloat();
            Parameters::ellipse_order = cli.value("order").toFloat();
            Parameters::prob_matrix_mode = cli.value("kernel");
            Parameters::is_wave_generation = wave > 0;
            Parameters::initial_nuclei_count = std::max(1, wave);
            omp_set_num_threads(np);

            std::unique_ptr<Parent_Algorithm> algo;
            if (algorithm == "Probability")
                algo = std::make_unique<Probability_Algorithm>(static_cast<short>(L), N);
            else
                algo = std::make_unique<Polycrystall>(static_cast<short>(L), N, Polycrystall::neighborhoodFromString(algorithm));
            algo->setPeriodicStructure(!cli.isSet("free"));

            const auto t0 = std::chrono::steady_clock::now();
            int32_t*** voxels = algo->Allocate_Memory();
            algo->Initialization(wave > 0);
            const auto t1 = std::chrono::steady_clock::now();
            int steps = 0;
            while (!algo->getDone()) { algo->Next_Iteration(); ++steps; }
            const auto t2 = std::chrono::steady_clock::now();

            uint64_t hash = 1469598103934665603ULL, active = 0, frontSum = 0;
            size_t frontMax = 0;
            GrowthStepCost sum;
            std::vector<double> volume(N + 1, 0.0);
            const int32_t* v = voxels[0][0];
            for (size_t i = 0; i < V; ++i) {
                hash = (hash ^ static_cast<uint32_t>(v[i])) * 1099511628211ULL;
                if (v[i] >= 0 && v[i] <= N) volume[v[i]] += 1.0;
            }
            if (auto* p = dynamic_cast<Probability_Algorithm*>(algo.get()))
                for (const auto& rec : p->getHistory()) {
                    active += rec.active_size;
                    frontSum += rec.cost.front;
                    frontMax = std::max(frontMax, rec.cost.front);
                    sum.sort_work += rec.cost.sort_work;
                    sum.select_s += rec.cost.select_s;
                    sum.claim_s += rec.cost.claim_s;
                    sum.apply_s += rec.cost.apply_s;
                    sum.clear_s += rec.cost.clear_s;
                    sum.merge_s += rec.cost.merge_s;
                    sum.sort_s += rec.cost.sort_s;
                }
            const int q = std::max(1, N / 4);
            double first = 0.0, last = 0.0, sq = 0.0;
            for (int i = 1; i <= N; ++i) sq += volume[i] * volume[i];
            for (int i = 1; i <= q; ++i) { first += volume[i]; last += volume[N + 1 - i]; }

            std::printf("%s,%d,%d,%g,%d,%u,%d,%d,%.4f,%.4f,%llu,%016llx,%.4f,%.4f,%llu,%llu,%.6g,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f%s\n", qPrintable(algorithm), L, N,
                        static_cast<double>(Parameters::stefan_number), wave, Parameters::seed, np, steps,
                        std::chrono::duration<double>(t1 - t0).count(), std::chrono::duration<double>(t2 - t1).count(),
                        static_cast<unsigned long long>(active), static_cast<unsigned long long>(hash),
                        last > 0.0 ? first / last : 0.0, std::sqrt(std::max(0.0, sq * N / (static_cast<double>(V) * V) - 1.0)),
                        static_cast<unsigned long long>(frontSum), static_cast<unsigned long long>(frontMax), sum.sort_work,
                        sum.select_s, sum.claim_s, sum.apply_s, sum.clear_s, sum.merge_s, sum.sort_s, volume[0] > 0.0 ? ",EMPTY VOXELS" : "");
            std::fflush(stdout);
            delete[] voxels[0][0]; delete[] voxels[0]; delete[] voxels;
        }
    return 0;
}
