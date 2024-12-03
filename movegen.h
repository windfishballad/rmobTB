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

int generate(Board* b, Move* m);

int printMoves(Board* b, Move* m, int count, char* s);

uint64_t perftPrint(Board* b, int n, char* str);

uint64_t perftRoot(Board* b, int n, char* str);

uint64_t perft(Board* b, int n);


#endif /* MOVEGEN_H_ */
