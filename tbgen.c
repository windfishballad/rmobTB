/*
 * tbgen.c
 *
 *  Created on: Feb 9, 2025
 *      Author: david
 */


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"
#include "movegen.h"
#include "tbgen.h"

char rmobPath[1000];
char dtoPath[1000];
char xtraPath[1000];
char tempPath[1000];

void prepareFolders()
{
	strcpy(rmobPath, "/home/david/dev/rmobTB/rMob");
	strcpy(dtoPath, "/home/david/dev/rmobTB/dto");
	strcpy(xtraPath, "/home/david/dev/rmobTB/rMob");
	strcpy(tempPath, "/home/david/dev/rmobTB/temp");


	struct stat s;

	if(stat(rmobPath, &s) != 0)
		mkdir(rmobPath, 0700);


	if(stat(dtoPath, &s) != 0)
		mkdir(dtoPath, 0700);


	if(stat(xtraPath, &s) != 0)
		mkdir(xtraPath, 0700);

	if(stat(tempPath, &s) != 0)
		mkdir(tempPath, 0700);

}

void* threadInitializePattern(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		Board b;
		Move moves[]
		if(indexToBoard(i, &b, data->pattern, 0))
		{
			data->nLegal += 1;

			int nMoves = generate_resets(&b);

			//Set the rmob at the best value attainable by a reset, it is an alpha which will be updated if a better non-reset is ever encountered

			nMoves += generate_non_resets(&b);

			if(nMoves == 0) //checkmated in 0 or stalemated in 0
			{
				pattern->accrual[i] = 1;
				pattern->dto[i] = 0;
			}
			else
			{
				pattern->accrual[i] = ((uint8_t) nMoves) << 1; //legal moves by white may be > 63, but by black max is 60, so accrual above 63 (in 7 bits) is not relevant
				pattern->xtraData[i] = malloc(7 * sizeof(char)); //for now space to contain rmob and DTO for accruals at -G1.0 and 1.0
			}


		}
		else
		{
			data->pattern->rmobData[i] = -127;
		}
	}
}

void initializePattern(ThreadData* data, TBPattern* pattern)
{
	pattern->rmobData = (int8_t*) malloc(pattern->nIndex * sizeof(int8_t));
	pattern->accrual = (uint8_t*) malloc(pattern->nIndex * sizeof(uint8_t));
	pattern->dto = (uint16_t*) malloc(pattern->nIndex * sizeof(uint16_t));
	pattern->xtraData = (char**) malloc(pattern->nIndex * sizeof(char*));

	uint64_t indexPerThread = file->nIndex / ((uint64_t) nThreads);
	uint64_t residual = file->nIndex % ((uint64_t) nThreads);

	for(uint64_t i=0; i<residual;i++)
	{
		(data+i)->nIndices = indexPerThread + 1;
		(data+i)->firstIndex = i * (indexPerThread + 1);
		(data+i)->pattern = pattern;
	}

	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->nIndices = indexPerThread + 1;
		(data+i)->firstIndex = residual * (indexPerThread + 1) + i * indexPerThread;
		(data+i)->pattern = pattern;
	}

	for(int i=0; i<nThreads; i++)
	{
		pthread_create(threads+i, NULL, threadInitializePattern, (void*) (data+i));
	}

	for(int i=0; i<nThreads; i++)
	{
		pthread_join(threads[i], NULL);
	}
}

void ProcessFile(TBFile* file)
{

	//Initialize stats

	memset(&(file->stats), 0, 2*sizeof(TBStats));

	ThreadData data[2]; //White to play and black to play

	memset(&(data[0]),0,2 * sizeof(ThreadData));



	//Descent over patterns, 1 step if symmetric, 2 steps if not symmetric

	int step = file->symmetric? 1 : 2;

	for(int i=0; i < file->nPatterns; i+=step)
	{

		TBPattern* patterns[2]; //White to play and black to play
		patterns[0] = TBPatterns[file->patternKeys[i]];
		if(file->symmetric)
		{
			patterns[1] = (TBPattern*) malloc(sizeof(TBPattern));
			memcpy(patterns[1],patterns[0],sizeof(TBPattern));
		}
		else
		{
			patterns[1] = TBPatterns[file->patternKeys[i+1]];
		}

		//Initialize data for the TBPatterns

		for(int j=0; j<2; j++)
		{
			initializePattern(&(data[j]), patterns[j]);
		}


	}


}
