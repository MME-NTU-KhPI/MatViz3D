#ifndef TEST_MATERIAL_DB_H
#define TEST_MATERIAL_DB_H

#include <QObject>

// The material database the program seeds on first open (DBManager).
class TestMaterialDb : public QObject
{
    Q_OBJECT

private slots:
    void testCommentBackfillWritesTheSource();
};

#endif // TEST_MATERIAL_DB_H
