/*
    This file is part of Cute Chess.
    Copyright (C) 2008-2018 Cute Chess authors

    Cute Chess is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Cute Chess is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Cute Chess.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "rmobtablebase.h"
#include <QAtomicInt>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QVector>
#include "westernboard.h"
#ifdef USE_RMOB
#include <rmobprobe.h>
#endif

namespace {

QMutex s_mutex;
QAtomicInt s_initialized(0);
bool s_pathsOk = false;
int s_cardinality = 0;

#ifdef USE_RMOB
// Adds the tablebases of the program to the ones of the folders
int addEmbedded()
{
	// The tablebases stay in use until the end
	static QVector<QByteArray> s_embedded;
	int largest = 0;

	const QDir dir(":/rmob");
	const auto names = dir.entryList(QDir::Files);
	for (const QString& name : names)
	{
		QFile file(dir.filePath(name));
		if (!file.open(QIODevice::ReadOnly))
			continue;
		s_embedded.append(file.readAll());
		const QByteArray& data = s_embedded.last();
		largest = qMax(largest, rmob_add(name.toLatin1().constData(),
						 data.constData(), size_t(data.size())));
	}
	return largest;
}
#endif

} // anonymous namespace

#ifdef USE_RMOB
// The resources of a static library need this, outside of any namespace
static void initRmobResources()
{
	Q_INIT_RESOURCE(rmobtables);
}
#endif

bool RmobTablebase::initialize(const QString& paths)
{
	QMutexLocker locker(&s_mutex);
	if (s_initialized.loadAcquire() == 0)
	{
#ifdef USE_RMOB
		initRmobResources();
		const int found = rmob_init(QFile::encodeName(paths).constData());
		s_pathsOk = found > 0 || paths.isEmpty();
		s_cardinality = qMax(found, addEmbedded());
#else
		Q_UNUSED(paths);
#endif
		s_initialized.storeRelease(1);
	}
	return s_pathsOk && s_cardinality > 0;
}

int RmobTablebase::cardinality()
{
	if (s_initialized.loadAcquire() == 0)
		initialize(QString());
	return s_cardinality;
}

int RmobTablebase::concededScore(int moveCount, bool inCheck)
{
	if (moveCount <= 0 || moveCount >= 64)
		return 0;
	return MateScore - 2 * moveCount - (inCheck ? 0 : 1);
}

bool RmobTablebase::probe(const Chess::Side& side,
			  const Chess::Square& enpassantSq,
			  const PieceList& pieces,
			  int accrual,
			  int* score,
			  int* distance)
{
#ifdef USE_RMOB
	RmobPosition pos = {};

	for (const auto& item : pieces)
	{
		const quint64 bit = Q_UINT64_C(1) << (item.first.rank() * 8 + item.first.file());

		if (item.second.side() == Chess::Side::White)
			pos.white |= bit;
		else
			pos.black |= bit;

		switch (item.second.type())
		{
		case Chess::WesternBoard::Pawn:
			pos.pawns |= bit;
			break;
		case Chess::WesternBoard::Knight:
			pos.knights |= bit;
			break;
		case Chess::WesternBoard::Bishop:
			pos.bishops |= bit;
			break;
		case Chess::WesternBoard::Rook:
			pos.rooks |= bit;
			break;
		case Chess::WesternBoard::Queen:
			pos.queens |= bit;
			break;
		case Chess::WesternBoard::King:
			pos.kings |= bit;
			break;
		default:
			return false;
		}
	}

	pos.black_to_play = side == Chess::Side::Black;
	if (enpassantSq.isValid())
		pos.ep_square = enpassantSq.rank() * 8 + enpassantSq.file();

	if (distance != nullptr)
	{
		if (rmob_probe_seasoned(&pos, accrual, score, distance) != 0)
			return true;
		// The score may be known without the distance
		*distance = -1;
	}
	return rmob_probe_seasoned(&pos, accrual, score, nullptr) != 0;
#else
	Q_UNUSED(side);
	Q_UNUSED(enpassantSq);
	Q_UNUSED(pieces);
	Q_UNUSED(accrual);
	Q_UNUSED(score);
	Q_UNUSED(distance);
	return false;
#endif
}

QString RmobTablebase::scoreString(int score)
{
	if (score == 0)
		return "0";

	const int doubled = MateScore - qAbs(score);
	return QString(score < 0 ? "-g" : "g") + QString::number(doubled / 2)
		+ (doubled % 2 ? ".5" : ".0");
}

int RmobTablebase::parseKomi(const QString& str, bool* ok)
{
	QString number(str.trimmed());
	if (ok != nullptr)
		*ok = true;
	if (number.isEmpty())
		return 0;

	const int sign = number.startsWith('-') ? -1 : 1;
	if (sign < 0)
		number.remove(0, 1);
	if (number.startsWith('g', Qt::CaseInsensitive))
		number.remove(0, 1);

	bool numberOk = false;
	const double quarters = number.toDouble(&numberOk) * 4;
	// The comparisons also reject NaN
	if (!numberOk || number.startsWith('-')
	||  !(quarters >= 0 && quarters < 4 * 64) || quarters != int(quarters))
	{
		if (ok != nullptr)
			*ok = false;
		return 0;
	}
	return sign * int(quarters);
}

QString RmobTablebase::komiString(int komi)
{
	return (komi < 0 ? "-g" : "g")
		+ QString::number(qAbs(komi) / 4.0, 'f', komi % 2 ? 2 : 1);
}

Chess::Side RmobTablebase::komiWinner(int score, int komi)
{
	// With a negative komi, Black has to obtain a better mobility
	const Chess::Side side(komi > 0 ? Chess::Side::White : Chess::Side::Black);
	const int obtained = komi > 0 ? score : -score;

	// This side loses if it hasn't obtained anything
	if (obtained <= 0)
		return side.opposite();

	const int quarters = 2 * (MateScore - obtained);
	if (quarters == qAbs(komi))
		return Chess::Side::NoSide;
	return quarters < qAbs(komi) ? side : side.opposite();
}
