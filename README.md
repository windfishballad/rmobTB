# rmobTB

Generates reset mobility tablebases for chess endgames, up to 6 pieces, kings included.

Related projects:

- [rmobProbe](https://github.com/windfishballad/rmobProbe) reads the tables, from the command line or from a chess program
- [rmob-verify](https://github.com/windfishballad/rmob-verify) checks them independently of the solver

## Reset mobility

With reset mobility, a side which can't mate still has something to play for: leaving the opponent with as few legal moves as possible.

Reset mobility, also called r-mobility, was created by Aloril of the [TCEC](https://tcec-chess.com), the Top Chess Engine Championship. The TCEC wiki explains it in detail: [R-Mobility](https://wiki.chessdom.org/R-Mobility).

- In each position, the side to play **concedes** a mobility: `G n` if it is in check with n legal moves, `G n.5` if it is not in check. So a mate is `G0.0` and a stalemate `G0.5`.
- The lower the mobility, the better for the opponent, who has **secured** it.
- Captures and pawn moves are **resets**: what was obtained before them is lost.
- The **accrual** is the best mobility obtained by either side since the last reset. If nobody makes progress any more, it is the outcome of the game.

The tables have no 50-move rule. They don't contain positions with castling rights, and ignore en passant: it is up to the probing program to look at the en passant captures, as rmobProbe does.

### Scores

Scores are from the point of view of the side to play, higher is better:

| Score | Written | Meaning |
|---|---|---|
| 127 | `G0.0` | mates |
| 126 | `G0.5` | stalemates the opponent |
| s > 0 | `G` (127 - s) / 2 | secures this mobility, for instance 102 is `G12.5` |
| 0 | | draw |
| s < 0 | `-G` (127 + s) / 2 | concedes this mobility, for instance -102 is `-G12.5` |

### Distances

The accrual is the best mobility obtained by either side since the last reset. The score of a position is the final result with best play. It is not always the accrual: a reset erases the accrual, and the players start again from nothing.

Below, the *good side* is the one which benefits from the score, and the *bad side* is the other one. An accrual is *held* if the good side has secured something at least as good as the score. The bad side can *undo* it, either by a reset or by obtaining something better itself. Conceding even more does not undo anything.

| Number | Meaning | Unit |
|---|---|---|
| total (`dto`) | how long until the score is there for good, through all the resets on the way | moves of the good side |
| `hold` | how long until the accrual held is undone | plies |

The total is 0 only if the score is the accrual and nobody can undo it any more. If the accrual is equal to the score but can still be undone, the total goes on until the same mobility has been obtained again, for the last time.

#### Which move is chosen

The score always comes first: no side gives up a part of it to win time. The rest depends on whether the good side can **force the end**, which means getting the score for good whatever the bad side does, through all the resets.

**Case 1: the good side can force the end.** It takes the shortest total, among the moves after which it still can. The bad side takes the longest total. The total is a guarantee: the good side needs no more moves than that against any defence.

**Case 2: it can't, and it holds an accrual.** Waiting for ever would be possible, so the bad side has to hurry:

1. If the bad side can force the accrual to be undone without giving a forced end, it does so as fast as possible, and the good side delays it as long as possible. A move giving a forced end doesn't count as undoing the accrual, so the good side doesn't try to prevent it.
2. Otherwise the position *yields*: the bad side undoes the accrual as fast as possible although this gives a forced end. This suits the good side, which takes the fastest way too.
3. If the accrual can't even be undone in this way, the bad side *gives up*: it gives a forced end as fast as possible without undoing anything. It could also wait for ever, this is only a convention to give the line an end.

Between moves which are equally fast, the good side takes the shortest total, and the bad side the longest one.

**Case 2 without any accrual held.** There is nothing to undo. The good side takes the shortest total, and the bad side the longest one among the moves which don't give a forced end.

In case 1, `hold` is not a part of the line: it only tells how long the good side could sit on its accrual while still being able to force the end. The files contain it for `rmob-verify`, but the probe program doesn't show it.

#### Examples

| Position | Accrual | Score | Total | Hold | |
|---|---|---|---|---|---|
| `8/6K1/8/8/8/Q7/2k3q1/8 w - - 0 1` | `-G5.5` | `-G5.5` | 7 | | case 1: white could still undo the accrual, but black trades queens and gets `G5.5` for good in 7 moves |
| `8/8/6Q1/3K4/8/5q2/7k/8 w - - 0 1` | `-G5.5` | `-G5.5` | 6 | 11 | case 2, yields: white obtains a queen trade in 11 plies, after which black can force the end |

If the total was 0 because the accrual is already equal to the score, a program stopping there would give black a mobility which white can still erase.

## Build

    make

This needs Linux, clang 18 and a processor with AVX2 and BMI2. BMI2 is slow on AMD processors before Zen 3. On Ubuntu:

    sudo apt install clang-18 llvm-18-linker-tools liblzma-dev libnuma-dev libgoogle-perftools-dev

`make simple` builds a slower program without AVX2, link time optimization or tcmalloc.

### Folders

The folders are given when starting the program. Those which are left out keep their default:

    ./rmobTB --rmob /data/rMob --dto /data/dto --xtra /data/xtra --temp /fast/temp

| Option | Default | Content |
|---|---|---|
| `--rmob` | `/mnt/ssd-0/rMob` | `.rmob` files |
| `--dto` | `/mnt/ssd-1/dto` | `.dto` files |
| `--xtra` | `/mnt/ssd-1/xtra` | `.xtra` files |
| `--temp-rmob` | `/mnt/ssd-1/tempRmob` | uncompressed scores |
| `--temp-dto` | `/mnt/ssd-1/tempDto` | uncompressed distances |
| `--temp-xtra` | `/mnt/ssd-0/tempXtra` | uncompressed extra data, and the logs written while solving |
| `--temp` | | the three temporary folders at once |

They are created if they don't exist, but the folder containing them has to be there. The program prints the folders it uses, and stops if it can't write in one of them. **Use the same options with `resume` as with `generate`.** The defaults are at the beginning of `tbgen.c`.

The temporary folders should be on fast disks. Their files are deleted once no other table needs them.

## Generating

Start `./rmobTB`, with the folders if needed, and type:

| Command | Effect |
|---|---|
| `generate 5` | makes all the tables up to 5 pieces, from nothing |
| `resume 5` | makes only what is missing |
| `quit` | leaves the program |

**`generate` starts everything again and replaces the tables which are already there.** Use `resume` after a crash, a power failure or a full disk, and also to add 5 pieces to finished tables with 4 pieces.

- Finished tables are not made again. In the table which was being made, neither are the pawn patterns already solved.
- The uncompressed files needed are made again from the compressed ones if they are missing, so the temporary folders can be lost.
- `resume` ignores everything older than the last `generate`, whose date is the one of `generation.start` in the `.rmob` folder. Delete this file to accept all the tables.
- If a compressed file is reported as damaged, delete it and use `resume` again.

Statistics are printed after each table.

### Resources

- **Processors.** One thread is started for each processor available, with its memory on the same NUMA node. To use only some of them: `taskset -c 0-63 ./rmobTB`.
- **Memory.** A table is solved one pawn pattern (ranks of the pawns) at a time. This takes 21 bytes for each position of the pattern, for each side to play, and 3 bytes for each position of the patterns reached by a capture or a promotion.
- **Time and size.** All the tables up to 4 pieces take about a minute with 768 threads, and 83 MB on the disk.

## Files

There are 3 files for each material, for instance `KRvKN.rmob`, `KRvKN.dto` and `KRvKN.xtra`, for both sides to play.

| File | Content | Up to 4 pieces |
|---|---|---|
| `.rmob` | score of each position right after a reset | 12 MB |
| `.dto` | distances of each position right after a reset | 33 MB |
| `.xtra` | scores and distances which are different when there is already an accrual | 50 MB |

The `.rmob` files are enough to know the scores right after a reset, which is what a search needs most. They are compressed with pairs of symbols (Re-Pair), so that a single score can be read without decompressing a whole block. The two others are made of independent `.xz` blocks.

The formats are described in `tbcompress.h`, `tbpairs.h` and `tbgen.h`.

## Other commands

These work on a current position, which is the starting position at first:

| Command | Effect |
|---|---|
| `fen <FEN>` | sets the position |
| `printFen` | prints its FEN |
| `display` | prints the board |
| `move e2e4 e7e5` | plays moves |
| `back` | takes back the last move, can be repeated |
| `perft 5` | counts the positions after 5 plies |
| `rootPerft 5` | the same for each move |

FENs have a seventh field, the accrual from the point of view of the side to play, written with a small g:

    rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 -g20.5

Without this field, the accrual is computed as if the position had just been reached by a reset: it is what the side to play concedes. It is not updated by `move`.

## Source

| Files | Content |
|---|---|
| `board`, `movegen` | positions, moves and move generation |
| `tb` | pieces and pawn patterns, position indices, symmetries, order of the tables |
| `tbgen` | the solver |
| `tbxtra` | log of the extra data on disk while solving |
| `tbthreads` | threads which are started once and used for all the work |
| `tbcompress`, `tbpairs` | compressed files |
| `tbresume` | resuming, and safe writing of files |
| `uci` | commands |

## License

MIT, see [LICENSE](LICENSE).
