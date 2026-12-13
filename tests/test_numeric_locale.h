#ifndef TEST_NUMERIC_LOCALE_H
#define TEST_NUMERIC_LOCALE_H

#include <QObject>

// Numbers written by the C library (printf, std::to_string) must keep the
// decimal point whatever the user's locale (BUG-025, BUG-026).
class TestNumericLocale : public QObject
{
    Q_OBJECT

private slots:
    void testProcessKeepsTheDecimalPoint();
    void testRussianLocaleIsUndone();
};

#endif // TEST_NUMERIC_LOCALE_H
