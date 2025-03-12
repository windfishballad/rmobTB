/*
 * main.c
 *
 *  Created on: Nov 9, 2024
 *      Author: windfishballad
 */


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"
#include "tbgen.h"

int main(int argc, char** argv) {
	printf("Reset mobility tablebase generator by windfishballad\n");
	fflush(stdout);

	initAttacks();
	initZobrist();
	initRegions();
	initInverseMapping();
	fillKingPatterns();
	initCombinatorials();

	fillPawnPatterns();

	initPatterns();
	nThreads = GetCPUCount();
	nCores=nThreads;
	printf("%d CPU detected, setting threads to max by default\n", nThreads);
	threads = (pthread_t*) malloc(nThreads * sizeof(pthread_t));


	prepareFolders();

	printf("Initialization complete\n");
	fflush(stdout);




	uciloop();






	return 0;
}
