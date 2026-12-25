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
#include <QFile>
#include "westernboard.h"
#ifdef USE_RMOB
#include <rmobprobe.h>
#endif

namespace {

int s_cardinality = 0;

} // anonymous namespace

bool RmobTablebase::initialize(const QString& paths)
{
#ifdef USE_RMOB
	if (s_cardinality == 0)
		s_cardinality = rmob_init(QFile::encodeName(paths).constData());
#else
	Q_UNUSED(paths);
#endif
	return s_cardinality > 0;
}

int RmobTablebase::cardinality()
{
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
			  int* score)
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

	return rmob_probe_seasoned(&pos, accrual, score, nullptr) != 0;
#else
	Q_UNUSED(side);
	Q_UNUSED(enpassantSq);
	Q_UNUSED(pieces);
	Q_UNUSED(accrual);
	Q_UNUSED(score);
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

int RmobTablebase::parseKomi(const QString& str)
{
	QString number(str.trimmed());
	if (number.isEmpty())
		return 0;
	if (number.startsWith('g', Qt::CaseInsensitive))
		number.remove(0, 1);

	bool ok = false;
	const double quarters = number.toDouble(&ok) * 4;
	// The comparisons also reject NaN
	if (!ok || !(quarters >= 0 && quarters < 4 * 64) || quarters != int(quarters))
		return -1;
	return int(quarters);
}

QString RmobTablebase::komiString(int komi)
{
	return "g" + QString::number(komi / 4.0, 'f', komi % 2 ? 2 : 1);
}

Chess::Side RmobTablebase::komiWinner(int score, int komi)
{
	// White loses if it hasn't obtained anything
	if (score <= 0)
		return Chess::Side::Black;

	const int quarters = 2 * (MateScore - score);
	if (quarters == komi)
		return Chess::Side::NoSide;
	return quarters < komi ? Chess::Side::White : Chess::Side::Black;
}
