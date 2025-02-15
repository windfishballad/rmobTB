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
char statsPath[1000];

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

	if(stat(statsPath, &s) != 0)
			mkdir(statsPath, 0700);

}

void* threadInitializePattern(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		Board b;
		Move moves[256];
		if(indexToBoard(i, &b, data->pattern, 0))
		{
			data->nLegal += 1;

			int nMoves = generate_resets(&b, moves);

			//Set the rmob at the best value attainable by a reset, it is an alpha which will be updated if a better non-reset is ever encountered

			nMoves += generate_non_resets(&b, moves);

			if(nMoves == 0) //checkmated in 0 or stalemated in 0
			{
				data->pattern->accrual[i] = 1;
				data->pattern->dto[i] = 0;
			}
			else
			{
				data->pattern->accrual[i] = ((uint8_t) nMoves) << 1; //legal moves by white may be > 63, but by black max is 60, so accrual above 63 (in 7 bits) is not relevant
			}


		}
		else
		{
			data->pattern->rmobData[i] = -127;
		}
	}

	return NULL;
}

void initializePattern(ThreadData* data, TBPattern* pattern)
{
	pattern->rmobData = (int8_t*) malloc(pattern->nIndex * sizeof(int8_t));
	pattern->accrual = (uint8_t*) malloc(pattern->nIndex * sizeof(uint8_t));
	pattern->dto = (uint16_t*) malloc(pattern->nIndex * sizeof(uint16_t));
	pattern->xtraData = (char**) malloc(pattern->nIndex * sizeof(char*));
	pattern->stats = (TBStats*) calloc(1, sizeof(TBStats));




	uint64_t indexPerThread = pattern->nIndex / ((uint64_t) nThreads);
	uint64_t residual = pattern->nIndex % ((uint64_t) nThreads);

	for(uint64_t i=0; i<residual;i++)
	{
		(data+i)->nIndices = indexPerThread + 1;
		(data+i)->firstIndex = i * (indexPerThread + 1);
		(data+i)->pattern = pattern;
		memset(&((data+i)->stats),0,sizeof(TBStats));
	}

	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->nIndices = indexPerThread + 1;
		(data+i)->firstIndex = residual * (indexPerThread + 1) + i * indexPerThread;
		(data+i)->pattern = pattern;
		memset(&((data+i)->stats),0,sizeof(TBStats));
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

void copyData(ThreadCopyData* data)
{
	for(int i=0; i<nThreads;i++)
	{
		pthread_create((threads+i), NULL, threadCopyData, (void*) (data+i));
	}
	for(int i=0; i<nThreads; i++)
	{
		pthread_join(threads[i], NULL);
	}

}

void* threadCopyData(void* arg)
{
	ThreadCopyData* data = (ThreadCopyData*) arg;

	memcpy(&(data->data2->pattern->rmobData[data->data2->firstIndex]),&(data->data1->pattern->rmobData[data->data1->firstIndex]),data->data1->nIndices * sizeof(int8_t));
	memcpy(&(data->data2->pattern->dto[data->data2->firstIndex]),&(data->data1->pattern->dto[data->data1->firstIndex]),data->data1->nIndices * sizeof(uint16_t));
	memcpy(&(data->data2->pattern->accrual[data->data2->firstIndex]),&(data->data1->pattern->accrual[data->data1->firstIndex]),data->data1->nIndices * sizeof(uint8_t));
	memcpy(&(data->data2->pattern->xtraData[data->data2->firstIndex]),&(data->data1->pattern->xtraData[data->data1->firstIndex]),data->data1->nIndices * sizeof(char*));

	return NULL;
}


void freeXtraData(ThreadData* data)
{
	for(int i=0; i<nThreads;i++)
		{
			pthread_create((threads+i), NULL, threadFreeXtraData, (void*) (data+i));
		}
		for(int i=0; i<nThreads; i++)
		{
			pthread_join(threads[i], NULL);
		}
}

void* threadFreeXtraData(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		free(data->pattern->xtraData[i]);

	return NULL;
}

void updatePatternStatistics(ThreadData* data)
{
	for(int j=0; j < nThreads; j++)
	{
		data->pattern->nLegal += (data+j)->nLegal;

		for(int i=0; i<254;i++)
		{
			data->pattern->stats->positionsPerScore[i] += (data+j)->stats.positionsPerScore[i];
			for(int k=0; k<2048; k++)
				data->pattern->stats->positionsPerFullScore[i][k] += (data+j)->stats.positionsPerFullScore[i][k];
			if((data+j)->stats.longestPerScore[i] > data->pattern->stats->longestPerScore[i])
			{
				data->pattern->stats->longestPerScore[i] = (data+j)->stats.longestPerScore[i];
				strcpy(data->pattern->stats->longestFenPerScore[i], (data+j)->stats.longestFenPerScore[i]);
			}
		}
		if((data+j)->stats.maxStatus > data->pattern->stats->maxStatus)
		{
			data->pattern->stats->maxStatus = (data+j)->stats.maxStatus;
			strcpy(data->pattern->stats->maxStatusFen, (data+j)->stats.maxStatusFen);
		}
	}
}

void printFileStats(TBFile* file)
{
	char buffer[100];
	int step = file->symmetric ? 1 : 2;

	for(int j=0; j<step; j++)
	{
		printf("File : %s\n\n---------------\n", file->pattern);
		printf(j ? "White to play : ": "Black to Play");
		printf("%" PRIu64 " legal positions\n", file->nLegal[j]);
		for(int i=1; i<256; i++)
		{
			if(file->stats[j]->positionsPerScore[i] > 0)
			{
				printRmob(buffer, j ? rMobFromEncode(i) : -rMobFromEncode(i));
				printf("%s : %" PRIu64 "positions\n", buffer, file->stats[j]->positionsPerScore[i]);

			}
		}
	}
}

void processFile(TBFile* file)
{

	//Initialize stats

	printf("Working on pattern : %s\n", file->pattern);

	for(int j=0; j<2; j++)
	{
		file->stats[j] = (TBStats*) calloc(1, sizeof(TBStats));
	}



	ThreadData* data[2]; //White to play and black to play

	for(int j=0; j<2; j++)
	{
		data[j] = (ThreadData*) calloc(nThreads, sizeof(ThreadData));
	}



	ThreadCopyData* dataForCopy = NULL;

	if(file->symmetric)
	{
		dataForCopy = (ThreadCopyData*) malloc(nThreads * sizeof(ThreadCopyData));
		for(int i=0; i < nThreads; i++)
		{
			dataForCopy[i].data1 = &(data[0][i]);
			dataForCopy[i].data2 = &(data[1][i]);
		}
	}

	printf("I am here\n");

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

		for(int j=0; j<step; j++)
		{
			initializePattern(data[j], patterns[j]);
		}

		if(step == 1) //symmetric file
			copyData(dataForCopy);

		//Update the pattern statistics

		for(int j=0; j<step; j++)
			updatePatternStatistics(data[j]);

		//Update the file statistics

		for(int j=0; j < step; j++)
		{
			file->nLegal[j] += patterns[j]->nLegal;

			for(int l=0; l<254;l++)
			{
				file->stats[j]->positionsPerScore[l] += patterns[j]->stats->positionsPerScore[l];
				for(int k=0; k<2048; k++)
					file->stats[j]->positionsPerFullScore[l][k] += patterns[j]->stats->positionsPerFullScore[l][k];
				if(patterns[j]->stats->longestPerScore[l] > file->stats[j]->longestPerScore[l])
				{
					file->stats[j]->longestPerScore[l] = patterns[j]->stats->longestPerScore[l];
					strcpy(file->stats[j]->longestFenPerScore[l], patterns[j]->stats->longestFenPerScore[l]);
				}
			}
			if(patterns[j]->stats->maxStatus > file->stats[j]->maxStatus)
			{
				file->stats[j]->maxStatus = patterns[j]->stats->maxStatus;
				strcpy(file->stats[j]->maxStatusFen, patterns[j]->stats->maxStatusFen);
			}
		}

		//Free the pattern allocated memory
		for(int j=0; j<2; j++)
		{
			free(patterns[j]->rmobData);
			free(patterns[j]->accrual);
			free(patterns[j]->dto);
			free(patterns[j]->stats);
			freeXtraData(data[j]);
		}


	}

	//Free the file allocated memory
	for(int j=-0; j<2; j++)
		free(data[j]);

	if(file->symmetric)
		free(dataForCopy);

	printFileStats(file);

}

void printRmob(char* res, int8_t rMob)
{
	char* ptr=res;

	if(rMob<0)
	{
		*(ptr++)='-';
		*(ptr++)='G';
		*ptr='\0';
		int usedRMob = 63 - (126+rMob)/2;
		sprintf("%d", &(res[strlen(res)]), usedRMob);
		strcat(res,".");
		int residual = ((126+usedRMob) % 2) ? 5 : 0;
		sprintf("%d", &(res[strlen(res)]), residual);

	}
	else
	{
		*(ptr++)='G';
		int usedRMob = 63 - (126-rMob)/2;
		sprintf("%d", &(res[strlen(res)]), usedRMob);
		strcat(res,".");
		int residual = ((126-usedRMob) % 2) ? 5 : 0;
		sprintf("%d", &(res[strlen(res)]), residual);
	}
}
