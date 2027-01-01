Cute Chess
==========

[![Build Status](https://travis-ci.org/cutechess/cutechess.svg?branch=master)](https://travis-ci.org/cutechess/cutechess) [![AppVeyor Status](https://ci.appveyor.com/api/projects/status/github/cutechess/cutechess)](https://ci.appveyor.com/project/artoj/cutechess) [![Coverity Scan Build Status](https://scan.coverity.com/projects/8561/badge.svg)](https://scan.coverity.com/projects/cutechess-cutechess)

Cute Chess is a graphical user interface, command-line interface and a library
for playing chess. Cute Chess is written in C++ using the [Qt
framework](https://www.qt.io/).

Installing
----------

Binaries for both the GUI and the `cutechess-cli` command-line interface are available [here](https://github.com/cutechess/cutechess/releases)

Compiling
---------

Cute Chess requires Qt 5.7 or greater, a compiler with C++11 support and `qmake`.

In the simplest case you only have to issue:

    $ qmake
    $ make

If you are using the Visual C++ compiler replace `make` with `nmake`.

Documentation is available as Unix manual pages in the `docs/` directory. API
documentation can be built by issuing `make doc-api` (requires [Doxygen](http://www.doxygen.org/)).

Running
-------

The `cutechess-cli` program is run from the command line to play games between
chess engines. For example to play ten games between two Sloppy engines
(assuming `sloppy` is in PATH) with a time control of 40 moves in 60
seconds:

    $ cutechess-cli -engine cmd=sloppy -engine cmd=sloppy -each proto=xboard tc=40/60 -rounds 10

See `cutechess-cli -help` for descriptions of the supported options or manuals
for full documentation.

### Reset mobility games

Reset mobility was invented by Aloril of the TCEC, the Top Chess Engine
Championship: see [R-Mobility](https://wiki.chessdom.org/R-Mobility) on the TCEC
wiki. The generated tablebases can be browsed and downloaded at
[rmob.ai](https://rmob.ai).

In a reset mobility game, a side which can't mate still tries to leave its
opponent with as few legal moves as possible. There are three kinds of games:

| | You give | Engines are told |
|---|---|---|
| Normal chess | nothing | `ucinewgame`, `go ...` |
| Reset mobility | `-rmob` | `ucinewgame rmob`, `go ... rmob` |
| With a komi | the same, and a tag like `[Komi "3.75"]` in the PGN openings | `ucinewgame komi 3.75`, `go ... komi 3.75` |

Cute Chess has the tablebases of up to 3 pieces built in. For example, with
larger ones, which the engines and Cute Chess each read:

    $ TB=/tb/rmob:/tb/dto:/tb/xtra
    $ cutechess-cli -engine name=A cmd=engine1 -engine name=B cmd=engine2 -each proto=uci tc=60+1 option.RmobPath=$TB -rmob -rmobpath $TB -pgnout games.pgn

The score of each game is in the `RmobScore` tag of the PGN file. The engines
need a version which knows `rmob` and `komi`, like
[mobFish](https://github.com/windfishballad/mobFish) and
[mobLa](https://github.com/windfishballad/mobLa).
**The full guide is in [docs/rmob.md](docs/rmob.md).**

Translation
-----------

### Get involved

To help with translations, add a line after the last line of `cutechess.pro`,
in the following format:

    TRANSLATIONS += translations/cutechess_[language_code].ts

Then generate the translation file by running the command:

    $ lupdate cutechess.pro

There will be a new file pending for translation. Edit with Qt Linguist:

    $ linguist translations/cutechess_[language_code].ts

If new strings are added in source code, run `lupdate` to update corresponding
`.ts` files.

### Compiling translations

After finishing translation, generate the binary file with the command:

    $ lrelease translations/cutechess_[language_code].ts

There will be the final `.qm` file for GUI application. Place the GUI
executable under the same path of `translations` directory.

License
-------

Cute Chess is released under the GPLv3+ license except for the components in
the `projects/lib/components` and `projects/gui/components` directories which
are released under the MIT License.

Credits
-------

Cute Chess was written by Ilari Pihlajisto, Arto Jonsson and [contributors](https://github.com/cutechess/cutechess/graphs/contributors)
