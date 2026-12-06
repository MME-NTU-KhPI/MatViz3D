# Benchmark and regression probe of the cellular automata (Probability, Polycrystall).
# Calls the production classes directly: no GUI, no HDF5 output, no grain statistics.
#     cd tests && qmake6 bench_growth.pro && make -j && ./bench_growth --size 128 --points 512 --np 8
include(tests.pro)
CONFIG -= testcase
TARGET = bench_growth
SOURCES -= main.cpp $$files(test_*.cpp)
HEADERS -= $$files(test_*.h)
SOURCES += bench_growth.cpp
