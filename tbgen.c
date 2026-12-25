/*
 * tbgen.c
 *
 *  Created on: Feb 9, 2025
 *      Author: david
 */

#define _GNU_SOURCE

#include <errno.h>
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
#include "tbcompress.h"
#include "tbxtra.h"
#include "tbresume.h"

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
	strcpy(tempRmobPath, "/mnt/ssd-1/tempRmob");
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

//Whether an outcome is better than another one for a side which holds an accrual (negative if it has conceded it), 0 if both are the same.
//With equal scores, the side which has to make progress prefers the shortest distance: it is the one for which the score is better
//than the accrual, which stands if nobody does anything. The other side prefers the longest one

static inline int isBetterOutcome(int rmob1, int dto1, int rmob2, int dto2, int accrual)
{
	if(rmob1 != rmob2)
		return rmob1 > rmob2;
	if(rmob1 == accrual)
		return 0;
	return rmob1 > accrual ? dto1 < dto2 : dto1 > dto2;
}

//Distance for the side which has just moved, from the one for the other side. Moves of the side which benefits are counted

static inline int dtoAfterMove(int rmob, int dto)
{
	return ((rmob > 0) && (dto < 2047)) ? dto + 1 : dto;
}

//What a side to play with nLegal moves concedes

static inline int ownMobility(int nLegal, int inCheck)
{
	return ((nLegal > 0) && (nLegal < 64)) ? 127 - 2 * nLegal - (inCheck ? 0 : 1) : 0;
}

//En passant captures are not counted, as the tables ignore them

static int countLegalMoves(Board* b, MovegenData* movegen)
{
	Move moves[256];
	int res = 0;

	for(int resets=0; resets<2; resets++)
	{
		int nMoves = resets ? generate_resets(b, moves, movegen) : generate_non_resets(b, moves, movegen);
		for(int j=0; j<nMoves; j++)
			if(makeMove(b, &moves[j], movegen))
			{
				res++;
				undoMove(b, &moves[j]);
			}
	}

	return res;
}

//Gives its final value to a position

static void setPosition(ThreadData* data, uint64_t i, int8_t rmob, uint16_t dto)
{
	TBPattern* pattern = data->pattern;
	uint8_t score = encodeFromRmob(rmob);

	//The value is now final. It is new for the extra data if it is different, or if it was the accrual itself (at distance 0)

	if((pattern->rmobData[i] != rmob) || ((pattern->dto[i] & 2047) != dto) || !dto)
		pattern->dto[i] |= XTRA_CHANGED;
	if((pattern->rmobBeta[i] != rmob) || ((pattern->dtoBeta[i] & 2047) != dto) || !dto)
		pattern->dtoBeta[i] |= XTRA_CHANGED;

	pattern->accrual[i] |= 128;
	pattern->rmobData[i] = rmob;
	pattern->rmobBeta[i] = rmob;
	pattern->dto[i] = (uint16_t) ((pattern->dto[i] & ~2047u) | dto); //keep the flags
	pattern->dtoBeta[i] = (uint16_t) ((pattern->dtoBeta[i] & ~2047u) | dto);

	data->unset -= 1;
	data->stats.positionsPerScore[score] += 1;
	data->stats.positionsPerFullScore[score][dto] += 1;

	if(data->stats.longestPerScore[score] < dto)
	{
		Board b;
		indexToBoard(i, &b, pattern, 1);
		data->stats.longestPerScore[score] = dto;
		boardToFen(&b, 1, data->stats.longestFenPerScore[score]);
	}
}

void* threadInitializePattern(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		data->pattern->dtoBeta[i]=0;
		Board b;
		Move moves[256];
		if(indexToBoard(i, &b, data->pattern, 0))
		{
			data->nLegal += 1;
			data->unset +=1;
			data->pattern->dto[i]=0;
			data->pattern->dtoBeta[i]=0;

			uint8_t nLegal = 0;

			int nMoves = generate_resets(&b, moves, data->pattern->movegenData);

			data->pattern->rmobData[i] = -127; //prior alpha is checkmated
			data->pattern->rmobBeta[i] = 127; //prior beta is checkmate

			data->pattern->resetRmob[i] = -128; //no reset
			data->pattern->resetDtoShort[i] = 0;
			data->pattern->resetDtoLong[i] = 0;


			//Keep the best score attainable by a reset, with its shortest and longest distances as the preferred one depends on the accrual

			for(int j=0; j<nMoves; j++)
			{
				if(makeMove(&b,&(moves[j]), data->pattern->movegenData))
				{
					nLegal += 1;

					int flip = 0;

					int key = TBKey(&b, &flip);

					Board b2;

					if(flip)
						inverseColors(&b,&b2);
					else
						copyBoard(&b,&b2);

					b2.epSquare = 0;

					uint64_t index = TBPatterns[key]->pawnful ? boardToIndexPawnful(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex) : boardToIndexPawnless(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex);

					int8_t candidateRmob = - TBPatterns[key]->rmobData[index];

					uint16_t candidateDto = (uint16_t) dtoAfterMove(candidateRmob, TBPatterns[key]->dto[index] & 2047);



					if(b.epSquare)
					{
						Move epMoves[2];
						int nep = generate_en_passant(&b, epMoves, data->pattern->movegenData);
						int otherMoves = nep ? countLegalMoves(&b, data->pattern->movegenData) : 0;
						int accrual = ownMobility(otherMoves, b.checkers != 0); //conceded by the other side
						int found = otherMoves > 0; //otherwise it is not a mate or a stalemate if there is a legal en passant

						for(int mep=0; mep < nep; mep++)
						{
							if(makeMove(&b, &epMoves[mep], data->pattern->movegenData))
							{
								key = TBKey(&b, &flip);
								if(flip)
									inverseColors(&b,&b2);
								else
									copyBoard(&b,&b2);

								index = boardToIndexPawnful(&b2, TBPatterns[key], boardToIndex);

								int8_t newCandidateRmob = TBPatterns[key]->rmobData[index];
								uint16_t newCandidateDto = newCandidateRmob ? (uint16_t) min_int((TBPatterns[key]->dto[index]&2047) + 1, 2047) : 0; //one move of either side

								if(newCandidateRmob == accrual)
									newCandidateDto = newCandidateRmob > 0;

								//The other side chooses, its scores are the opposite ones and it counts our move too

								if(!found || isBetterOutcome(-newCandidateRmob, newCandidateDto, -candidateRmob, candidateDto, -accrual))
								{
									found = 1;
									candidateRmob = newCandidateRmob;
									candidateDto = newCandidateDto;
								}

								undoMove(&b, &epMoves[mep]);
							}
						}
					}

					if(candidateRmob > data->pattern->resetRmob[i])
					{
						data->pattern->resetRmob[i] = candidateRmob;
						data->pattern->resetDtoShort[i] = candidateDto;
						data->pattern->resetDtoLong[i] = candidateDto;
					}
					else if(candidateRmob == data->pattern->resetRmob[i])
					{
						if(candidateDto < data->pattern->resetDtoShort[i])
							data->pattern->resetDtoShort[i] = candidateDto;
						if(candidateDto > data->pattern->resetDtoLong[i])
							data->pattern->resetDtoLong[i] = candidateDto;
					}

					undoMove(&b, &(moves[j]));
				}
			}


			nMoves = generate_non_resets(&b, moves, data->pattern->movegenData);


			for(int j=0; j<nMoves;j++)
			{
				if(moves[j].safe)
					nLegal++;
				else
				{
					if(makeMove(&b,&moves[j], data->pattern->movegenData))
					{
						nLegal++;
						undoMove(&b, &moves[j]);
					}
				}
			}


			if(nLegal == 0) //checkmated in 0 or stalemated in 0
			{
				data->pattern->accrual[i] = 128;
				int8_t rMob = b.checkers ? -127 : -126;
				data->stats.positionsPerScore[encodeFromRmob(rMob)]+=1;
				data->stats.positionsPerFullScore[encodeFromRmob(rMob)][0]+=1;
				data->pattern->rmobData[i] = rMob;
				data->pattern->rmobBeta[i] = rMob;
				data->pattern->dtoBeta[i] = 0;
				data->unset -= 1;
			}
			else
			{
				data->pattern->accrual[i] = (uint8_t) ownMobility(nLegal, b.checkers != 0);
			}
		}
		else
		{
			data->pattern->rmobData[i] = -128;
			data->pattern->accrual[i] = 128;
			data->pattern->dto[i] = 0;
		}

	}

	return NULL;
}

void initializePattern(ThreadData* data, TBPattern* pattern)
{
	pattern->nLegal = 0;

	pattern->rmobData = (int8_t*) large_page_alloc(pattern->nIndex * sizeof(int8_t));
	pattern->accrual = (uint8_t*) large_page_alloc(pattern->nIndex * sizeof(uint8_t));
	pattern->dto = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));


	pattern->stats = (TBStats*) calloc(1, sizeof(TBStats));

	pattern->dtoBeta = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));
	pattern->rmobBeta = (int8_t*) large_page_alloc(pattern->nIndex * sizeof(int8_t));
	pattern->resetRmob = (int8_t*) large_page_alloc(pattern->nIndex * sizeof(int8_t));
	pattern->resetDtoShort = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));
	pattern->resetDtoLong = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));

	for(int i=0; i<32; i++)
	{
		if(activeNumaNodes[i])
		{
			pattern->copies[i]->rmobData = pattern->rmobData;
			pattern->copies[i]->accrual = pattern->accrual;
			pattern->copies[i]->dto = pattern->dto;
			pattern->copies[i]->dtoBeta = pattern->dtoBeta;
			pattern->copies[i]->rmobBeta = pattern->rmobBeta;
			pattern->copies[i]->resetRmob = pattern->resetRmob;
			pattern->copies[i]->resetDtoShort = pattern->resetDtoShort;
			pattern->copies[i]->resetDtoLong = pattern->resetDtoLong;
		}
	}



	uint64_t indexPerThread = pattern->nIndex / ((uint64_t) nThreads);
	uint64_t residual = pattern->nIndex % ((uint64_t) nThreads);

	for(uint64_t i=0; i<residual;i++)
	{
		(data+i)->nIndices = indexPerThread + 1;
		(data+i)->firstIndex = i * (indexPerThread + 1);
		(data+i)->pattern = pattern->copies[numaNodes[i]];
		memset(&((data+i)->stats),0,sizeof(TBStats));
	}

	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->nIndices = indexPerThread;
		(data+i)->firstIndex = residual * (indexPerThread + 1) + (i - residual) * indexPerThread;
		(data+i)->pattern = pattern->copies[numaNodes[i]];
		memset(&((data+i)->stats),0,sizeof(TBStats));
	}

	for(int i=1; i<nThreads; i++)
	{
		pthread_create(threads+i, NULL, threadInitializePattern, (void*) (data+i));
	}

	threadInitializePattern(data);

	for(int i=1; i<nThreads; i++)
	{
		pthread_join(threads[i], NULL);
	}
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

static void removeTemporary(const char* folder, int key, const char* extension)
{
	char filePath[1100];
	snprintf(filePath, sizeof(filePath), "%s/%s.%s", folder, TBPatterns[key]->pattern, extension);

	if(remove(filePath) && (errno != ENOENT))
		perror(filePath);
}

//Deletes the uncompressed files which are not needed any more, once the compressed files of a TBFile are complete.
//Extra data is only used to make the compressed files. Scores and distances are needed by all the tables reached from by a capture or a promotion,
//the latter having the same number of pieces: they are deleted after the last table needing them, when making the ones with the most pieces

static void deleteTemporaryFiles(TBFile* file)
{
	static int* lastUser = NULL; //for each pattern, position of the last file needing it among the ones with the most pieces, -1 if there is none
	static int lastUserCardinality = 0;

	for(int i=0; i < file->nPatterns; i++)
		removeTemporary(tempXtraPath, file->patternKeys[i], "xtraU");

	if(file->cardinality != maxCardinality)
		return;

	int k = maxCardinality - 2;
	int nPawnless = totalPawnlessFiles[k], nFiles = nPawnless + totalPawnfulFiles[k]; //in the order in which they are made
	int nKeys = (int) (sizeof(TBPatterns) / sizeof(TBPatterns[0]));

	if(lastUserCardinality != maxCardinality)
	{
		if(!lastUser)
			lastUser = (int*) malloc(nKeys * sizeof(int));
		if(!lastUser)
			return; //files are only kept

		for(int key=0; key < nKeys; key++)
			lastUser[key] = -1;

		for(int j=0; j < nFiles; j++)
		{
			TBFile* user = j < nPawnless ? pawnlessFiles[k][j] : pawnfulFiles[k][j - nPawnless];
			for(int i=0; i < user->nPatterns; i++)
			{
				int dependencyKeys[100];
				int nDependencies = dependencies(TBPatterns[user->patternKeys[i]], dependencyKeys);
				for(int d=0; d < nDependencies; d++)
					lastUser[dependencyKeys[d]] = j;
			}
		}
		lastUserCardinality = maxCardinality;
	}

	int current = 0;
	while((current < nFiles) && ((current < nPawnless ? pawnlessFiles[k][current] : pawnfulFiles[k][current - nPawnless]) != file))
		current++;

	for(int i=0; i < file->nPatterns; i++)
		if(lastUser[file->patternKeys[i]] < current) //never needed
			lastUser[file->patternKeys[i]] = current;

	for(int key=0; key < nKeys; key++)
		if(lastUser[key] == current)
		{
			removeTemporary(tempRmobPath, key, "rmobU");
			removeTemporary(tempDtoPath, key, "dtoU");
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
	int nSkipped = 0;

	restoreDependencies(file);

	for(int i=0; i < file->nPatterns; i+=step)
	{
		//Solved before an interruption

		if(isSolved(TBPatterns[file->patternKeys[i]]) && ((step == 1) || isSolved(TBPatterns[file->patternKeys[i]+32])))
		{
			nSkipped += step;
			continue;
		}

		ThreadData* data[2]; //White to play and black to play

		for(int j=0; j<2; j++)
		{
			data[j] = (ThreadData*) calloc(nThreads, sizeof(ThreadData));
			for(int k=0; k<nThreads; k++)
			{
				(data[j]+k)->core = cores[k];
				(data[j]+k)->numaNode = numaNodes[k];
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

			//If the file is symmetric, only one side is saved

			XtraLog* xtraLog = j < step ? openXtraLog(patterns[j]) : NULL;
			for(int k=0; k<nThreads; k++)
				(data[j]+k)->xtraLog = xtraLog;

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
		{
			saveUncompressed(patterns[j]);
			saveXtraData(data[j], patterns[j]);
		}


		//Free the pattern allocated memory.
		for(int j=0; j<2; j++)
		{
			free(patterns[j]->accrual);
			free(patterns[j]->stats);
			for(int k=0; k<nThreads; k++)
				free((data[j]+k)->xtraChunks);
			closeXtraLog(data[j]->xtraLog);
			free(patterns[j]->rmobData);
			free(patterns[j]->dto);
			free(data[j]);
			free(patterns[j]->dtoBeta);
			free(patterns[j]->rmobBeta);
			free(patterns[j]->resetRmob);
			free(patterns[j]->resetDtoShort);
			free(patterns[j]->resetDtoLong);

		}


	}

	//Save the compressed information for the file

	saveCompressed(file); //exits if anything is wrong

	deleteTemporaryFiles(file);


	if(nSkipped)
		printf("%s: %d of %d patterns were already solved, they are not in the statistics\n", file->pattern, nSkipped, file->nPatterns);

	printFileStats(file);


}

void generateTables(int cardinality, int resume)
{
	maxCardinality = cardinality;
	startGeneration(resume);

	for(int k=0; k <= cardinality - 2; k++)
		for(int j=0; j < totalPawnlessFiles[k] + totalPawnfulFiles[k]; j++)
		{
			TBFile* file = j < totalPawnlessFiles[k] ? pawnlessFiles[k][j] : pawnfulFiles[k][j - totalPawnlessFiles[k]];

			if(resume && isFinished(file))
			{
				printf("%s: already finished\n", file->pattern);
				deleteTemporaryFiles(file);
			}
			else
			{
				processFile(file);
				free(file->stats[0]);
				free(file->stats[1]);
			}
			fflush(stdout);
		}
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

//Sets the positions where a side can force the score rmobThreshold whatever the accrual (lower than it), with a distance up to dtoThreshold.
//A position whose moves all have a final value but which is not in this case remains unset: the preferred distance depends on the accrual

void* threadUpdateMatesStalemates(void* arg)
{

	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	TBPattern* pattern = data->pattern;
	TBPattern* other = data->otherSide->copies[data->numaNode];

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		Board b;
		Move moves[256];
		indexToBoard(i, &b, pattern, 1);

		int nMoves = generate_non_resets(&b, moves, pattern->movegenData);
		int unknownOutcomes = 0;

		int rmob = pattern->resetRmob[i];
		int dto = (rmob > 0) ? pattern->resetDtoShort[i] : pattern->resetDtoLong[i];

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);

			if(other->accrual[index] & 128)
			{
				int candidateRmob = - other->rmobData[index];
				int candidateDto = dtoAfterMove(candidateRmob, other->dto[index] & 2047);

				if(isBetterOutcome(candidateRmob, candidateDto, rmob, dto, 0))
				{
					rmob = candidateRmob;
					dto = candidateDto;
				}
			}
			else
				unknownOutcomes = 1;

			undoMove(&b, &(moves[j]));
		}

		if(rmob >= data->rmobThreshold)
		{
			data->updated += 1; //if there may be something shorter, we need to keep iterating
			if(dto <= data->dtoThreshold)
				setPosition(data, i, (int8_t) rmob, (uint16_t) dto);
		}
		else if(!unknownOutcomes && (rmob <= - data->rmobThreshold))
		{
			data->updated += 1;
			setPosition(data, i, (int8_t) rmob, (uint16_t) dto);
		}
	}

	return NULL;
}

//Updates the values of unset positions for a side to play which has conceded -rmobThreshold (alpha) or secured rmobThreshold (beta).
//They are computed again from the ones of the other side, until nothing changes. The side which has conceded is the one making progress,
//as a side which could get more than what it has secured would have been set at a higher threshold: distances can't grow forever

void* threadUpdateRMob(void* arg)
{

	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	TBPattern* pattern = data->pattern;
	TBPattern* other = data->otherSide->copies[data->numaNode];
	int threshold = data->rmobThreshold;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		Board b;
		Move moves[256];
		indexToBoard(i, &b, pattern, 1);

		int nMoves = generate_non_resets(&b, moves, pattern->movegenData);

		int resetRmob = pattern->resetRmob[i]; //-128 if there is none

		//Without any progress, what has been conceded stands

		int alpha = - threshold, alphaDto = 0;

		if(resetRmob > alpha)
		{
			alpha = resetRmob;
			alphaDto = pattern->resetDtoShort[i];
		}

		int beta = resetRmob;
		int betaDto = (beta == threshold) ? 0 : pattern->resetDtoLong[i];

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);
			int set = other->accrual[index] & 128; //then rmobData is the final value

			int candidateRmob = - (set ? other->rmobData[index] : other->rmobBeta[index]);
			int candidateDto = dtoAfterMove(candidateRmob, (set ? other->dto[index] : other->dtoBeta[index]) & 2047);

			if(isBetterOutcome(candidateRmob, candidateDto, alpha, alphaDto, - threshold))
			{
				alpha = candidateRmob;
				alphaDto = candidateDto;
			}

			candidateRmob = - other->rmobData[index];
			candidateDto = (candidateRmob == threshold) ? 0 : dtoAfterMove(candidateRmob, other->dto[index] & 2047);

			if(isBetterOutcome(candidateRmob, candidateDto, beta, betaDto, threshold))
			{
				beta = candidateRmob;
				betaDto = candidateDto;
			}

			undoMove(&b, &(moves[j]));
		}

		if((alpha != pattern->rmobData[i]) || (alphaDto != (pattern->dto[i] & 2047)) || (beta != pattern->rmobBeta[i]) || (betaDto != (pattern->dtoBeta[i] & 2047)))
		{
			data->updated += 1;
			if((alpha != pattern->rmobData[i]) || (alphaDto != (pattern->dto[i] & 2047)))
				pattern->dto[i] |= XTRA_CHANGED;
			if((beta != pattern->rmobBeta[i]) || (betaDto != (pattern->dtoBeta[i] & 2047)))
				pattern->dtoBeta[i] |= XTRA_CHANGED;
			pattern->rmobData[i] = (int8_t) alpha;
			pattern->dto[i] = (uint16_t) ((pattern->dto[i] & ~2047u) | alphaDto);
			pattern->rmobBeta[i] = (int8_t) beta;
			pattern->dtoBeta[i] = (uint16_t) ((pattern->dtoBeta[i] & ~2047u) | betaDto);
		}
	}

	return NULL;
}

void* threadSet(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(!(data->pattern->accrual[i] & 128)) // position is unset
			setPosition(data, i, data->rmobThreshold, data->dtoThreshold);

	return NULL;
}

void* threadSet2(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(data->pattern->accrual[i] == data->rmobThreshold) // position is unset and its accrual is at threshold
			setPosition(data, i, data->pattern->rmobData[i], data->pattern->dto[i] & 2047);

	return NULL;
}

//Starting values for a new threshold. The ones of the previous threshold are kept if they are still possible, their scores can only improve
//for the side which has conceded, as it has conceded less

void* threadSetAlphaBeta(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	TBPattern* pattern = data->pattern;
	int first = data->rmobThreshold == XTRA_FIRST_ACCRUAL;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		//The extra data only changes if the value was not already the accrual, which is also the first value of the extra data

		if(pattern->rmobData[i] <= - data->rmobThreshold)
		{
			if(!first && ((pattern->rmobData[i] == - data->rmobThreshold) || (pattern->dto[i] & 2047)))
				pattern->dto[i] |= XTRA_CHANGED;
			pattern->rmobData[i] = - data->rmobThreshold;
			pattern->dto[i] &= (uint16_t) ~2047u;
		}
		if(pattern->rmobBeta[i] >= data->rmobThreshold)
		{
			if(!first && ((pattern->rmobBeta[i] == data->rmobThreshold) || (pattern->dtoBeta[i] & 2047)))
				pattern->dtoBeta[i] |= XTRA_CHANGED;
			pattern->rmobBeta[i] = data->rmobThreshold;
			pattern->dtoBeta[i] &= (uint16_t) ~2047u;
		}
	}

	return NULL;
}

//Runs work on all the threads which still have unset positions, and waits for them.
//Threads update unset while they run, so which ones were started has to be remembered to join all of them

static void runUnsetThreads(ThreadData* data, void* (*work)(void*))
{
	uint8_t started[2048]; //same limit as cores and numaNodes

	for(int i=1; i<nThreads; i++)
	{
		started[i] = 0;
		if((data+i)->unset)
		{
			started[i] = !pthread_create(threads+i, NULL, work, (void*) (data+i));
			if(!started[i]) //no thread available, do the work here
				work((void*) (data+i));
		}
	}

	if(data->unset)
		work((void*) data);

	for(int i=1; i<nThreads; i++)
		if(started[i])
			pthread_join(threads[i], NULL);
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

				runUnsetThreads(data[j], threadUpdateMatesStalemates);

				for(int i=0; i<nThreads;i++)
					 nUpdated+=(data[j]+i)->updated;
			}
			dtoThreshold++;
		}
	}

	int nUnset=0;

	for(int j=0; j<2; j++)
	{
		for(int i=0; i<nThreads; i++)
		{
			nUnset += (data[j]+i)->unset;
		}
	}

	if(!nUnset)
		return;

	//Other reset mobilities

	//Everything that is not mate/stalemate and that has legal non-resets is potentially path dependent (value depends on what accrual happened before), so we allocate some extra data to
	//keep track of this

	for(int j=0; j<2; j++)
	{
		runUnsetThreads(data[j], threadAllocateXtraData);
	}

	for(int8_t rMobThreshold = 125; (rMobThreshold >0) && nUnset; rMobThreshold--)
	{
		//First we set values for all positions assuming reached with -GX (alpha side) GX (beta side) accrual.

		for(int j=0; j<2; j++)
		{
			for(int i=0; i<nThreads; i++)
			{
				(data[j]+i)->rmobThreshold = rMobThreshold;
			}
		}

		for(int j=0; j<2; j++)
		{
			runUnsetThreads(data[j], threadSetAlphaBeta);

		}



		int nUpdated=1;

		uint16_t dtoThreshold=1;

		while(nUpdated)
		{
			nUpdated=0;
			//printf("Loop 1 : rMobThreshold %d ; dtoThreshold %d\n", rMobThreshold, dtoThreshold);

			for(int j=0; j<2; j++)
			{
				for(int i=0; i<nThreads; i++)
				{
						(data[j]+i)->updated = 0;
						(data[j]+i)->dtoThreshold = dtoThreshold;
				}

				runUnsetThreads(data[j], threadUpdateRMob);

				for(int i=0; i<nThreads;i++)
					 nUpdated+=(data[j]+i)->updated;
			}
			dtoThreshold++;
		}


		//We store what's needed as extradata to be able to recover status of positions in unnatural accrual.
		//This has to be done now, as the alphas and betas at this accrual are overwritten below

		recordXtraData(data, rMobThreshold);


		//Now for those whose natual accrual is -GX, it does not go further - the position is set at this point

		for(int j=0; j<2; j++)
		{
			runUnsetThreads(data[j], threadSet2);
		}



		//Now we can also complete all the unconditionals GX in N moves / -GX in N moves

		nUpdated = 1;

		dtoThreshold=1;


		while(nUpdated)
		{
			nUpdated=0;

			//printf("Loop 2: rMobThreshold %d ; dtoThreshold %d\n", rMobThreshold, dtoThreshold);

			for(int j=0; j<2; j++)
			{
				for(int i=0; i<nThreads; i++)
				{
						(data[j]+i)->updated = 0;
						(data[j]+i)->dtoThreshold = dtoThreshold;
				}

				runUnsetThreads(data[j], threadUpdateMatesStalemates);

				for(int i=0; i<nThreads;i++)
					 nUpdated+=(data[j]+i)->updated;
			}
			dtoThreshold++;
		}


		nUnset = 0;

		for(int j=0; j<2; j++)
		{
			for(int i=0; i<nThreads; i++)
			{
				nUnset += (data[j]+i)->unset;
			}
		}

		//Everything is set: the final values hold for all lower accruals. Otherwise the next iteration records them

		if(!nUnset && (rMobThreshold > 1))
			recordXtraData(data, rMobThreshold - 1);

	}

	//Anything unset has rmob > the maximum rmob we considered in the above loop, it is a "real draw"

	if(!nUnset)
		return;


	for(int j=0; j<2; j++)
	{
		for(int i=0; i<nThreads; i++)
		{
			(data[j]+i)->rmobThreshold = 0;
			(data[j]+i)->dtoThreshold = 0;
		}
		runUnsetThreads(data[j], threadSet);
	}


}


void saveUncompressed(TBPattern* pattern)
{
	pthread_t writeThread[2];
	ThreadWriteData writeData[2];

	snprintf(writeData[0].path, sizeof(writeData[0].path), "%s/%s.rmobU", tempRmobPath, pattern->pattern);
	writeData[0].buffer = (char*) pattern->rmobData;
	writeData[0].size = pattern->nIndex * sizeof(int8_t);

	snprintf(writeData[1].path, sizeof(writeData[1].path), "%s/%s.dtoU", tempDtoPath, pattern->pattern);
	writeData[1].buffer = (char*) pattern->dto;
	writeData[1].size = pattern->nIndex * sizeof(uint16_t);

	for(int i=0; i<2; i++)
		pthread_create(writeThread+i,NULL,threadSaveUncompressed,(void*) (writeData+i));

	for(int i=0;i<2;i++)
		pthread_join(writeThread[i],NULL);
}

void* threadSaveUncompressed(void* arg)
{
	ThreadWriteData* data = (ThreadWriteData*) arg;

	writeFile(data->path, data->buffer, data->size);

	return NULL;
}

void* threadReadUncompressed(void* arg)
{
	ThreadWriteData* data = (ThreadWriteData*) arg;
	FILE* file = fopen(data->path, "rb");

	if(!file || (fread(data->buffer, 1 , data->size, file) != data->size))
	{
		fflush(stdout);
		fprintf(stderr, "%s: missing or incomplete uncompressed file\n", data->path);
		exit(EXIT_FAILURE);
	}
	fclose(file);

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
			snprintf(writeData[j].path, sizeof(writeData[j].path), "%s/%s.%s", j ? tempDtoPath : tempRmobPath, TBPatterns[dependencyKeys[i]]->pattern, j ? "dtoU" : "rmobU");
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
