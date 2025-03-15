/*
 * movegen.h
 *
 *  Created on: Nov 20, 2024
 *      Author: david
 */

#ifndef MOVEGEN_H_
#define MOVEGEN_H_

#include <stdint.h>
#include <stdlib.h>

#include "types.h"
#include "board.h"



int generate(Board* b, Move* m, MovegenData* data);

int generate_captures(Board* b, Move* m, MovegenData* data); //except en-passant

int generate_pawn_moves(Board* b, Move* m, MovegenData* data); //non-promotions non-captures

int generate_promotions(Board* b, Move* m, MovegenData* data); //non-captures

int generate_en_passant(Board* b, Move* m, MovegenData* data);

int generate_non_resets(Board* b, Move* m, MovegenData* data);

int generate_castling(Board* b, Move* m, MovegenData* data);

int generate_resets(Board* b, Move* m, MovegenData* data);

int generate2(Board* b, Move* m, MovegenData* data);

int printMoves(Board* b, Move* m, int count, char* s);

uint64_t perftPrint(Board* b, int n, char* str);

uint64_t perftRoot(Board* b, int n, char* str);

uint64_t perftRoot2(Board* b, int n, char* str);

uint64_t perft(Board* b, int n);

uint64_t perft2(Board* b, int n);


#endif /* MOVEGEN_H_ */
