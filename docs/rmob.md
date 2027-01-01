# Reset mobility (rMob) games

In normal chess, a game without a mate is a draw, and all draws are equal. In a reset mobility game, each of them has a score: a side which can't mate still tries to leave its opponent with as few legal moves as possible.

Cute Chess can play such games, tell the engines about it, stop when nothing better can be reached, and write the score to the PGN file. Reset mobility, or r-mobility, was invented by Aloril of the TCEC: see [R-Mobility](https://wiki.chessdom.org/R-Mobility) on the TCEC wiki. The generated tablebases can be browsed and downloaded at [rmob.ai](https://rmob.ai).

**To play:** [Three kinds of games](#three-kinds-of-games) · [Quick start](#quick-start) · [Graphical interface](#graphical-interface) · [Problems](#problems)

**To understand:** [The score](#the-score) · [Komi](#komi) · [How a game ends](#how-a-game-ends) · [PGN file](#what-is-written-to-the-pgn-file) · [Engines](#engines) · [Limits](#limits)

## Three kinds of games

| | Normal chess | Reset mobility | Reset mobility with a komi |
|---|---|---|---|
| **You give** | nothing | `-rmob` | the same, and openings with a `Komi` tag |
| **Engines are told** | `ucinewgame`<br>`go ...` | `ucinewgame rmob`<br>`go ... rmob` | `ucinewgame komi 3.75`<br>`go ... komi 3.75` |
| **They play for** | win, draw or loss | the best score | a score better than the komi, or as good as it |
| **In the PGN file** | `Result` | `Result`, `RmobScore` | `Result`, `RmobScore`, `Komi`, `KomiResult` |

**The match score is the one of normal chess in all three.** A game which nobody won counts ½ whatever its reset mobility: read `RmobScore` and `KomiResult` in the PGN file for the rest.

## Quick start

You need engines which know reset mobility: [mobFish](https://github.com/windfishballad/mobFish) or [mobLa](https://github.com/windfishballad/mobLa).

**The tablebases of up to 3 pieces are built into Cute Chess**, so nothing has to be installed. The larger ones are recommended, as games can then be stopped earlier, at their best reset mobility. They are `.rmob`, `.dto` and `.xtra` files, made by [rmobTB](https://github.com/windfishballad/rmobTB).

Paths are separated by `:`. They are given twice, as Cute Chess and the engines each read the tablebases on their own: **`-rmobpath` for Cute Chess, `option.RmobPath` for the engines.**

### A reset mobility match

```
TB=/tb/rmob:/tb/dto:/tb/xtra
cutechess-cli \
  -engine name=A cmd=engine1 -engine name=B cmd=engine2 \
  -each proto=uci tc=60+1 option.RmobPath=$TB \
  -rmob -rmobpath $TB \
  -games 2 -rounds 10 -pgnout games.pgn
```

### A match with a komi

There is no komi option. Each opening has its own, in a tag of the PGN file. Here is `komi.pgn`:

```
[Event "?"]
[Komi "3.75"]
[Result "*"]

1. e4 e5 2. Nf3 Nc6 3. Bb5 a6 *
```

To start from the initial position, leave the moves out and only write `*`. Then add the openings to the command above:

```
  -openings file=komi.pgn format=pgn
```

### A normal match with the same engines

Leave `-rmob` out. The engines then play normal chess, even if `option.RmobPath` is set.

### Options

| Option | Effect |
|---|---|
| `-rmob` | Plays reset mobility games. |
| `-rmobpath PATHS` | Folders of the tablebases, separated by `:`. Without it, Cute Chess only has the built-in ones, up to 3 pieces. Without `-rmob`, they are only used to write `rmob=` in the comments of the moves. |
| `-rmobadjudicate` | Ends the game as soon as a position is in the rMob tablebases, with their score with best play. For testing: the games are shorter. Without it, the game goes on until this score is on the board. |
| `-rmobdelay N` | Waits N seconds after each move in rMob tablebase positions, so that spectators can follow engines which move at once. Decimals are allowed. The clocks don't run meanwhile. |

With `-tournamentfile`, these four settings are saved in the file and used again by `-resume`.

## Graphical interface

1. If you have tablebases of more than 3 pieces: in *Tools > Settings*, *General* tab, fill in *Reset mobility tablebases paths*.
2. In the game settings of a new game or a new tournament, tick *Reset mobility*, and set *Delay after each move* if needed.

Once a new game or a new tournament has been opened, a new path applies after a restart. For a komi, use an opening suite in PGN format, as above.

## Problems

| What you see | Why |
|---|---|
| The match doesn't start | No tablebase was found in the folders of `-rmobpath`. Correct them, or leave the option out to play with the built-in tablebases. |
| `The komi is ignored` | The opening has a `Komi` tag, but `-rmob` is missing. |
| `Invalid komi in the opening` | It has to be a multiple of 0.25, between -64 and 64. The game is played without komi. |
| Engines don't seem to care about reset mobility | They don't have `option.RmobPath`, or they are versions which don't know `rmob`: see [Engines](#engines). |
| Games stop before the best score | `-draw` or `-maxmoves` is used: see [Adjudication](#adjudication). |
| `rtb=null` in the PGN file | The engine doesn't report its hits in the reset mobility tablebases. |

## The score

After each move, count the legal moves which are left to the opponent. This is the mobility obtained by the side which has just moved:

| The opponent is | Mobility obtained |
|---|---|
| checkmated | `g0.0` |
| stalemated | `g0.5` |
| in check, with n legal moves | `g` n, for instance `g3.0` |
| not in check, with n legal moves | `g` n + ½, for instance `g12.5` |

- **The lower, the better** for the side which obtained it.
- **A capture or a pawn move is a reset:** what was obtained before is lost, and the count starts again with this move.
- **The accrual** is the best mobility obtained by either side since the last reset. To replace it, the opponent has to do better: as well is not enough.
- **The score of the game** is the accrual at its end, or the mate or stalemate which ended it.

Scores are written from White's point of view: `g3.0` was obtained by White, `-g3.0` by Black. From the best for White to the best for Black:

`g0.0` (White mates) · `g0.5` · `g1.0` · `g1.5` · ... · `-g1.5` · `-g1.0` · `-g0.5` · `-g0.0` (Black mates)

**Example.** White captures a piece, and no other reset follows:

| Move | The opponent has | Accrual |
|---|---|---|
| White captures | 8 moves, not in check | `g8.5`: the count starts again with this move |
| Black | 6 moves, in check | `-g6.0`: Black did better |
| White | 6 moves, in check | `-g6.0`: as well is not enough |
| Black | 20 moves | `-g6.0` |
| White | 4 moves, not in check | `g4.5`: White did better |

If the game ends now, by repetition for instance, its score is `g4.5`.

En passant captures are not counted as legal moves, because the tablebases don't have them.

## Komi

As in Go, a komi compensates for the advantage of the first move. **White has to get a better mobility than the komi, otherwise Black wins it.** If it is negative, Black has to get better, otherwise White wins it.

| Komi | White wins with | Draw with | Black wins with |
|---|---|---|---|
| `3.75` | `g3.5` or lower | never | anything else |
| `3.5` | `g3.0` or lower | exactly `g3.5` | anything else |
| `0.25` | a mate only | never | anything else, a stalemate included |
| `-3.75` | anything else | never | `-g3.5` or lower |
| `-0.25` | anything else, a stalemate included | never | a mate only |

- **"Anything else"** includes any mobility obtained by the other side, and none at all.
- **A quarter komi** (`3.25`, `3.75`...) always gives a winner. **An integer or half komi** (`3.0`, `3.5`...) is a draw if exactly this mobility is obtained.
- **A game won in the usual way,** by a mate or on time for instance, also wins the komi.

### The `Komi` tag

- `3.75`, `g3.75` and `G3.75` are the same, and so are `-3.75` and `-g3.75`.
- Openings without this tag are played without komi. The same file can have both.
- If an opening is repeated with the colours reversed, it keeps its komi. The komi belongs to the colour, not to the engine.
- EPD files can't have a komi.

### What a komi changes

- **For the engines:** they receive `komi` instead of `rmob`.
- **In the PGN file:** the winner of the komi is in its own tag, `KomiResult`. `Result` and the match score don't change.
- **Not the end of the game:** it goes on even if the komi is already decided.

## How a game ends

The rules depend on the number of pieces on the board, kings and pawns included. An **rMob tablebase position** has as many pieces as the largest reset mobility tablebase found, or fewer: with 4-piece tablebases, 4 pieces or fewer, and 3 with only the built-in ones. The Syzygy tablebases don't count here, even if they have more pieces.

| | More pieces | rMob tablebase position |
|---|---|---|
| Checkmate, stalemate | ends the game | ends the game |
| Threefold repetition | ends the game | ends the game |
| Fifty-move rule | ends the game | **ignored** |
| Insufficient material | ends the game | **ignored** |
| Best reset mobility reached | not checked | **ends the game** |

Whichever of these ends it, the game has a reset mobility score: `g0.0` for a mate, `g0.5` for a stalemate, and the accrual in the other cases.

### Best reset mobility reached

In an rMob tablebase position, Cute Chess probes the rMob tablebases after each move. They give the score with best play from both sides, taking the accrual into account.

- **This score is better than what is on the board:** the game goes on, since one side can still improve.
- **It is equal to the accrual:** the objective is reached and nobody can do better. The game is stopped, as it would be by a mate or a stalemate.

**Example.** White can force `g5.5` at best. The game goes on until White leaves Black with 5 legal moves and not in check. It then stops with the result `1/2-1/2` and the comment `Reset mobility g5.5`.

With `-rmobadjudicate` nothing more is played: the first position in the rMob tablebases ends the game, with the score with best play (`RmobScore`), and the result `1-0` or `0-1` if it is a mate. The comment is `Reset mobility tablebases g5.5`.

If a side plays badly, the best score changes, and the game is stopped when the new one is reached. When a forced mate is available, the game goes on until the mate.

If an opening ends in a position where the best score is already reached, the game stops at once, with a warning.

### Order of the checks

After each move, the first of these which applies ends the game:

1. the rules of the game: checkmate, stalemate, fifty moves and insufficient material (outside rMob tablebase positions only), threefold repetition
2. best reset mobility reached (rMob tablebase positions only)
3. adjudication, if it is enabled

Losses on time, illegal moves, resignations and disconnections work as in other games.

### Adjudication

| Option | In reset mobility games |
|---|---|
| `-tb` (Syzygy) | **Only wins and losses are adjudicated.** The other games are played on, for their reset mobility. |
| `-tb` with `-tbdrawonly` | nothing is adjudicated by Syzygy |
| `-draw`, `-resign`, `-maxmoves` | same as in other games, **also in rMob tablebase positions** |

**Don't use `-draw`** if the games must be played to their best reset mobility: the evaluations are often close to zero by then, so it would stop them early. `-maxmoves` can stop them early too. The winner of the komi is then decided by what was obtained so far.

### Syzygy and the fifty-move rule

With `-tb`, a game is stopped as soon as the Syzygy tablebases show that one side wins. Tablebases of up to 7 pieces are supported.

**Give both kinds of Syzygy files, `.rtbw` and `.rtbz`.** With the `.rtbw` files only, some wins are adjudicated later. These files don't tell how long a win takes, so Cute Chess can't know if it comes before the fifty-move rule. It waits for the next capture or pawn move, when the count starts again.

Whether the fifty-move rule exists depends on the **rMob** tablebases, not on the Syzygy ones. For example, with 5-piece rMob and 7-piece Syzygy tablebases:

| Pieces | Fifty-move rule | A win which takes too long for this rule |
|---|---|---|
| 5 or fewer | doesn't exist | is a win |
| 6 or 7 | exists | is not a win: the game goes on |

With `-tbignore50`, Syzygy adjudicates such a win in both cases.

## What is written to the PGN file

`Result` is the usual one: a game which isn't won is `1/2-1/2`, whatever its reset mobility. The score has its own tag, `RmobScore`, written for all the finished games:

```
[Result "1/2-1/2"]
[RmobScore "g5.5"]
[TerminationDetails "Reset mobility g5.5"]
```

| End of the game | `RmobScore` |
|---|---|
| won by White or Black, in any way: mate, time, resignation, adjudication | `g0.0` or `-g0.0` |
| stalemate | `g0.5` or `-g0.5` |
| repetition, fifty moves, insufficient material, or best reset mobility reached | the accrual |
| draw by adjudication (`-draw`, `-maxmoves`) | the score with best play in an rMob tablebase position, otherwise the accrual |

A game which was interrupted has no `RmobScore`.

A game with a komi has two more tags. `Komi` can be read again as an opening, and `KomiResult` is `1-0`, `0-1` or `1/2-1/2`, from the `RmobScore`:

```
[Result "1/2-1/2"]
[Komi "g3.75"]
[RmobScore "g2.5"]
[KomiResult "1-0"]
```

In the comments of the moves, `acc=` and `rmob=` are written **in every game of normal chess or Chess960, with or without `-rmob`**. For `rmob=` in the games without `-rmob`, just give the tablebases with `-rmobpath`. The scores are after the move, from White's point of view and written as in `RmobScore`:

- `acc=` is the accrual, including what the side to play next concedes. It is `0` if there is none.
- `rmob=` is the score with best play from the tablebases, taking the accrual into account. It is followed by the number of moves until this score is reached: `rmob=-g2.0 in 7`, `rmob=g0.0 in 8` for a mate in 8, `in 0` if it is the accrual already. Without the `.dto` files only the score is written, and without the `.xtra` files it is only written right after a capture or a pawn move. It is left out if the position isn't in the tablebases. With `-rmob`, the game ends when it is equal to the accrual. Without it, the fifty-move rule still applies to the game but not to this score.
- After a checkmate or a stalemate, both are its score.
- `rtb=` is the number of reset mobility tablebase hits of the engine, or `null` if it doesn't report them.
- `R50=` stays at 50 in rMob tablebase positions, as the fifty-move rule is ignored.

## Tournament files

With `-tournamentfile`, the reset mobility of the games is also in the JSON files, **in every tournament of normal chess or Chess960, with or without `-rmob`**:

| File | Field | Value |
|---|---|---|
| schedule | `RMobilityResult` | as `RmobScore`, with a capital: `G2.5` or `-G2.5` |
| crosstable | `RMobilityScore` | the sum of the points of the engine |

- **Without `-rmob`**, a draw always has the accrual, never the score of the tablebases.
- **Points of a game:** ½ + ½ × 4^−G for the side which has the better reset mobility, ½ − ½ × 4^−G for the other one. A win is 1 and 0, `G0.5` is 0.75 and 0.25, `G1.0` is 0.625 and 0.375.
- `RMobilityScore` is left out if a finished game has no `RMobilityResult`, for instance when the tournament was started with an older version.

## Engines

Cute Chess tells UCI engines what they play for **twice**: in `ucinewgame` at the start of the game, and at the end of **each** `go` command.

| Game | At the start | Each move |
|---|---|---|
| without `-rmob` | `ucinewgame` | `go wtime 60000 btime 60000` |
| with `-rmob` | `ucinewgame rmob` | `go wtime 60000 btime 60000 rmob` |
| with `-rmob` and a komi | `ucinewgame komi 3.75` | `go wtime 60000 btime 60000 komi 3.75` |

- **`ucinewgame` is the moment to prepare for this kind of game:** clear the hash tables, load another network, and so on. Cute Chess then sends `isready` and waits for `readyok` before it starts the clock.
- **`komi` replaces `rmob`:** they are never sent together. The komi has the sign of the opening, it is not turned to the side to move.
- **A plain `go` means normal chess.** All the draws are equal for the engines then, even if their tablebases are loaded.
- **The accrual is not sent.** Engines find it from the moves of the game, which they receive as usual.
- **Tablebase hits** can be reported with `rmobtbhits` in the `info` lines, like `tbhits` for Syzygy.

### Which engines can play

- **Recent mobFish and mobLa,** see [Quick start](#quick-start).
- **Versions from before January 2027** only know `rmob` and `komi` in `go`, which is enough to play. mobLa then answers `ucinewgame rmob` with an error message and doesn't empty its cache between games. Update it.
- **Even older versions ignore both words.** They play for reset mobility whenever their tablebases are loaded, in normal games too.
- **Other UCI engines** can play, and should ignore the unknown words, as the UCI protocol asks. But they have no reason to look for a better score in a drawn position.
- **Xboard engines** can play too, but are not told anything.

## Limits

- This is made for standard chess.
- Windows builds of Cute Chess don't support it: the reader of the tablebases needs Linux or macOS.
- If a tablebase is missing for a position, or if castling is still possible in it, Cute Chess shows a warning and the game goes on, without the fifty-move rule. Only a mate, a stalemate, a repetition or an adjudication can end it, until a position which is in the tablebases is reached.
