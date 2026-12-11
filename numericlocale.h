#ifndef NUMERICLOCALE_H
#define NUMERICLOCALE_H

#include <clocale>

// Qt switches the C library to the user's locale (setlocale(LC_ALL, "")) when
// the application object is built. With a decimal comma there, every printf /
// std::to_string of a number wrote "0,33": the request check, the
// printability verdict stored in HDF5, the constants of the OpenCL kernels
// (BUG-025, BUG-026). Numbers are data here, so they keep the C format.
// Call right after constructing the Q*Application; Qt's own formatting
// (QLocale, QString::number) is not affected.
inline void useCNumericFormat()
{
    std::setlocale(LC_NUMERIC, "C");
}

#endif // NUMERICLOCALE_H
