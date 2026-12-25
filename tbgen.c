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
#include <unistd.h>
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
#include "tbthreads.h"

#define CHUNKS_PER_THREAD 16 //more is a better balance between threads, but costs more in each pass
#define MIN_CHUNK 256

//Folders, which can be changed with the options of the command line (see main.c). The last three are temporary

char rmobPath[1000] = "/mnt/ssd-0/rMob";
char dtoPath[1000] = "/mnt/ssd-1/dto";
char xtraPath[1000] = "/mnt/ssd-1/xtra";
char tempRmobPath[1000] = "/mnt/ssd-1/tempRmob";
char tempDtoPath[1000] = "/mnt/ssd-1/tempDto";
char tempXtraPath[1000] = "/mnt/ssd-0/tempXtra";

//Creates the folders which don't exist. Returns 0 if one of them can't be used

int prepareFolders(void)
{
	const struct {const char* path; const char* content;} folders[6] = {{rmobPath, "scores"}, {dtoPath, "distances"}, {xtraPath, "extra data"},
			{tempRmobPath, "temporary scores"}, {tempDtoPath, "temporary distances"}, {tempXtraPath, "temporary extra data"}};
	int good = 1;

	printf("Folders:\n");

	for(int i=0; i<6; i++)
	{
		struct stat s;

		printf("  %-21s %s\n", folders[i].content, folders[i].path);

		if((mkdir(folders[i].path, 0777) != 0) && (errno != EEXIST))
			printf("  Can't create this folder: %s\n", strerror(errno));
		else if(stat(folders[i].path, &s) != 0)
			printf("  Can't use this folder: %s\n", strerror(errno));
		else if(!S_ISDIR(s.st_mode))
			printf("  This is not a folder\n");
		else if(access(folders[i].path, R_OK | W_OK | X_OK) != 0)
			printf("  Can't write in this folder: %s\n", strerror(errno));
		else
			continue;

		good = 0;
	}

	fflush(stdout);

	return good;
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
	data->stats->positionsPerScore[score] += 1;
	data->stats->positionsPerFullScore[score][dto] += 1;

	if(data->stats->longestPerScore[score] < dto)
	{
		Board b;
		indexToBoard(i, &b, pattern, 1);
		data->stats->longestPerScore[score] = dto;
		boardToFen(&b, 1, data->stats->longestFenPerScore[score]);
	}
}

void* threadInitializePattern(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		data->pattern->dtoBeta[i]=0;
		data->pattern->marks[i]=0;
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
				data->stats->positionsPerScore[encodeFromRmob(rMob)]+=1;
				data->stats->positionsPerFullScore[encodeFromRmob(rMob)][0]+=1;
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

typedef struct ChunkJob
{
	SideWork* side;
	void* (*work)(void*);
	uint64_t next; //next chunk
	uint64_t unset, updated, nLegal;
} ChunkJob;

static void workChunks(int thread, void* arg)
{
	ChunkJob* job = (ChunkJob*) arg;
	SideWork* side = job->side;
	uint64_t unset = 0, i;

	if(!side->stats[thread] && !(side->stats[thread] = (TBStats*) calloc(1, sizeof(TBStats)))) //kept for all the patterns
	{
		fprintf(stderr, "Statistics: out of memory\n");
		exit(EXIT_FAILURE);
	}

	ThreadData data;
	memset(&data, 0, sizeof(ThreadData));
	data.numaNode = numaNodes[thread];
	data.pattern = side->pattern->copies[data.numaNode];
	data.otherSide = side->otherSide;
	data.stats = side->stats[thread];
	data.rmobThreshold = side->rmobThreshold;
	data.dtoThreshold = side->dtoThreshold;
	data.allPositions = side->allPositions;

	while((i = __atomic_fetch_add(&(job->next), 1, __ATOMIC_RELAXED)) < side->nChunks)
	{
		WorkChunk* chunk = side->chunks + i;
		if(!chunk->unset)
			continue;

		data.firstIndex = chunk->firstIndex;
		data.nIndices = chunk->nIndices;
		data.unset = job->work == threadInitializePattern ? 0 : chunk->unset;
		job->work(&data);
		chunk->unset = data.unset;
		unset += data.unset;
	}

	__atomic_fetch_add(&(job->unset), unset, __ATOMIC_RELAXED);
	__atomic_fetch_add(&(job->updated), data.updated, __ATOMIC_RELAXED);
	__atomic_fetch_add(&(job->nLegal), data.nLegal, __ATOMIC_RELAXED);
}

//Runs work on all the chunks of a side which still have unset positions, and waits for the end. The positions of a side only depend on the ones of
//the other side, so the result is the same whatever the thread and the order. Returns how many positions were updated

static uint64_t runOnChunks(SideWork* side, void* (*work)(void*))
{
	ChunkJob job;
	memset(&job, 0, sizeof(ChunkJob));
	job.side = side;
	job.work = work;

	runOnAllThreads(workChunks, &job);

	side->unset = job.unset;
	side->nLegal = job.nLegal;
	return job.updated;
}

void initializePattern(SideWork* side, ThreadData* data, TBPattern* pattern)
{
	pattern->rmobData = (int8_t*) large_page_alloc(pattern->nIndex * sizeof(int8_t));
	pattern->accrual = (uint8_t*) large_page_alloc(pattern->nIndex * sizeof(uint8_t));
	pattern->marks = (uint8_t*) large_page_alloc(pattern->nIndex * sizeof(uint8_t));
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
			pattern->copies[i]->marks = pattern->marks;
			pattern->copies[i]->dto = pattern->dto;
			pattern->copies[i]->dtoBeta = pattern->dtoBeta;
			pattern->copies[i]->rmobBeta = pattern->rmobBeta;
			pattern->copies[i]->resetRmob = pattern->resetRmob;
			pattern->copies[i]->resetDtoShort = pattern->resetDtoShort;
			pattern->copies[i]->resetDtoLong = pattern->resetDtoLong;
		}
	}



	//Parts of the extra data, each one is always made by the same thread

	uint64_t indexPerThread = pattern->nIndex / ((uint64_t) nThreads);
	uint64_t residual = pattern->nIndex % ((uint64_t) nThreads);

	for(uint64_t i=0; i < (uint64_t) nThreads; i++)
	{
		(data+i)->nIndices = indexPerThread + (i < residual);
		(data+i)->firstIndex = i * indexPerThread + min(i, residual);
		(data+i)->pattern = pattern->copies[numaNodes[i]];
	}

	//Chunks of the solver, each one is taken by the first available thread

	uint64_t chunkSize = pattern->nIndex / ((uint64_t) nThreads * CHUNKS_PER_THREAD) + 1;
	chunkSize = max(chunkSize, (uint64_t) MIN_CHUNK);
	chunkSize = (chunkSize + 63) / 64 * 64; //threads don't write to the same cache lines

	side->pattern = pattern;
	side->nChunks = (pattern->nIndex + chunkSize - 1) / chunkSize;
	side->chunks = (WorkChunk*) calloc(side->nChunks, sizeof(WorkChunk));
	if(!side->chunks)
	{
		fprintf(stderr, "%s: out of memory\n", pattern->pattern);
		exit(EXIT_FAILURE);
	}

	for(uint64_t i=0; i < side->nChunks; i++)
	{
		side->chunks[i].firstIndex = i * chunkSize;
		side->chunks[i].nIndices = min(chunkSize, pattern->nIndex - i * chunkSize);
		side->chunks[i].unset = 1; //has to be visited. It is counted from 0 in threadInitializePattern
	}

	runOnChunks(side, threadInitializePattern);
	pattern->nLegal = side->nLegal;
}

typedef struct StatisticsJob
{
	TBStats* total;
	TBStats** stats; //of each thread
	int nextScore;
} StatisticsJob;

//Each score is added by a single thread. The statistics of the threads are cleared for the next pattern

static void workStatistics(int thread, void* arg)
{
	(void) thread;
	StatisticsJob* job = (StatisticsJob*) arg;
	int i;

	while((i = __atomic_fetch_add(&(job->nextScore), 1, __ATOMIC_RELAXED)) < 256)
		for(int j=0; j < nThreads; j++)
		{
			TBStats* stats = job->stats[j];
			if(!stats || !stats->positionsPerScore[i])
				continue;

			job->total->positionsPerScore[i] += stats->positionsPerScore[i];
			for(int k=0; k<2048; k++)
				job->total->positionsPerFullScore[i][k] += stats->positionsPerFullScore[i][k];
			if(stats->longestPerScore[i] > job->total->longestPerScore[i])
			{
				job->total->longestPerScore[i] = stats->longestPerScore[i];
				strcpy(job->total->longestFenPerScore[i], stats->longestFenPerScore[i]);
			}

			stats->positionsPerScore[i] = 0;
			memset(stats->positionsPerFullScore[i], 0, sizeof(stats->positionsPerFullScore[i]));
			stats->longestPerScore[i] = 0;
		}
}

void updatePatternStatistics(SideWork* side)
{
	StatisticsJob job = {side->pattern->stats, side->stats, 0};
	runOnAllThreads(workStatistics, &job);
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

		static TBStats** threadStats[2];
		ThreadData* data[2]; //White to play and black to play
		SideWork sides[2];
		memset(sides, 0, sizeof(sides));

		for(int j=0; j<2; j++)
		{
			if(!threadStats[j])
				threadStats[j] = (TBStats**) calloc(nThreads, sizeof(TBStats*));
			sides[j].stats = threadStats[j];

			data[j] = (ThreadData*) calloc(nThreads, sizeof(ThreadData));
			for(int k=0; k<nThreads; k++)
			{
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
			initializePattern(sides+j, data[j], patterns[j]);
			freeDependencies(patterns[j]);
		}

		for(int j=0; j<2; j++)
		{
			sides[j].otherSide = patterns[1-j];

			//If the file is symmetric, only one side is saved

			XtraLog* xtraLog = j < step ? openXtraLog(patterns[j]) : NULL;
			for(int k=0; k<nThreads; k++)
				(data[j]+k)->xtraLog = xtraLog;

		}

		//Compute the tablebase

		processPattern(sides, data);


		//Update the pattern statistics

		for(int j=0; j<2; j++)
			updatePatternStatistics(sides+j);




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
			free(patterns[j]->marks);
			free(patterns[j]->stats);
			for(int k=0; k<nThreads; k++)
			{
				free((data[j]+k)->xtraChunks);
				free((data[j]+k)->xtraWords);
			}
			closeXtraLog(data[j]->xtraLog);
			free(patterns[j]->rmobData);
			free(patterns[j]->dto);
			free(data[j]);
			free(sides[j].chunks);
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

/*
 * Marks. The value of a position only depends on the ones after its moves. So after a first pass over all the unset positions, a position is only
 * computed again if one of these has changed: when a position changes, the ones which can reach it are marked, by playing the pieces of the other
 * side backwards. Resets don't need it, as their values are known before solving. A side is never marked while it is being computed.
 *   0               nothing to do
 *   1 to MARK_LAST  the value is known, but is only set once dtoThreshold gets there
 *   MARK_CHANGED    to be computed in the next pass
 */

#define MARK_LAST 254
#define MARK_CHANGED 255

//Marks the positions of the other side from which a move leads to b. Moves with captures or pawns are resets

static void markPrevious(const Board* b, TBPattern* previous)
{
	MovegenData* movegen = previous->movegenData;
	int mover = 1 - b->us;
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];

	Board p = *b;
	p.us = mover;

	for(int piece=0; piece<6; piece++)
	{
		if(piece == 1)
			continue;

		uint64_t pieces = b->pieces[piece][mover];

		while(pieces)
		{
			int to = pop_lsb(&pieces);
			uint64_t from = 0;

			if(piece == 0)
				from = movegen->kingAttacks[to];
			if(piece == 2)
				from = movegen->knightAttacks[to];
			if((piece == 3) || (piece == 5))
				from |= movegen->bishopAttacks[to][pext(occupancy, movegen->bishopMasks[to])];
			if((piece == 4) || (piece == 5))
				from |= movegen->rookAttacks[to][pext(occupancy, movegen->rookMasks[to])];

			from &= ~occupancy;

			while(from)
			{
				uint64_t change = squareToSquareBB(to) | squareToSquareBB(pop_lsb(&from));
				p.pieces[piece][mover] = b->pieces[piece][mover] ^ change;
				p.allPieces[mover] = b->allPieces[mover] ^ change;

				if(checkers(&p, b->us, movegen)) //the side which has just moved can't be in check, nor next to the other king
					continue;

				uint64_t index = previous->pawnful ? boardToIndexPawnful(&p, previous, boardToIndex) : boardToIndexPawnless(&p, previous, boardToIndex);
				__atomic_store_n(previous->marks + index, MARK_CHANGED, __ATOMIC_RELAXED);
			}

			p.pieces[piece][mover] = b->pieces[piece][mover];
			p.allPieces[mover] = b->allPieces[mover];
		}
	}
}

//First marked position from i, or end if there is none

static inline uint64_t nextMark(const uint8_t* marks, uint64_t i, uint64_t end)
{
	while(i < end)
	{
		uint64_t eight;
		if(i + 8 <= end)
		{
			memcpy(&eight, marks + i, sizeof(uint64_t));
			if(!eight)
			{
				i += 8;
				continue;
			}
			return i + (uint64_t) ctz(eight) / 8;
		}
		if(marks[i])
			return i;
		i++;
	}
	return end;
}

//Sets the positions where a side can force the score rmobThreshold whatever the accrual (lower than it), with a distance up to dtoThreshold.
//A position whose moves all have a final value but which is not in this case remains unset: the preferred distance depends on the accrual

void* threadUpdateMatesStalemates(void* arg)
{

	ThreadData* data = (ThreadData*) arg;

	TBPattern* pattern = data->pattern;
	TBPattern* other = data->otherSide->copies[data->numaNode];

	uint64_t end = data->firstIndex + data->nIndices;

	for(uint64_t i = data->firstIndex; i < end; i++)
	{
		if(!data->allPositions)
		{
			i = nextMark(pattern->marks, i, end);
			if(i == end)
				break;

			if((pattern->marks[i] != MARK_CHANGED) && (pattern->marks[i] > data->dtoThreshold))
			{
				data->updated += 1; //there may be something shorter, we need to keep iterating
				continue;
			}
		}

		pattern->marks[i] = 0;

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
			{
				setPosition(data, i, (int8_t) rmob, (uint16_t) dto);
				markPrevious(&b, other);
			}
			else
				pattern->marks[i] = (uint8_t) min_int(dto, MARK_LAST);
		}
		else if(!unknownOutcomes && (rmob <= - data->rmobThreshold))
		{
			data->updated += 1;
			setPosition(data, i, (int8_t) rmob, (uint16_t) dto);
			markPrevious(&b, other);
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

	TBPattern* pattern = data->pattern;
	TBPattern* other = data->otherSide->copies[data->numaNode];
	int threshold = data->rmobThreshold;

	uint64_t end = data->firstIndex + data->nIndices;

	for(uint64_t i = data->firstIndex; i < end; i++)
	{
		if(!data->allPositions)
		{
			i = nextMark(pattern->marks, i, end);
			if(i == end)
				break;
		}

		pattern->marks[i] = 0;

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
			markPrevious(&b, other);
		}
	}

	return NULL;
}

void* threadSet(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(!(data->pattern->accrual[i] & 128)) // position is unset
			setPosition(data, i, data->rmobThreshold, data->dtoThreshold);

	return NULL;
}

void* threadSet2(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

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

static uint64_t runOnBothSides(SideWork sides[2], void* (*work)(void*))
{
	uint64_t updated = runOnChunks(sides, work);
	return updated + runOnChunks(sides+1, work);
}

//Repeats passes until nothing changes, the first one over all the unset positions and the next ones over the marked ones

static void repeatPasses(SideWork sides[2], void* (*work)(void*))
{
	sides[0].dtoThreshold = sides[1].dtoThreshold = 1;
	sides[0].allPositions = sides[1].allPositions = 1;

	while(runOnBothSides(sides, work))
	{
		sides[0].allPositions = sides[1].allPositions = 0;
		sides[0].dtoThreshold++;
		sides[1].dtoThreshold++;
	}
}

void processPattern(SideWork sides[2], ThreadData* data[2])
{

	//Mates and Stalemates - simpler because path independent

	for(int8_t rMobThreshold = 127; rMobThreshold > 125; rMobThreshold--)
	{
		sides[0].rmobThreshold = sides[1].rmobThreshold = rMobThreshold;
		repeatPasses(sides, threadUpdateMatesStalemates);
	}

	if(!(sides[0].unset + sides[1].unset))
		return;

	//Other reset mobilities

	//Everything that is not mate/stalemate and that has legal non-resets is potentially path dependent (value depends on what accrual happened before), so we allocate some extra data to
	//keep track of this

	runOnBothSides(sides, threadAllocateXtraData);

	for(int8_t rMobThreshold = 125; (rMobThreshold >0) && (sides[0].unset + sides[1].unset); rMobThreshold--)
	{
		//First we set values for all positions assuming reached with -GX (alpha side) GX (beta side) accrual.

		sides[0].rmobThreshold = sides[1].rmobThreshold = rMobThreshold;

		runOnBothSides(sides, threadSetAlphaBeta);

		repeatPasses(sides, threadUpdateRMob);

		//We store what's needed as extradata to be able to recover status of positions in unnatural accrual.
		//This has to be done now, as the alphas and betas at this accrual are overwritten below

		recordXtraData(data, rMobThreshold);

		//Now for those whose natual accrual is -GX, it does not go further - the position is set at this point

		runOnBothSides(sides, threadSet2);

		//Now we can also complete all the unconditionals GX in N moves / -GX in N moves

		repeatPasses(sides, threadUpdateMatesStalemates);

		//Everything is set: the final values hold for all lower accruals. Otherwise the next iteration records them

		if(!(sides[0].unset + sides[1].unset) && (rMobThreshold > 1))
			recordXtraData(data, rMobThreshold - 1);
	}

	//Anything unset has rmob > the maximum rmob we considered in the above loop, it is a "real draw"

	sides[0].rmobThreshold = sides[1].rmobThreshold = 0;
	sides[0].dtoThreshold = sides[1].dtoThreshold = 0;
	runOnBothSides(sides, threadSet);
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
