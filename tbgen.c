/*
 * tbgen.c
 *
 *  Created on: Feb 9, 2025
 *      Author: david
 */

#define _GNU_SOURCE

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sched.h>
#include <sys/mman.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"
#include "movegen.h"
#include "tbgen.h"

char rmobPath[1000];
char dtoPath[1000];
char xtraPath[1000];
char tempRmobPath[1000];
char tempDtoPath[1000];
char tempXtraPath[1000];

void prepareFolders()
{

	strcpy(rmobPath, "/mnt/ssd-0/rMob");
	strcpy(dtoPath, "/mnt/hdd-0/dto");
	strcpy(xtraPath, "/mnt/hdd-1/xtra");
	strcpy(tempRmobPath, "/mnt/ssd-0/tempRmob");
	strcpy(tempDtoPath, "/mnt/ssd-1/tempDto");
	strcpy(tempXtraPath, "/mnt/ssd-0/tempXtra");


	/*
	strcpy(rmobPath, "/home/david/dev/rmobTB/rMob");
	strcpy(dtoPath, "/home/david/dev/rmobTB/dto");
	strcpy(xtraPath, "/home/david/dev/rmobTB/xtra");
	strcpy(tempRmobPath, "/home/david/dev/rmobTB/temp");
	strcpy(tempDtoPath, "/home/david/dev/rmobTB/temp");
	strcpy(tempXtraPath, "/home/david/dev/rmobTB/temp");
	*/

	struct stat s;

	if(stat(rmobPath, &s) != 0)
		mkdir(rmobPath, 0777);


	if(stat(dtoPath, &s) != 0)
		mkdir(dtoPath, 0777);

	if(stat(xtraPath, &s) != 0)
		mkdir(xtraPath, 0777);

	if(stat(tempRmobPath, &s) != 0)
		mkdir(tempRmobPath, 0777);

	if(stat(tempDtoPath, &s) != 0)
			mkdir(tempDtoPath, 0777);

	if(stat(tempXtraPath, &s) != 0)
				mkdir(tempXtraPath, 0777);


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
			data->unset +=1;
			data->pattern->dto[i]=0;
			data->pattern->dtos[0][i]=0;
			data->pattern->dtos[1][i]=0;

			uint8_t nLegal = 0, nResets = 0;

			int nMoves = generate_resets(&b, moves);

			data->pattern->rmobData[i] = -127; //prior alpha is checkmated


			//Set the rmob at the best value attainable by a reset, it is an alpha which will be updated if a better non-reset is ever encountered

			for(int j=0; j<nMoves; j++)
			{
				if(makeMove(&b,&(moves[j])))
				{
					nLegal += 1;
					nResets +=1;

					int flip = 0;

					int key = TBKey(&b, &flip);

					Board b2;

					if(flip)
						inverseColors(&b,&b2);
					else
						copyBoard(&b,&b2);

					b2.epSquare = 0;

					uint64_t index = TBPatterns[key]->pawnful ? boardToIndexPawnful(&b2, TBPatterns[key], boardToIndex) : boardToIndexPawnless(&b2, TBPatterns[key], boardToIndex);

					int8_t candidateRmob = - TBPatterns[key]->rmobData[index];

					uint16_t candidateDto = (candidateRmob > 0) ? (TBPatterns[key]->dto[index] + 1) : TBPatterns[key]->dto[index];



					if(b.epSquare)
					{
						Move epMoves[2];
						int nep = generate_en_passant(&b, epMoves);

						for(int mep=0; mep < nep; mep++)
						{
							if(makeMove(&b, &epMoves[mep]))
							{
								key = TBKey(&b, &flip);
								if(flip)
									inverseColors(&b,&b2);
								else
									copyBoard(&b,&b2);

								index = boardToIndexPawnful(&b2, TBPatterns[key], boardToIndex);

								int8_t newCandidateRmob = TBPatterns[key]->rmobData[index];
								uint16_t newCandidateDto = TBPatterns[key]->dto[index] + 1;

								if(greaterOrEqual(candidateRmob, candidateDto, newCandidateRmob, newCandidateDto))
								{
									candidateRmob = newCandidateRmob;
									candidateDto = newCandidateDto;
								}

								undoMove(&b, &epMoves[mep]);
							}
						}
					}

					if(greaterOrEqual(candidateRmob, candidateDto, data->pattern->rmobData[i], data->pattern->dto[i]))
					{
						data->pattern->rmobData[i] = candidateRmob;
						data->pattern->dto[i] = candidateDto;
					}

					undoMove(&b, &(moves[j]));
				}
			}


			nMoves = generate_non_resets(&b, moves);


			for(int j=0; j<nMoves;j++)
			{
				if(moves[j].safe)
					nLegal++;
				else
				{
					if(makeMove(&b,&moves[j]))
					{
						nLegal++;
						undoMove(&b, &moves[j]);
					}
				}
			}


			if(nLegal == 0) //checkmated in 0 or stalemated in 0
			{
				data->pattern->accrual[i] = 1;
				int8_t rMob = b.checkers ? -127 : -126;
				data->stats.positionsPerScore[encodeFromRmob(rMob)]+=1;
				data->stats.positionsPerFullScore[encodeFromRmob(rMob)][0]+=1;
				data->pattern->rmobData[i] = rMob;
				data->pattern->dto[i] = 6144;
				data->unset -= 1;
			}
			else if(!(nLegal > nResets)) //Position value is its best reset
			{
				data->pattern->accrual[i] = 1 + (((nLegal < 64u) ? nLegal : 63u) << 1);
				data->pattern->dto[i] += 6144;
				data->stats.positionsPerScore[encodeFromRmob(data->pattern->rmobData[i])]+=1;
				data->stats.positionsPerFullScore[encodeFromRmob(data->pattern->rmobData[i])][data->pattern->dto[i]&2047]+=1;
			}
			else
			{
				data->pattern->accrual[i] = ((nLegal < 64u) ? nLegal : 63u) << 1; //legal moves by white may be > 63, but by black max is 60, so accrual above 63 (in 7 bits) is not relevant
			}
		}
		else
		{
			data->pattern->rmobData[i] = -128;
			data->pattern->accrual[i] = 1;
			data->pattern->dto[i] = 0;
		}
		data->pattern->rmobs[0][i] = data->pattern->rmobData[i];
		data->pattern->rmobs[1][i] = data->pattern->rmobData[i];
		data->pattern->dtos[0][i] = data->pattern->dto[i] & 2047;
		data->pattern->dtos[1][i] = data->pattern->dto[i] & 2047;

	}

	return NULL;
}

void initializePattern(ThreadData* data, TBPattern* pattern)
{
	pattern->nLegal = 0;

	pattern->rmobData = (int8_t*) aligned_alloc(1<<21, pattern->nIndex * sizeof(int8_t));
	pattern->accrual = (uint8_t*) aligned_alloc(1 << 21, pattern->nIndex * sizeof(uint8_t));
	pattern->dto = (uint16_t*) aligned_alloc(1 << 21, pattern->nIndex * sizeof(uint16_t));
	pattern->xtraData = (char**) aligned_alloc(1 << 21, pattern->nIndex * sizeof(char*));

	madvise(pattern->rmobData, pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);
	madvise(pattern->accrual, pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);
	madvise(pattern->dto, pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);
	madvise(pattern->xtraData, pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);


	pattern->stats = (TBStats*) calloc(1, sizeof(TBStats));
	for(int i=0; i<2; i++)
	{
		pattern->dtos[i] = (uint16_t*) aligned_alloc(1 << 21, pattern->nIndex * sizeof(uint16_t));
		pattern->rmobs[i] = (int8_t*) aligned_alloc(1 << 21, pattern->nIndex * sizeof(int8_t));
		madvise(pattern->dtos[i], pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);
		madvise(pattern->rmobs[i], pattern->nIndex * sizeof(int8_t), MADV_HUGEPAGE);
	}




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
		(data+i)->nIndices = indexPerThread;
		(data+i)->firstIndex = residual * (indexPerThread + 1) + (i - residual) * indexPerThread;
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
		if((data->pattern->dtos[0][i] & 63488) || (data->pattern->dtos[1][i] & 63488))
			free(data->pattern->xtraData[i]);

	return NULL;
}

void updatePatternStatistics(ThreadData* data)
{
	for(int j=0; j < nThreads; j++)
	{
		data->pattern->nLegal += (data+j)->nLegal;

		for(int i=1; i<256;i++)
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
	printf("File : %s\n---------------\n\n", file->pattern);

	for(int j=0; j<step; j++)
	{
		printf(j ? "Black to play : ": "White to Play : ");
		printf("%" PRIu64 " legal positions\n\n", file->nLegal[j]);
		for(int i= (j ? 1 : 255); j ? (i < 256) : (i > 0); j ? (i++) : (i--))
		{
			if(file->stats[j]->positionsPerScore[i] > 0)
			{
				printRmob(buffer, j ? -rMobFromEncode(i) : rMobFromEncode(i));
				printf("%s : %" PRIu64 " positions\n", buffer, file->stats[j]->positionsPerScore[i]);
				for(int k = 0; k < 2028; k++)
					if(file->stats[j]->positionsPerFullScore[i][k])
						printf("In %d moves : %" PRIu64 " positions\n", k, file->stats[j]->positionsPerFullScore[i][k]);
				printf("Longest : %s\n", file->stats[j]->longestFenPerScore[i]);
				printf("\n");

			}
		}
		printf("\n");
	}
}

void processFile(TBFile* file)
{

	//Initialize stats


	for(int j=0; j<2; j++)
	{
		file->nLegal[j] = 0;
		file->stats[j] = (TBStats*) calloc(1, sizeof(TBStats));
	}


	//Descent over patterns, 1 step if symmetric, 2 steps if not symmetric

	int step = file->symmetric? 1 : 2;



	for(int i=0; i < file->nPatterns; i+=step)
	{

		ThreadData* data[2]; //White to play and black to play

		for(int j=0; j<2; j++)
		{
			data[j] = (ThreadData*) calloc(nThreads, sizeof(ThreadData));
			for(int k=0; k<nThreads; k++)
			{
				(data[j]+k)->core= cores[k];
			}
		}

		TBPattern* patterns[2]; //White to play and black to play
		patterns[0] = TBPatterns[file->patternKeys[i]];

		patterns[1] = TBPatterns[file->patternKeys[i]+32];



		//Initialize data for the TBPatterns

		for(int j=0; j < 2; j++)
		{
			loadDependencies(patterns[j]);
			initializePattern(data[j], patterns[j]);
			freeDependencies(patterns[j]);
		}



		for(int j=0; j<2; j++)
		{
			for(int k=0; k<nThreads; k++)
			{
				(data[j]+k)->otherSide = data[1-j]->pattern;
			}

		}

		//Compute the tablebase

		processPattern(data);


		//Update the pattern statistics

		for(int j=0; j<step; j++)
			updatePatternStatistics(data[j]);



		//Update the file statistics

		for(int j=0; j < step; j++)
		{
			file->nLegal[j] += patterns[j]->nLegal;

			for(int l=1; l<256;l++)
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

		//Save the uncompressed information needed to solve the resets from higher patterns and to create the compressed file


		for(int j=0; j < step; j++)
			saveUncompressed(patterns[j]);


		//Free the pattern allocated memory.
		for(int j=0; j<2; j++)
		{
			freeXtraData(data[j]);
			free(patterns[j]->accrual);
			free(patterns[j]->stats);
			free(patterns[j]->xtraData);
			free(patterns[j]->rmobData);
			free(patterns[j]->dto);
			free(data[j]);
			for(int k=0; k<2; k++)
			{
				free(patterns[j]->dtos[k]);
				free(patterns[j]->rmobs[k]);
			}
		}


	}

	//Save the compressed information for the file

	//saveCompressed(file);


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
		int usedRMob = (127+rMob)/2;
		sprintf(&(res[strlen(res)]), "%d", usedRMob);
		strcat(res,".");
		int residual = ((127+rMob) % 2) ? 5 : 0;
		sprintf(&(res[strlen(res)]), "%d", residual);

	}
	else
	{
		*(ptr++)='G';
		*ptr='\0';
		int usedRMob = (127-rMob)/2;
		sprintf(&(res[strlen(res)]), "%d", usedRMob);
		strcat(res,".");
		int residual = ((127-rMob) % 2) ? 5 : 0;
		sprintf(&(res[strlen(res)]), "%d", residual);
	}
}

void* threadUpdateMatesStalemates(void* arg)
{

	ThreadData* data = (ThreadData*) arg;


	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);


	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(!(data->pattern->accrual[i] & 1)) //Position unset, which implies legal
		{
			Board b;
			Move moves[256];
			indexToBoard(i, &b, data->pattern, 1);

			int nMoves = generate_non_resets(&b, moves);
			int unknowOutcomes = 0;

			for(int j=0; j < nMoves; j++)
			{
				if(makeMove(&b, &(moves[j])))
				{

					uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, data->otherSide, boardToIndex) : boardToIndexPawnless(&b, data->otherSide, boardToIndex);

					if(data->otherSide->accrual[index] & 1)
					{

						int8_t candidateRmob = - data->otherSide->rmobData[index];

						uint16_t candidateDto = (candidateRmob > 0) ? ((data->otherSide->dto[index]&2047) + 1) : (data->otherSide->dto[index] & 2047);

						if(greaterOrEqual(candidateRmob, candidateDto, data->pattern->rmobData[i], data->pattern->dto[i] & 2047))
						{
							data->pattern->rmobData[i] = candidateRmob;
							data->pattern->dto[i] = candidateDto;
						}
					}
					else
					{
						unknowOutcomes = 1;
					}
					undoMove(&b, &(moves[j]));
				}
			}

			if((!unknowOutcomes) || greaterOrEqual(data->pattern->rmobData[i], data->pattern->dto[i]&2047, data->rmobThreshold, data->dtoThreshold))
			{
				data->pattern->accrual[i] += 1;
				data->pattern->dto[i] += 6144;
				data->unset -= 1;
				data->updated += 1;
				data->stats.positionsPerScore[encodeFromRmob(data->pattern->rmobData[i])]+=1;
				data->stats.positionsPerFullScore[encodeFromRmob(data->pattern->rmobData[i])][data->pattern->dto[i]&2047]+=1;
				if(data->stats.longestPerScore[encodeFromRmob(data->pattern->rmobData[i])] < (data->pattern->dto[i]&2047))
				{
					data->stats.longestPerScore[encodeFromRmob(data->pattern->rmobData[i])] = data->pattern->dto[i] & 2047;
					boardToFen(&b, 1, data->stats.longestFenPerScore[encodeFromRmob(data->pattern->rmobData[i])]);
				}
			}
			else if(data->pattern->rmobData[i] >= data->rmobThreshold) //position has higher alpha so we need to keep iterating
				data->updated += 1;

		}
	}

	return NULL;
}

/*
void* threadUpdateRmob(void* arg)
{

	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if((!(data->pattern->dto[i] & 2048)) || (!(data->pattern->dto[i] & 4096))) //Position unset, which implies legal
		{
			Board b;
			Move moves[256];
			indexToBoard(i, &b, data->pattern, 1);

			int nMoves = generate_non_resets(&b, moves);
			int unknowOutcomes[2]= {0, 0};

			for(int j=0; j < nMoves; j++)
			{
				if(makeMove(&b, &(moves[j])))
				{

					uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, data->otherSide, boardToIndex) : boardToIndexPawnless(&b, data->otherSide, boardToIndex);

					for(int k=0; k<2; k++)
					{

						if(data->otherSide->dto[index] & (2048 << k))
						{

							int8_t candidateRmob = - data->otherSide->rmobs[1-k][index];

							uint16_t candidateDto = (candidateRmob > 0) ? ((data->otherSide->dtos[1-k][index]&2047) + 1) : (data->otherSide->dtos[1-k][index] & 2047);

							if(greaterOrEqual(candidateRmob, candidateDto, data->pattern->rmobs[k][i], data->pattern->dtos[k][i] & 2047))
							{
								data->pattern->rmobs[k][i] = candidateRmob;
								data->pattern->dtos[k][i] = candidateDto;
							}
						}
						else
						{
							unknowOutcomes = 1;
						}

					}
					undoMove(&b, &(moves[j]));
				}
			}

			for(int k=0; k<2; k++)
			{
				if((!unknowOutcomes[k]) || greaterOrEqual(data->pattern->rmobs[k][i], data->pattern->dto[k][i]&2047, data->rmobThreshold, data->dtoThreshold))
				{
					data->pattern->dto[i] |= (2048 << k);
					data->updated += 1;
					if(k==1 && (data->rmobThreshold == (data->pattern->accrual >> 1))) //position is set at its native accrual
					{
						data->pattern->rmobData[i] = data->pattern->rmobs[1][i];
						data->pattern->dto[i] = (data->patterns->dtos[1][i] & 2047) | 4096;
						data->stats.positionsPerScore[encodeFromRmob(data->pattern->rmobData[i])]+=1;
						data->stats.positionsPerFullScore[encodeFromRmob(data->pattern->rmobData[i])][data->pattern->dto[i]&2047]+=1;
						if(data->stats.longestPerScore[encodeFromRmob(data->pattern->rmobData[i])] < (data->pattern->dto[i]&2047))
						{
							data->stats.longestPerScore[encodeFromRmob(data->pattern->rmobData[i])] = data->pattern->dto[i] & 2047;
							boardToFen(&b, 1, data->stats.longestFenPerScore[encodeFromRmob(data->pattern->rmobData[i])]);
						}
					}

				}
				else if(data->pattern->rmobData[i] >= data->rmobThreshold) //position has higher alpha so we need to keep iterating
					data->updated += 1;
			}

		}
	}

	return NULL;
}
*/

void* threadSet(void* arg)
{
	ThreadData* data = (ThreadData*) arg;



	pthread_t me = pthread_self();
	cpu_set_t cpuset;


	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);


	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(!(data->pattern->accrual[i] & 1)) // position is unset
		{
			data->pattern->accrual[i] += 1;
			data->unset -=1;
			data->updated += 1;
			data->pattern->rmobData[i] = data->rmobThreshold;
			data->pattern->dto[i] = data->dtoThreshold;
			data->stats.positionsPerScore[encodeFromRmob(data->pattern->rmobData[i])]+=1;
			data->stats.positionsPerFullScore[encodeFromRmob(data->pattern->rmobData[i])][data->pattern->dto[i]]+=1;
		}
	}

	return NULL;
}

void* threadSetRmob(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(!(data->pattern->accrual[i] & 1)) // position is unset
		{
			data->pattern->accrual[i] += 1;
			data->unset -=1;
			data->updated += 1;
			data->pattern->rmobData[i] = data->rmobThreshold;
			data->pattern->dto[i] = data->dtoThreshold;
			data->stats.positionsPerScore[encodeFromRmob(data->pattern->rmobData[i])]+=1;
			data->stats.positionsPerFullScore[encodeFromRmob(data->pattern->rmobData[i])][data->pattern->dto[i]]+=1;
		}
	}

	return NULL;
}

void processPattern(ThreadData* data[2])
{

	//Mates and Stalemates - simpler because path independent



	for(int8_t rMobThreshold = 127; rMobThreshold > 125; rMobThreshold--)

	{
		int nUpdated = 1;

		uint16_t dtoThreshold=1;

		for(int i=0; i<nThreads; i++)
		{
			for(int j=0; j<2; j++)
				(data[j]+i)->rmobThreshold = rMobThreshold;
		}



		while(nUpdated)
		{
			nUpdated=0;
			for(int j=0; j<2; j++)
			{
				for(int i=0; i<nThreads; i++)
				{
						(data[j]+i)->updated = 0;
						(data[j]+i)->dtoThreshold = dtoThreshold;
				}

				for(int i=0; i<nThreads; i++)
				{
					pthread_create((threads+i), NULL, threadUpdateMatesStalemates, (void*) (data[j]+i));
				}
				for(int i=0; i<nThreads; i++)
				{
					pthread_join(threads[i], NULL);
				}

				for(int i=0; i<nThreads;i++)
					 nUpdated+=(data[j]+i)->updated;
			}
			dtoThreshold++;
		}
	}




	for(int j=0; j<2; j++)
	{
		for(int i=0; i<nThreads; i++)
		{
			(data[j]+i)->rmobThreshold = 0;
			(data[j]+i)->dtoThreshold = 0;
			pthread_create((threads+i), NULL, threadSet, (void*) (data[j]+i));
		}
		for(int i=0; i<nThreads; i++)
		{
			pthread_join(threads[i], NULL);
		}
	}



	//Positions still unset are potentially path-dependent
	//We need to answer the question: what is the rmob score of position X reached with accrual Y (where Y is at worst is current G-value)

	/*

	uint64_t unset = 0;

	for(int j=0; j<2; j++)
		for(int i=0; i<nThreads; i++)
		{
			unset = (data[j]+i)->unset;
		}

	for(int8_t accrual = 125; (unset > 0) && (accrual > 0); accrual--) //We set all the G.. in decreasing order, assuming it is the position's accrual
	{

		for(int j=0; j<2; j++)
		{
			for(int i=0; i<nThreads; i++)
			{
				(data[j]+i)->accrual = accrual;
			}
		}

		if(accrual<=124)
		{
			int nUpdated=1;
			uint16_t dtoThreshold = 1;

			//We first find those positions that are +/- G(accrual-1) as this is unconditional. This is like a mate/stalemate search.

			for(int i=0; i<nThreads; i++)
			{
				for(int j=0; j<2; j++)
					(data[j]+i)->rmobThreshold = rMobThreshold;
			}

			while(nUpdated)
			{
				nUpdated=0;
				for(int j=0; j<2; j++)
				{
					for(int i=0; i<nThreads; i++)
					{
							(data[j]+i)->updated = 0;
							(data[j]+i)->dtoThreshold = dtoThreshold;
					}

					for(int i=0; i<nThreads; i++)
					{
						pthread_create((threads+i), NULL, threadUpdateMatesStalemates, (void*) (data[j]+i));
					}
					for(int i=0; i<nThreads; i++)
					{
						pthread_join(threads[i], NULL);
					}

					for(int i=0; i<nThreads;i++)
						 nUpdated+=(data[j]+i)->updated;
				}
				dtoThreshold++;
			}


		}

		//Now we know for anything left at accrual Gaccrual, Gaccrual in 0 is a beta; at accrual -Gaccrual, -Gaccrual in 0 is an alpha


		int nUpdated = 1;

		uint16_t dtoThreshold=1;

		for(int i=0; i<nThreads; i++)
		{
			for(int j=0; j<2; j++)
				(data[j]+i)->rmobThreshold = rmobThreshold;
		}

		while(nUpdated)
		{
		for(int j=0; j<2; j++)
			{
				for(int i=0; i<nThreads; i++)
				{
					(data[j]+i)->updated = 0;
					pthread_create((threads+i), NULL, threadUpdateRmob, (void*) (data[j]+i));
				}
				for(int i=0; i<nThreads; i++)
				{
					pthread_join(threads[i], NULL);
				}
			}
		}


		for(int j=0; j<2; j++)
			for(int i=0; i<nThreads; i++)
			{
				unset = (data[j]+i)->unset;
			}




	}

	*/


}


void saveUncompressed(TBPattern* pattern)
{

	char filePath[2][1025];

	strcpy(filePath[0], tempRmobPath);
	strcpy(filePath[1], tempDtoPath);

	strcat(filePath[0],"/");
	strcat(filePath[0],pattern->pattern);
	strcat(filePath[1],"/");
	strcat(filePath[1],pattern->pattern);

	strcat(filePath[0],".rmobU");
	strcat(filePath[1],".dtoU");

	pthread_t writeThread[2];
	ThreadWriteData* writeData = malloc(2 * sizeof(ThreadWriteData));


	for(int i=0; i<2; i++)
	{
		struct stat s;
		if(stat(filePath[i], &s) == 0)
			remove(filePath[i]);

		writeData[i].file = fopen(filePath[i],"wb");

		switch(i)
		{
		case 0:
			writeData[i].buffer = (char*) pattern->rmobData;
			writeData[i].size = pattern->nIndex * sizeof(int8_t);
			break;
		case 1:
			writeData[i].buffer = (char*) pattern->dto;
			writeData[i].size = pattern->nIndex * sizeof(uint16_t);
		}
		pthread_create(writeThread+i,NULL,threadSaveUncompressed,(void*) (writeData+i));
	}
	for(int i=0;i<2;i++)
	{
		pthread_join(writeThread[i],NULL);
	}

	free(writeData);


}

void* threadSaveUncompressed(void* arg)
{
	ThreadWriteData* data = (ThreadWriteData*) arg;

	fwrite(data->buffer, 1, data->size, data->file);
	fclose(data->file);

	return NULL;
}

void* threadReadUncompressed(void* arg)
{
	ThreadWriteData* data = (ThreadWriteData*) arg;

	fread(data->buffer, 1 , data->size, data->file);
	fclose(data->file);

	return NULL;
}

void loadDependencies(TBPattern* pattern)
{
	int dependencyKeys[100];

	int nDependencies = dependencies(pattern, dependencyKeys);

	pthread_t writeThread[2];
	ThreadWriteData* writeData = malloc(2 * sizeof(ThreadWriteData));

	for(int i=0; i < nDependencies; i++)
	{
		TBPatterns[dependencyKeys[i]]->rmobData = (int8_t*) malloc(TBPatterns[dependencyKeys[i]]->nIndex * sizeof(int8_t));
		TBPatterns[dependencyKeys[i]]->dto = (uint16_t*) malloc(TBPatterns[dependencyKeys[i]]->nIndex * sizeof(uint16_t));
		for(int j=0; j<2; j++)
		{
			char filePath[1025];
			strcpy(filePath,j ? tempDtoPath : tempRmobPath);
			strcat(filePath,"/");
			strcat(filePath,TBPatterns[dependencyKeys[i]]->pattern);
			strcat(filePath,j ? ".dtoU" : ".rmobU");
			writeData[j].file = fopen(filePath,"rb");
			switch(j)
			{
			case 0:
				writeData[j].buffer = (char*) TBPatterns[dependencyKeys[i]]->rmobData;
				writeData[j].size = TBPatterns[dependencyKeys[i]]->nIndex * sizeof(int8_t);
				break;
			case 1:
				writeData[j].buffer = (char*) TBPatterns[dependencyKeys[i]]->dto;
				writeData[j].size = TBPatterns[dependencyKeys[i]]->nIndex * sizeof(uint16_t);
			}
			pthread_create(writeThread+j,NULL,threadReadUncompressed,(void*) (writeData+j));
		}

		for(int j=0; j<2; j++)
			pthread_join(writeThread[j],NULL);
	}



	free(writeData);
}

void freeDependencies(TBPattern* pattern)
{
	int dependencyKeys[100];

	int nDependencies = dependencies(pattern, dependencyKeys);

	for(int i=0; i < nDependencies; i++)
	{
		free(TBPatterns[dependencyKeys[i]]->rmobData);
		free(TBPatterns[dependencyKeys[i]]->dto);
	}
}
