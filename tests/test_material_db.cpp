#include "test_material_db.h"
#include "dbmanager.h"

#include <QSqlQuery>
#include <QtTest>

namespace {

QString commentOf(QSqlDatabase& db, const QString& material)
{
    QSqlQuery q(db);
    q.prepare("SELECT Comment FROM material_properties WHERE Material = ?");
    q.addBindValue(material);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

} // namespace

// A row whose comment is empty gets the source of its constants on the next
// open. The cubic rows' text came from pointers into temporaries freed when
// the static table was built (BUG-028): the comment was whatever freed memory
// held, and ASan reported a heap-use-after-free on every open.
void TestMaterialDb::testCommentBackfillWritesTheSource()
{
    QString expected;
    {
        QSqlDatabase db = DBManager::materialDatabase();
        QVERIFY(db.isOpen());
        expected = commentOf(db, "Cu");
        QVERIFY2(expected.startsWith("Simmons & Wang (1971)"), qPrintable(expected));
        QSqlQuery clear(db);
        QVERIFY(clear.exec("UPDATE material_properties SET Comment = '' WHERE Material IN ('Ag', 'W', 'TiC')"));
        db.close();
    }
    // Drop the connection, so the next call opens and seeds the file again.
    QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);

    QSqlDatabase again = DBManager::materialDatabase();
    QVERIFY(again.isOpen());
    QCOMPARE(commentOf(again, "Ag"), expected);
    QCOMPARE(commentOf(again, "W"), expected);
    QCOMPARE(commentOf(again, "TiC"), expected);
}
