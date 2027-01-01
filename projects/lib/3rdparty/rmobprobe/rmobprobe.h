/*
 * rmobprobe.h - probing of reset mobility tablebases (.rmob, .dto and .xtra files made by rmobTB)
 *
 * Can be included from C or C++. rmob_init, rmob_add and rmob_free must not run at the same time as anything else, the probe
 * functions can be called from any number of threads.
 *
 * SCORES are from the point of view of the side to play, from -127 to 127, higher is better:
 *    127  delivers mate              -127  gets mated
 *    126  delivers stalemate         -126  gets stalemated
 *    s>0  secures a reset mobility of (127 - s) / 2, for instance 102 is G12.5
 *    s<0  concedes a reset mobility of (127 + s) / 2, for instance -102 is -G12.5
 *      0  draw
 * A side to play with n legal moves concedes G n if it is in check and G n.5 otherwise.
 *
 * DTO is the number of moves to the outcome (mate, stalemate or the position setting the mobility), counted in moves of
 * the side which benefits from it. Moves made before and after a reset are added up.
 * If nobody makes progress, the accrual stands. So with best play, the side for which the score is better than the current
 * accrual goes for the shortest distance, and the other side for the longest one. This can change along the line.
 */

#ifndef RMOBPROBE_H_
#define RMOBPROBE_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define RMOB_API __attribute__((visibility("default")))
#else
#define RMOB_API
#endif

#define RMOB_MAX_PIECES 6
#define RMOB_MAX_ACCRUAL 125

/* Squares are numbered a1 = 0, b1 = 1, ..., h8 = 63, as in Stockfish */

typedef struct RmobPosition
{
	uint64_t white, black; /* occupied by each side */
	uint64_t kings, queens, rooks, bishops, knights, pawns; /* both sides */
	int black_to_play; /* 0 or 1 */
	int ep_square; /* square behind a pawn which has just moved by two squares, 0 or 64 if none */
	int castling; /* anything but 0 if a castling right is left: such positions are not in the tables */
} RmobPosition;

/*
 * Opens all the tables found in a list of folders separated by ':'. The three kinds of files can be in different folders.
 * Replaces the tables opened by a previous call. Returns the number of pieces of the largest table, 0 if there is none.
 */
RMOB_API int rmob_init(const char* paths);

/*
 * Adds a table which is already in memory, for instance embedded in the program. name is the one of its file, like
 * "KQvK.rmob". Does nothing if this file has already been opened, so call it after rmob_init, with "" if there is no folder.
 * data is not copied: it has to stay in memory until rmob_free or the next rmob_init.
 * Returns the number of pieces of the table, 0 if it is not a valid one.
 */
RMOB_API int rmob_add(const char* name, const void* data, size_t size);

RMOB_API void rmob_free(void);

/*
 * The probe functions return 1 on success, and 0 without changing the results if the position is not covered: missing or
 * corrupted file, too many pieces, castling rights, illegal position.
 */

/* Score of a position right after a reset (capture or pawn move). Uses the .rmob file. */
RMOB_API int rmob_probe(const RmobPosition* position, int* rmob);

/* Score and distance to outcome of a position right after a reset. Uses the .rmob and .dto files. */
RMOB_API int rmob_probe_dto(const RmobPosition* position, int* rmob, int* dto);

/*
 * Score and distance to outcome of a position reached with an accrual, the best mobility obtained by either side since the
 * last reset. Uses the .xtra and .rmob files, and also the .dto file if dto is needed.
 * dto can be NULL if it is not needed, the .dto file is not used then. If the accrual itself is the outcome, dto is 0.
 *
 * accrual is on the same scale as the scores, from the point of view of the side to play: positive if the side to play has
 * secured it, negative if it has conceded it, 0 if there is none, and no more than RMOB_MAX_ACCRUAL in absolute value.
 * The mobility of the probed position itself does not need to be included, the tables take care of it.
 *
 * To maintain it: start from 0 at each reset. In each position (including the first one after the reset), if the side to
 * play has n < 64 legal moves, let c = 127 - 2 * n - (in check ? 0 : 1), and if c > |accrual| then accrual = -c. Change its sign after
 * each move. If a legal en passant capture is available the last move was a reset, so accrual has to be 0.
 */
RMOB_API int rmob_probe_seasoned(const RmobPosition* position, int accrual, int* rmob, int* dto);

#ifdef __cplusplus
}
#endif

#endif /* RMOBPROBE_H_ */
