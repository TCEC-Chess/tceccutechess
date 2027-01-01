#include <QtTest/QtTest>
#include <board/standardboard.h>
#include <board/rmobtablebase.h>

// Only the tablebases which are part of the program
class tst_Rmob: public QObject
{
	Q_OBJECT

	private slots:
		void initTestCase();
		void scores_data() const;
		void scores();
		void unknownFolder();
};

void tst_Rmob::initTestCase()
{
	// The first call is the only one which matters: here, nothing is given
	if (RmobTablebase::cardinality() == 0)
		QSKIP("Reset mobility is not supported on this system");
	QCOMPARE(RmobTablebase::cardinality(), 3);
}

void tst_Rmob::scores_data() const
{
	QTest::addColumn<QString>("fen");
	QTest::addColumn<int>("accrual");
	QTest::addColumn<bool>("found");
	QTest::addColumn<int>("score");

	QTest::newRow("queen mates")
		<< "8/8/8/2k5/8/8/8/3QK3 w - - 0 1" << 0 << true << 127;
	QTest::newRow("mated by a queen")
		<< "8/8/8/3k4/8/8/8/3QK3 b - - 0 1" << 0 << true << -127;
	QTest::newRow("rook mates, after an accrual")
		<< "8/8/8/2k5/8/8/8/3RK3 w - - 0 1" << 113 << true << 127;
	QTest::newRow("black queen, colours reversed")
		<< "3qk3/8/8/8/2K5/8/8/8 b - - 0 1" << 0 << true << 127;
	QTest::newRow("stalemate on the board")
		<< "k7/P7/K7/8/8/8/8/8 b - - 0 1" << 0 << true << -126;
	QTest::newRow("nothing better than the accrual")
		<< "8/8/8/4k3/8/8/8/4K1N1 w - - 10 1" << 125 << true << 125;
	QTest::newRow("four pieces")
		<< "8/8/1k6/8/8/8/8/2QQK3 w - - 0 1" << 0 << false << 0;
}

void tst_Rmob::scores()
{
	QFETCH(QString, fen);
	QFETCH(int, accrual);
	QFETCH(bool, found);
	QFETCH(int, score);

	Chess::StandardBoard board;
	board.setRmobEnabled(true);
	QVERIFY(board.setFenString(fen));
	QCOMPARE(board.isRmobPosition(), found);

	int result = 0;
	QCOMPARE(board.probeRmob(accrual, &result), found);
	QCOMPARE(result, score);

	// The .dto files are not part of the program: the score is the same, and
	// the distance is only known when the accrual is the score
	int distance = 99;
	result = 0;
	QCOMPARE(board.probeRmob(accrual, &result, &distance), found);
	QCOMPARE(result, score);
	if (found)
		QCOMPARE(distance, result == accrual && accrual != 0 ? 0 : -1);

	// The same score in a game which isn't played for reset mobility,
	// where the rules don't change
	board.setRmobEnabled(false);
	QCOMPARE(board.isRmobPosition(), false);
	result = 0;
	QCOMPARE(board.probeRmob(accrual, &result), found);
	QCOMPARE(result, score);
}

void tst_Rmob::unknownFolder()
{
	// Already loaded: changes nothing
	RmobTablebase::initialize("/this/folder/does/not/exist");
	QCOMPARE(RmobTablebase::cardinality(), 3);
}

QTEST_MAIN(tst_Rmob)
#include "tst_rmob.moc"
