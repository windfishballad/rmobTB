# rmobTB
Reset mobility tablebases.

## Generating

Start `./rmobTB` and type:

| Command | Effect |
|---|---|
| `generate 5` | makes all the tables up to 5 pieces, from nothing |
| `resume 5` | makes only what is missing |

Use `resume` after a crash, a power failure or a full disk, and also to add 5 pieces to finished tables with 4 pieces.

- Finished tables are not made again. In the table which was being made, neither are the pawn patterns already solved.
- The uncompressed files needed are made again from the compressed ones if they are missing, so the temporary folders can be lost.
- `resume` ignores everything older than the last `generate`, whose date is the one of `generation.start` in the `.rmob` folder. Delete this file to accept all the tables.
- If a compressed file is reported as damaged, delete it and use `resume` again.
