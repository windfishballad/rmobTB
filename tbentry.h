/*
 * tbentry.h
 *
 *  Created on: Nov 11, 2024
 *      Author: windfishballad
 */

#ifndef TBENTRY_H_
#define TBENTRY_H_

#include <stdint.h>
#include <stdlib.h>

#include "types.h"
#include "board.h"

typedef struct TBEntry {
	int index;
	int nMoves;
	int isCheck;
	int* children; //indices of all children
	int* resets; //is move to child a reset or not
	int* rMobScore; //rMobScore of position for each accrual between G1.0 end G(nMoves+0.5*inCheck( then -G1.0 and -G(nMoves+0.5*inCheck)
};

#endif /* TBENTRY_H_ */
