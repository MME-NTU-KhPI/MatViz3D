#ifndef PROBABILITY_ALGORITHM_H
#define PROBABILITY_ALGORITHM_H

#include "parent_algorithm.h"
#include <chrono>
#include <vector>
#include <array>
#include <memory>
#include <QString>
#include "lowdiscrepancy.hpp"

struct CrystallizationRecord
{
    unsigned int iteration;            // iteration number
    double       fill_fraction;        // filled_voxels / N_total  [0..1]
    unsigned int captured;             // voxels crystallised this iteration (dN)
    unsigned int cap;                  // thermodynamic cap (N_total / St)
    float        cap_utilization;      // captured / cap  [0..1]
    size_t       frontier_size;        // active boundary cells after growth
    size_t       active_size;          // frontier subset actually processed
    int          nucleated_this_iter;  // new nuclei added by wave nucleation
    int          total_nucleated;      // cumulative nuclei count
};

/**
 * @brief Stochastic cellular automaton with superellipsoid probability kernels,
 *        thermodynamic Stefan growth cap, periodic boundary wrapping, and presets.
 */
class Probability_Algorithm : public Parent_Algorithm
{
public:
    Probability_Algorithm();
    Probability_Algorithm(short int numCubes, int numColors);
    ~Probability_Algorithm() override;

    void Initialization(bool isWaveGeneration) override;
    void Next_Iteration() override;
    bool getDone() const override;
    void CleanUp() override;

    enum class ProbabilityMode {
        VolumeSampling,
        SurfaceFlux
    };

    void processProbabilities(ProbabilityMode mode);
    void calculateVolumeProbabilities();
    void calculateSurfaceFluxProbabilities();

    void setNumCubes(short int numCubes);
    void setNumColors(int numColors);

    const std::vector<CrystallizationRecord>& getHistory() const { return m_history; }
    void clearHistory() { m_history.clear(); }
    void writeHistoryToCSV(const QString& dirPath) const;
    void printProbabilityKernel() const;
    void writeProbabilitiesToCSV(const QString& dirPath) const;

private:
    std::chrono::time_point<std::chrono::steady_clock> run_start;
    bool isPointIn(double x, double y, double z);
    void rotatePoint(double& x, double& y, double& z);
    static double toRadians(double degrees);
    double probability[3][3][3]{{{0.0}}};
    int32_t*** m_claimGrid = nullptr;
    double m_coolingPool = 0.0;
    std::vector<CrystallizationRecord> m_history;

    void partialShuffle(size_t active_size);
    void recordIteration(unsigned int counter_max,
                         unsigned int cap,
                         unsigned int captured,
                         size_t       active_size,
                         int          nucleated_this_iter,
                         int          total_nucleated);

    unsigned int computeThermodynamicCap(unsigned int counter_max);
    unsigned int growFrontier(unsigned int maxCaptures, size_t active_size);
    int nucleateWave(unsigned int counter_max, QString& logInfo);
    void fillIsolatedVoxels();

    // ── Sobol seeds of the nucleation wave (seed_method = Sobol, wave on) ─────
    // Precomputed: the points of all numColors nuclei are made at the start
    //   (qmc::seedVoxels) and taken in order; the first initial_nuclei of them
    //   are the nuclei of step 0. A point whose voxel the growth has already taken
    //   moves to the nearest free voxel, so the number of nuclei is kept.
    // Stream: the same sequence drawn one point at a time (qmc::SeedStream, O(1)
    //   per point); a point on an occupied voxel is skipped.
    enum class WaveSeedSource { None, Precomputed, Stream };
    WaveSeedSource m_waveSeedSource = WaveSeedSource::None;
    std::vector<std::array<int, 3>> m_waveSeedList;   ///< Precomputed mode
    size_t m_waveSeedNext = 0;                        ///< next unused entry of the list
    std::unique_ptr<qmc::SeedStream> m_waveStream;    ///< Stream mode
    long long m_waveStreamDraws = 0;
    int m_waveSeedMoved = 0;     ///< Precomputed: points moved to a free voxel
    int m_waveSeedSkipped = 0;   ///< Stream: points skipped (voxel already taken)

    void prepareWaveSeeds();
    bool nextSobolNucleus(Coordinate& out);
    bool nearestFreeVoxel(const Coordinate& from, Coordinate& out) const;
};

#endif // PROBABILITY_ALGORITHM_H
