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

#ifndef RMOBTABLEBASE_H
#define RMOBTABLEBASE_H

#include <QPair>
#include <QString>
#include <QVarLengthArray>
#include "piece.h"
#include "side.h"
#include "square.h"

/*!
 * \brief Reset mobility tablebases, for the games which use them.
 * \sa Board::setRmobEnabled()
 *
 * The fifty move rule and the insufficient material rule do not apply to
 * positions with as many pieces as the largest tablebase, or less.
 *
 * Scores go from -127 to 127. A positive score is good for the side whose
 * point of view it is: 127 for a mate, 126 for a stalemate, and otherwise
 * the opponent is restricted to G = (127 - score) / 2 moves (half a move is
 * added when he is not in check). 0 means that nothing is obtained.
 */
class LIB_EXPORT RmobTablebase
{
	public:
		/*! The score of a mate. */
		static const int MateScore = 127;
		/*! The score of a stalemate. */
		static const int StalemateScore = 126;

		/*! List of pieces and their squares. */
		typedef QVarLengthArray<QPair<Chess::Square, Chess::Piece>, 32> PieceList;

		/*!
		 * Loads the tablebases from the folders listed in \a paths,
		 * separated by ':'. The ones of up to 3 pieces are part of the
		 * program, and are used if they aren't in the folders.
		 *
		 * Returns false if \a paths isn't empty and nothing is found
		 * there, or if reset mobility isn't supported on this system.
		 * They are only loaded once, as games may be using them: the
		 * next calls do nothing, and return the same value.
		 */
		static bool initialize(const QString& paths);
		/*!
		 * Returns the number of pieces, kings and pawns included, of the
		 * largest tablebase, or 0 if reset mobility isn't supported on
		 * this system. Loads the ones of the program if initialize()
		 * hasn't been called.
		 */
		static int cardinality();
		/*!
		 * Returns the score conceded by a side which has \a moveCount
		 * legal moves, or 0 if there's none.
		 */
		static int concededScore(int moveCount, bool inCheck);
		/*!
		 * Finds the score of a position with best play, given the best
		 * score \a accrual obtained since the last capture or pawn move.
		 * If \a score is equal to \a accrual, nobody can do better.
		 *
		 * If \a distance is not null, it is set to the number of moves
		 * until this score is reached, 0 if it is the accrual already,
		 * or to -1 if the files which tell it (.dto) are missing.
		 *
		 * Returns false if the position isn't found.
		 */
		static bool probe(const Chess::Side& side,
				  const Chess::Square& enpassantSq,
				  const PieceList& pieces,
				  int accrual,
				  int* score,
				  int* distance = nullptr);
		/*! Returns \a score in the G convention, eg. "g3.0" or "-g12.5". */
		static QString scoreString(int score);
		/*!
		 * Reads a komi like "3.75", "g3.75" or "-3.75", in quarters of G.
		 *
		 * Returns 0 if there's no komi. If \a ok is not null, it is set
		 * to false if the komi isn't valid, or else to true.
		 */
		static int parseKomi(const QString& str, bool* ok = nullptr);
		/*! Returns a komi given in quarters of G as a string: "g3.75". */
		static QString komiString(int komi);
		/*!
		 * Returns the winner of the \a komi, given in quarters of G, for
		 * a \a score from White's point of view, or a null side if the
		 * score is equal to the komi.
		 */
		static Chess::Side komiWinner(int score, int komi);

	private:
		RmobTablebase();
};

#endif // RMOBTABLEBASE_H
