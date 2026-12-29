# Reset mobility (rMob) games

In a reset mobility game, a side which can't mate still has something to play for: leaving the opponent with as few legal moves as possible. Cute Chess can play such games to their end with the reset mobility tablebases, and writes their score to the PGN file.

Reset mobility, or r-mobility, was created by Aloril of the TCEC. The TCEC wiki explains it in detail: [R-Mobility](https://wiki.chessdom.org/R-Mobility).

Contents: [The score](#the-score) · [Options](#options) · [Komi](#komi) · [How a game ends](#how-a-game-ends) · [PGN output](#pgn-output) · [Engines](#engines) · [Limits](#limits)

## The score

In each position, the side to move concedes a mobility to its opponent:

| Side to move | Mobility |
|---|---|
| in check, with n legal moves | `g` n, for instance `g3.0` |
| not in check, with n legal moves | `g` n + ½, for instance `g12.5` |
| checkmated | `g0.0` |
| stalemated | `g0.5` |

- **The lower, the better** for the side which obtained it.
- **Captures and pawn moves are resets:** what was obtained before them is lost.
- **The accrual** is the best mobility obtained by either side since the last reset. The first side to obtain it keeps it: the opponent has to do better, not as well.

Scores are written from White's point of view. `g3.0` means that White left Black in check with 3 legal moves, and `-g3.0` that Black did it to White.

En passant captures are not counted as legal moves, because the tablebases don't have them.

## Options

### Command line

| Option | Effect |
|---|---|
| `-rmob` | Plays reset mobility games. Needs `-rmobpath`. |
| `-rmobpath PATHS` | Folders of the `.rmob`, `.dto` and `.xtra` files, separated by `:` |
| `-rmobdelay N` | Waits N seconds after each move in tablebase positions, so that spectators can follow engines which move at once. Decimals are allowed. The clocks don't run meanwhile. |

For example:

```
cutechess-cli \
  -engine cmd=engine1 option.RmobPath=/tb/rmob:/tb/dto:/tb/xtra \
  -engine cmd=engine2 option.RmobPath=/tb/rmob:/tb/dto:/tb/xtra \
  -each proto=uci tc=60+1 \
  -rmob -rmobpath /tb/rmob:/tb/dto:/tb/xtra -rmobdelay 2 \
  -games 2 -rounds 10 -pgnout games.pgn
```

The match doesn't start if no tablebase is found in these folders. With `-tournamentfile`, the three settings are saved in the file and used again by `-resume`.

### Graphical interface

1. In *Tools > Settings*, *General* tab, fill in *Reset mobility tablebases paths*.
2. In the game settings of a new game or a new tournament, tick *Reset mobility*, and set *Delay after each move* if needed.

The *Reset mobility* box can't be ticked until tablebases are found.

## Komi

As in Go, a komi compensates for the advantage of the first move. **White has to get a better mobility than the komi, otherwise Black wins it.**

| Komi | White wins with | Draw with | Black wins with |
|---|---|---|---|
| `3.75` | `g3.5` or lower | never | anything else |
| `3.5` | `g3.0` or lower | exactly `g3.5` | anything else |
| `0.25` | a mate only | never | anything else, all the draws included |
| `-3.75` | anything else | never | `-g3.5` or lower |
| `-0.25` | anything else, all the draws included | never | a mate only |

- **A quarter komi** (`3.25`, `3.75`...) always gives a winner. **An integer or half komi** (`3.0`, `3.5`...) gives a draw if White gets exactly this mobility.
- **A negative komi** swaps the sides: Black has to get a better mobility than the komi, otherwise White wins.
- With a positive komi, Black wins with anything else: a mobility obtained by Black, whichever it is, or one obtained by White which is not good enough.
- A game won in the usual way, by a mate for instance, also wins the komi.

### Playing with a komi

There is no option for it. The komi comes from the **`Komi` tag of the opening**, in the PGN file given to `-openings`, so each opening can have its own:

```
[Event "?"]
[Komi "3.75"]
[Result "*"]

1. e4 e5 2. Nf3 Nc6 3. Bb5 a6 *
```

```
cutechess-cli ... -rmob -rmobpath /tb/rmob:/tb/dto:/tb/xtra -openings file=openings.pgn format=pgn
```

- An opening without this tag is played without komi.
- `3.75`, `g3.75` and `G3.75` are the same, and `-3.75` and `-g3.75` too. It has to be a multiple of 0.25, between -64 and 64. Otherwise there is a warning, and the game is played without komi.
- An opening which is repeated with the colours reversed keeps its komi. It always applies to the side which plays White.
- The tag is ignored, with a warning, if `-rmob` is not used.
- For a game from the starting position, leave the moves out and only write `*`.
- It works in the same way for the opening suites of the graphical interface. EPD files can't have a komi.

### What changes in the game

- **The usual result doesn't change:** `Result` and the match standings are those of a game without komi. The winner of the komi is written to its own tag, `KomiResult`.
- **The game doesn't end earlier,** even if the komi is already decided: see below.
- **The engines are told the komi,** see [Engines](#engines).

## How a game ends

The rules depend on the number of pieces on the board, kings and pawns included. A **tablebase position** has as many pieces as the largest tablebase found, or fewer: with 4-piece tablebases, 4 pieces or fewer.

| | More pieces | Tablebase position |
|---|---|---|
| Checkmate, stalemate | ends the game | ends the game |
| Threefold repetition | draw | draw |
| Fifty-move rule | draw | **ignored** |
| Insufficient material | draw | **ignored** |
| Best reset mobility reached | not checked | **ends the game** |

### Best reset mobility reached

In a tablebase position, Cute Chess probes the tablebases after each move. They give the score with best play from both sides, taking the accrual into account.

- **This score is better than what is on the board:** the game goes on, since one side can still improve.
- **It is equal to the accrual:** the objective is reached and nobody can do better. The game is stopped, as it would be by a mate or a stalemate.

For example, White can force `g5.5` at best. The game goes on until White leaves Black with 5 legal moves and not in check. It then stops with the result `1/2-1/2` and the comment `Reset mobility g5.5`.

If a side plays badly, the best score changes, and the game is stopped when the new one is reached. When a forced mate is available, the game goes on until the mate.

If an opening ends in a position where the best score is already reached, the game stops at once, with a warning.

### Order of the checks

After each move, the first of these which applies ends the game:

1. the rules of the game: checkmate, stalemate, fifty moves and insufficient material (outside tablebase positions only), threefold repetition
2. best reset mobility reached (tablebase positions only)
3. adjudication, if it is enabled

Losses on time, illegal moves, resignations and disconnections work as in other games.

### Adjudication

| Option | In reset mobility games |
|---|---|
| `-tb` (Syzygy) | **Only wins and losses are adjudicated.** Draws are played on, since they are not all worth the same. |
| `-tb` with `-tbdrawonly` | nothing is adjudicated by Syzygy |
| `-draw`, `-resign`, `-maxmoves` | same as in other games, **also in tablebase positions** |

**Don't use `-draw`** if the games must be played to their best reset mobility: the evaluations are often close to zero by then, so it would stop them early. `-maxmoves` can stop them early too. The winner of the komi is then decided by what was obtained so far.

With `-tb`, the Syzygy files available matter:

- **With the DTZ files (`.rtbz`),** wins and losses are adjudicated after any move.
- **With the WDL files only (`.rtbw`),** they are adjudicated after any move in tablebase positions. With more pieces, only when the fifty-move counter is 0, that is after a capture or a pawn move.

As usual, a win which the fifty-move rule prevents is not a win, except in tablebase positions, where this rule doesn't exist, or with `-tbignore50`.

## PGN output

The usual result doesn't change: a game which isn't won is `1/2-1/2`, whatever its reset mobility. The score has its own tag, written for all the finished games, wherever they ended:

```
[Result "1/2-1/2"]
[RmobScore "g5.5"]
[TerminationDetails "Reset mobility g5.5"]
```

| End of the game | `RmobScore` |
|---|---|
| won by White or Black, in any way: mate, time, resignation, adjudication | `g0.0` or `-g0.0` |
| stalemate | `g0.5` or `-g0.5` |
| other draws by the rules, or best reset mobility reached | the accrual |
| draw by adjudication | the score with best play in a tablebase position, otherwise the accrual |

A game which was interrupted has no `RmobScore`.

A game with a komi has two more tags. `Komi` can be read again as an opening, and `KomiResult` is `1-0`, `0-1` or `1/2-1/2`, from the `RmobScore`:

```
[Result "1/2-1/2"]
[Komi "g3.75"]
[RmobScore "g2.5"]
[KomiResult "1-0"]
```

In the comments of the moves:

- `rtb=` is the number of reset mobility tablebase hits of the engine, or `null` if it doesn't report them.
- `R50=` stays at 50 in tablebase positions, as the fifty-move rule is ignored.

## Engines

- **Cute Chess tells UCI engines what they play for** at the end of each `go` command:

  | Game | Command |
  |---|---|
  | without `-rmob` | `go wtime 60000 btime 60000` |
  | with `-rmob` | `go wtime 60000 btime 60000 rmob` |
  | with `-rmob` and a komi | `go wtime 60000 btime 60000 komi 3.75` |

  `komi` replaces `rmob`, they are never sent together. With a plain `go`, engines which know reset mobility play normal chess, even if their tablebases are loaded: all the draws are equal.
- **Use versions of the engines which know these words.** Older versions of [mobFish](https://github.com/windfishballad/Stockfish/tree/rMob) and [lc0](https://github.com/windfishballad/lc0/tree/rMob-bt6) ignore `rmob`, and play for reset mobility whenever their tablebases are loaded, in any game. Other engines should ignore them, as the UCI protocol asks for unknown tokens. Xboard engines don't receive them.
- **The tablebases of the engines are set separately,** with their own option: `RmobPath` in the example above. `-rmobpath` is only for Cute Chess.
- Engines don't need to know reset mobility to play. But an engine which doesn't has no reason to look for a better one in a drawn position.
- The accrual is not sent to the engines. They can find it from the moves of the game, which they receive as usual.
- UCI engines report their tablebase hits with `rmobtbhits` in the `info` lines, like `tbhits` for Syzygy.

## Limits

- This is made for standard chess.
- If a tablebase is missing for a position, or if castling is still possible in it, Cute Chess shows a warning and the game goes on, without the fifty-move rule. Only a mate, a stalemate, a repetition or an adjudication can end it, until a position which is in the tablebases is reached.
- Once tablebases are loaded in the graphical interface, a new path applies after a restart.
