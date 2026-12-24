# ============================================================================
#  solver_compare.pro  —  console build of the ANSYS-vs-FFT comparison harness.
#
#  Reuses the existing MatViz3D translation units (so it calls the REAL
#  StressAnalysis / StressAnalysisFFT code), but replaces main.cpp with
#  solver_compare_main.cpp and builds a console executable.
#
#      qmake solver_compare.pro
#      make -j
#      ./solver_compare --help
#
#  ANSYS must be on PATH for the --solver both|ansys modes to actually run
#  (the harness degrades gracefully to FFT-only if the ANSYS process fails).
# ============================================================================

QT += core gui opengl widgets openglwidgets quick quickcontrols2 sql printsupport quickwidgets concurrent
CONFIG += console c++17
CONFIG -= app_bundle
TARGET = solver_compare

win32 { LIBS += -lopengl32 }
unix:!macos { LIBS += -lGL -ldl }   # -ldl: the GPU solver opens the OpenCL library at run time
macos { LIBS += -framework OpenGL }

QMAKE_CXXFLAGS += -fopenmp
LIBS += -fopenmp

# solver_compare.pro/solver_compare_main.cpp live in this subdirectory, but
# every other translation unit is shared with MatViz3D.pro one level up.
INCLUDEPATH += ..

# HDF5 (same detection as MatViz3D.pro)
unix {
    CONFIG += link_pkgconfig
    PKGCONFIG += hdf5
    exists(/usr/include/hdf5/serial) {
        HDF5_INCLUDEPATH = "/usr/include/hdf5/serial"
        HDF5_LIBPATH = "/usr/lib/x86_64-linux-gnu"
        LIBS += -L$${HDF5_LIBPATH} -lhdf5_serial
        INCLUDEPATH += $$HDF5_INCLUDEPATH
    }
}
win32 {
    HDF5_ROOT = "C:\Program Files\HDF_Group\HDF5"
    HCMD = dir /B /AD \"$$HDF5_ROOT\" | findstr \"^[0-9]\"
    HDF5_VERSION = $$system($$HCMD)
    HDF5_LIBPATH = "$$HDF5_ROOT/$$HDF5_VERSION/lib"
    HDF5_INCLUDEPATH = "$$HDF5_ROOT/$$HDF5_VERSION/include"
    INCLUDEPATH += $$HDF5_INCLUDEPATH
    LIBS += -L$$HDF5_LIBPATH -lhdf5
}

# Same source set as MatViz3D.pro, with main.cpp -> solver_compare_main.cpp.
# solver_compare_main.cpp is local to this directory; everything else is
# shared with MatViz3D.pro one level up.
SOURCES += \
        solver_compare_main.cpp \
        ../commandline_parser.cpp \
        ../consolelogger.cpp \
        ../dbmanager.cpp \
        ../exportcontroller.cpp \
        ../grain_analyzer.cpp \
        ../hdf5wrapper.cpp \
        ../hillcriterion.cpp \
        ../algorithmfactory.cpp \
        ../algorithmplugin.cpp \
        ../ansyswrapper.cpp \
        ../composite.cpp \
        ../dlca.cpp \
        ../legendview.cpp \
        ../loadstepmanager.cpp \
        ../logo_printer.cpp \
        ../mainwindowalgorithmhandler.cpp \
        ../mainwindowwrapper.cpp \
        ../materialdatabaseviewwrapper.cpp \
        ../openglwidgetqml.cpp \
        ../parameters.cpp \
        ../parent_algorithm.cpp \
        ../polycrystall.cpp \
        ../probability_algorithm.cpp \
        ../renderopengl.cpp \
        ../schemacontroller.cpp \
        ../statisticscontroller.cpp \
        ../stressanalysis.cpp \
        ../stressanalysis_fft.cpp \
        ../stressanalysiscontroller.cpp \
        ../fft_gpu_solver.cpp \
        ../opencl_runtime.cpp \
        ../voronoi.cpp \
        ../celldecoder.cpp \
        ../celldiffusion.cpp \
        ../cellforms.cpp \
        ../cellnet.cpp \
        ../cellpredictor.cpp \
        ../cellstiffness.cpp \
        ../cellstiffness_gpu.cpp \
        ../config_source.cpp \
        ../datasetbrowsercontroller.cpp \
        ../deformed_state_analyzer.cpp \
        ../hdf5projectcontroller.cpp \
        ../lattice.cpp \
        ../mycelium.cpp \
        ../neuralgeneratorcontroller.cpp \
        ../printability.cpp \
        ../propertysearch.cpp \
        ../propertyselectorcontroller.cpp \
        ../requestcheck.cpp \
        ../stiffnesssurfacebuilder.cpp \
        ../stiffnesssurfaceitem.cpp \
        ../stiffnesssurfacerenderer.cpp \
        ../tensorfieldsnapshot.cpp \
        ../tensorglyphbuilder.cpp \
        ../tensorstreamlinebuilder.cpp \
        ../texturecontroller.cpp \
        ../texturelibrary.cpp

HEADERS += \
    ../commandline_parser.h ../consolelogger.h ../cpuinfo.hpp ../dbmanager.h ../exportcontroller.h \
    ../fft_homog.hpp ../fft_solver_session.hpp ../grain_analyzer.h ../hdf5wrapper.h ../hillcriterion.h \
    ../algorithmfactory.h ../algorithmplugin.h ../ansyswrapper.h ../fe_connectivity.hpp ../composite.h ../dlca.h \
    ../legendview.h ../logo_printer.h \
    ../loadstepmanager.h ../mainwindowalgorithmhandler.h ../mainwindowwrapper.h \
    ../materialdatabaseviewwrapper.h ../matviz_homog.hpp ../openglwidgetqml.h \
    ../parameters.h ../paramfield.h ../parent_algorithm.h ../polycrystall.h ../probability_algorithm.h \
    ../renderopengl.h ../schemacontroller.h \
    ../statisticscontroller.h ../stressanalysis.h ../stressanalysis_fft.h ../stressanalysiscontroller.h \
    ../phasematerial.h ../stressresult.h ../voronoi.h ../fft_gpu_solver.h ../opencl_runtime.h \
    ../celldecoder.h ../celldiffusion.h ../cellforms.h ../cellnet.h ../cellpredictor.h \
    ../cellstiffness.h ../cellstiffness_gpu.h ../colormap.hpp ../config_source.h ../cornergizmo.hpp \
    ../datasetbrowsercontroller.h ../deformed_state_analyzer.h ../glshaders.hpp ../glvertex.hpp \
    ../hdf5projectcontroller.h ../lattice.h ../latticefamily.h ../mycelium.h \
    ../neuralgeneratorcontroller.h ../periodic_wrap.hpp ../printability.h ../propertysearch.h \
    ../propertyselectorcontroller.h ../requestcheck.h ../stiffnesssurfacebuilder.h \
    ../stiffnesssurfaceitem.h ../stiffnesssurfacerenderer.h ../svgexporter.hpp \
    ../tensorfieldsnapshot.h ../tensorglyphbuilder.h ../tensormath.hpp ../tensormath_selftest.hpp \
    ../texturecontroller.h ../texturelibrary.h ../texturemath.hpp ../voxelgrid.h ../numericlocale.h

# qml.qrc is intentionally omitted: this is a console tool, no QML engine is
# started. If your build complains about missing QML type registrations, add
#   RESOURCES += qml.qrc
# back in.
