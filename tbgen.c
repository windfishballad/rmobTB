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

//Whether a side holds an accrual at least as good for it as the score, which the other side then tries to undo: by a reset, or by obtaining something
//better than this accrual. For the side to play, accrual is negative if it has conceded it, and 0 if there is none

static inline int isHeld(int rmob, int accrual)
{
	return (accrual < 0) ? (rmob >= accrual) && (rmob <= 0) : (accrual > 0) && (rmob <= accrual) && (rmob >= 0);
}

/*
 * Outcome of a move or of a position, for the side to play, given an accrual:
 *   dto   moves of the side which benefits from the score until it is there for good, 0 if it already is
 *   hold  plies until a held accrual is undone, 0 if it can't be or if no accrual is held. With these flags:
 *           none                        the side which benefits can force the end by itself: hold only tells how long it could wait while still able to
 *           HOLD_WAITS                  it can't, and the other side can undo the accrual without giving it this possibility
 *           HOLD_WAITS and HOLD_YIELDS  it can't, but the other side can only undo the accrual by giving it
 *           with HOLD_GIVES_UP too      the other side can't undo the accrual at all before: hold is the time until it gives a forced end for nothing
 * With equal scores, by order of preference (see classOf):
 * - The side which benefits: forced end, shortest dto; accrual which can only be undone by giving a forced end, shortest hold; same
 *   without undoing it; longest hold. Without any
 *   accrual held: forced end, then shortest dto
 * - The other side: undoing the accrual as fast as possible without giving a forced end; undoing it as fast as possible;
 *   giving a forced end as fast as possible. If all its moves give one, only dto matters. Without any accrual held: end not forced, then longest dto
 * - Then the shortest dto for the side which benefits, the longest one for the other side
 */

typedef struct Outcome
{
	int rmob, dto, hold;
} Outcome;

static inline int isBenefiting(int rmob, int accrual)
{
	return rmob ? rmob > 0 : accrual > 0;
}

//Order of preference between moves with the same score, the highest is the best

static inline int classOf(int hold, int held, int benefits)
{
	int waits = hold & HOLD_WAITS, yields = hold & HOLD_YIELDS;

	if(!held)
		return benefits ? !waits : waits != 0;
	if(benefits)
		return !waits ? 3 : !yields ? 0 : (hold & HOLD_GIVES_UP) ? 1 : 2;
	if(waits)
		return !yields ? 5 : (hold & HOLD_GIVES_UP) ? 1 : 3;
	return (hold & HOLD_MASK) == 1 ? 4 : (hold & HOLD_MASK) ? 2 : 0; //undone by this move, not undone yet, or there for good
}

//Whether a move is better than another one with the same score

static inline int isBetterMove(int dto1, int hold1, int dto2, int hold2, int held, int benefits)
{
	int class1 = classOf(hold1, held, benefits), class2 = classOf(hold2, held, benefits);

	if(class1 != class2)
		return class1 > class2;

	if(held && (hold1 & HOLD_WAITS) && ((hold1 & HOLD_MASK) != (hold2 & HOLD_MASK)))
		return ((hold1 & HOLD_MASK) > (hold2 & HOLD_MASK)) == (benefits && !(hold1 & HOLD_YIELDS));

	return benefits ? dto1 < dto2 : dto1 > dto2;
}

//Adds an en passant capture to the outcome of the other moves, or of another one

static Outcome addCapture(Outcome a, Outcome capture, int accrual)
{
	if(a.rmob != capture.rmob)
		return a.rmob > capture.rmob ? a : capture;

	int held = isHeld(a.rmob, accrual), benefits = isBenefiting(a.rmob, accrual);
	int waits = a.hold & HOLD_WAITS, captureWaits = capture.hold & HOLD_WAITS;
	Outcome res = a;

	if(benefits)
		return isBetterMove(capture.dto, capture.hold, a.dto, a.hold, held, benefits) ? capture : a;

	if(!held)
	{
		if(waits == captureWaits)
			res.dto = max_int(a.dto, capture.dto);
		return (captureWaits && !waits) ? capture : res;
	}

	int same = (a.hold & ~HOLD_WAITS) == 1; //undone by a move which leads to the same case as capture

	if(captureWaits)
	{
		if(waits && same)
			capture.dto = max_int(a.dto, capture.dto);
		return capture;
	}

	if(!waits) //only forced ends
	{
		capture.dto = max_int(a.dto, capture.dto);
		return capture;
	}

	if(!(a.hold & HOLD_YIELDS))
		return a;
	if((a.hold & ~HOLD_WAITS) == (HOLD_YIELDS | 1))
		capture.dto = max_int(a.dto, capture.dto);
	capture.hold = HOLD_WAITS | HOLD_YIELDS | 1;
	return capture;
}

//Distance for the side which has just moved, from the one for the other side. Moves of the side which benefits are counted

static inline int dtoAfterMove(int rmob, int dto)
{
	return ((rmob > 0) && (dto < 2047)) ? dto + 1 : dto;
}

static inline int holdAfterMove(int hold)
{
	return (hold && (hold < HOLD_MASK)) ? hold + 1 : hold;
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

static void setPosition(ThreadData* data, uint64_t i, int8_t rmob, uint16_t dto, uint16_t hold)
{
	TBPattern* pattern = data->pattern;
	uint8_t score = encodeFromRmob(rmob);

	if((dto == 2047) || ((hold & HOLD_MASK) == HOLD_MASK))
	{
		fprintf(stderr, "%s: a distance is too long\n", pattern->pattern);
		exit(EXIT_FAILURE);
	}

	//The value is now final. It is new for the extra data if it is different, or if it was the accrual itself

	if((pattern->rmobData[i] != rmob) || ((pattern->dto[i] & 2047) != dto) || (pattern->hold[i] != hold) || (rmob == - data->rmobThreshold) || !dto)
		pattern->dto[i] |= XTRA_CHANGED;
	if((pattern->rmobBeta[i] != rmob) || ((pattern->dtoBeta[i] & 2047) != dto) || (pattern->holdBeta[i] != hold) || (rmob == data->rmobThreshold) || !dto)
		pattern->dtoBeta[i] |= XTRA_CHANGED;

	pattern->accrual[i] |= 128;
	pattern->rmobData[i] = rmob;
	pattern->rmobBeta[i] = rmob;
	pattern->hold[i] = hold;
	pattern->holdBeta[i] = hold;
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

//Adds the outcome of a reset to the ones of a position. For the best score, resetDto is the distance of the best reset:
//  - If the side to play benefits from it, the shortest one among the resets after which it can force the end if there are any, otherwise among all of them
//  - Otherwise, the longest one among the resets after which the end is not forced if there are any, otherwise among all of them
//With RESET_WAITS if the end is not forced. As it is the highest bit, this is the lowest or the highest value

static void addReset(TBPattern* pattern, uint64_t i, int8_t rmob, int dto, int waits)
{
	uint16_t* best = pattern->resetDto + i;
	uint16_t value = (uint16_t) (dto | (waits ? RESET_WAITS : 0));

	if(rmob < pattern->resetRmob[i])
		return;

	if((rmob > pattern->resetRmob[i]) || (rmob > 0 ? value < *best : value > *best))
		*best = value;
	pattern->resetRmob[i] = rmob;
}

void* threadInitializePattern(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		data->pattern->dtoBeta[i]=0;
		data->pattern->hold[i]=0;
		data->pattern->holdBeta[i]=0;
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
			data->pattern->resetDto[i] = 0;


			//Keep the best score attainable by a reset, with the distances needed to choose between the ones having it (see addReset)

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

					int candidateDto = dtoAfterMove(candidateRmob, TBPatterns[key]->dto[index] & 2047);
					int candidateWaits = (TBPatterns[key]->dto[index] & DTO_WAITS) != 0;

					if(b.epSquare)
					{
						Move epMoves[2];
						int nep = generate_en_passant(&b, epMoves, data->pattern->movegenData);
						int otherMoves = nep ? countLegalMoves(&b, data->pattern->movegenData) : 0;
						int accrual = - ownMobility(otherMoves, b.checkers != 0); //conceded by the other side
						int found = 0;
						Outcome ep = {0, 0, 0};

						//The other side chooses, its scores are the opposite ones and it counts our move too

						Outcome others = {- candidateRmob, candidateDto, (candidateWaits ? HOLD_WAITS : 0) | ((TBPatterns[key]->dto[index] & DTO_YIELDS) ? HOLD_YIELDS : 0) | (!isHeld(- candidateRmob, accrual) ? 0
								: (TBPatterns[key]->dto[index] & DTO_UNDONE_NEXT) ? 1 : (TBPatterns[key]->dto[index] & (2047 | DTO_WAITS)) ? 2 : 0)}; //only 1 matters: en passant is a reset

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

								Outcome capture;
								capture.rmob = - TBPatterns[key]->rmobData[index];
								capture.dto = capture.rmob ? min_int((TBPatterns[key]->dto[index] & 2047) + 1, 2047) : 0; //one move of either side
								capture.hold = isHeld(capture.rmob, accrual) | ((TBPatterns[key]->dto[index] & DTO_WAITS) ? HOLD_WAITS : 0);

								ep = found ? addCapture(ep, capture, accrual) : capture;
								found = 1;

								undoMove(&b, &epMoves[mep]);
							}
						}

						if(found)
						{
							if(otherMoves > 0) //otherwise it is not a mate or a stalemate if there is a legal en passant
								ep = addCapture(others, ep, accrual);
							candidateRmob = (int8_t) - ep.rmob;
							candidateDto = ep.dto;
							candidateWaits = (ep.hold & HOLD_WAITS) != 0;
						}
					}

					addReset(data->pattern, i, candidateRmob, candidateDto, candidateWaits);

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
	pattern->resetDto = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));

	pattern->hold = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));
	pattern->holdBeta = (uint16_t*) large_page_alloc(pattern->nIndex * sizeof(uint16_t));

	pattern->previous = (PreviousValues*) large_page_alloc(pattern->nIndex * sizeof(PreviousValues));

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
			pattern->copies[i]->resetDto = pattern->resetDto;
			pattern->copies[i]->hold = pattern->hold;
			pattern->copies[i]->holdBeta = pattern->holdBeta;
			pattern->copies[i]->previous = pattern->previous;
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
	{
		removeTemporary(tempXtraPath, file->patternKeys[i], "xtraU");
		removeTemporary(tempXtraPath, file->patternKeys[i], "holdU");
	}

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
			runOnThreads(threadFinishDto, data[j], sizeof(ThreadData), nThreads);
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
			free(patterns[j]->resetDto);
			free(patterns[j]->hold);
			free(patterns[j]->holdBeta);
			free(patterns[j]->previous);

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
//A position whose moves all have a final value but which is not in this case remains unset: the preferred distance depends on the accrual.
//Two series of passes are needed: with forcedOnly, positions where the side which benefits can force the end, then the other ones

static int forcedOnly;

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

		//For each score, dto[1] is for the moves after which the end is not forced

		int rmob = pattern->resetRmob[i], dto[2] = {-1, -1};

		if(rmob > -128)
			dto[pattern->resetDto[i] >= RESET_WAITS] = pattern->resetDto[i] & 2047; //for a side which doesn't benefit, dto[0] is not used if there is a dto[1]

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);

			if(other->accrual[index] & 128)
			{
				int candidateRmob = - other->rmobData[index];

				if(candidateRmob >= rmob)
				{
					int candidateDto = dtoAfterMove(candidateRmob, other->dto[index] & 2047);
					int waits = (other->hold[index] & HOLD_WAITS) != 0;

					if(candidateRmob > rmob)
						dto[0] = dto[1] = -1;
					rmob = candidateRmob;
					if((dto[waits] < 0) || (rmob > 0 ? candidateDto < dto[waits] : candidateDto > dto[waits]))
						dto[waits] = candidateDto;
				}
			}
			else
				unknownOutcomes = 1;

			undoMove(&b, &(moves[j]));
		}

		//The side which benefits prefers to force the end, the other one to avoid it

		int waits = rmob > 0 ? dto[0] < 0 : dto[1] >= 0;

		if(waits && forcedOnly) //done once all the forced ones are known
			continue;

		if(rmob >= data->rmobThreshold)
		{
			data->updated += 1; //if there may be something shorter, we need to keep iterating
			if(dto[waits] <= data->dtoThreshold)
			{
				setPosition(data, i, (int8_t) rmob, (uint16_t) dto[waits], waits ? HOLD_WAITS : 0);
				markPrevious(&b, other);
			}
			else
				pattern->marks[i] = (uint8_t) min_int(dto[waits], MARK_LAST);
		}
		else if(!unknownOutcomes && (rmob <= - data->rmobThreshold))
		{
			data->updated += 1;
			setPosition(data, i, (int8_t) rmob, (uint16_t) dto[waits], waits ? HOLD_WAITS : 0);
			markPrevious(&b, other);
		}
	}

	return NULL;
}

//Updates the scores of unset positions for a side to play which has conceded -rmobThreshold (alpha) or secured rmobThreshold (beta).
//They are computed again from the ones of the other side, until nothing changes. The side which has conceded is the one making progress,
//as a side which could get more than what it has secured would have been set at a higher threshold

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

		//Without any progress, what has been conceded stands

		int beta = pattern->resetRmob[i]; //-128 if there is none
		int alpha = max_int(beta, - threshold);

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);
			int set = other->accrual[index] & 128; //then rmobData is the final value

			alpha = max_int(alpha, - (set ? other->rmobData[index] : other->rmobBeta[index]));
			beta = max_int(beta, - other->rmobData[index]);

			undoMove(&b, &(moves[j]));
		}

		if((alpha != pattern->rmobData[i]) || (beta != pattern->rmobBeta[i]))
		{
			//Scores only move away from the ones of the previous accrual, so this is a change for the extra data

			if(alpha != pattern->rmobData[i])
				pattern->dto[i] |= XTRA_CHANGED;
			if(beta != pattern->rmobBeta[i])
				pattern->dtoBeta[i] |= XTRA_CHANGED;

			pattern->rmobData[i] = (int8_t) alpha;
			pattern->rmobBeta[i] = (int8_t) beta;
			data->updated += 1;
			markPrevious(&b, other);
		}
	}

	return NULL;
}

/*
 * Distances, once the scores for an accrual are known. Only the moves which keep the score count. For all the unset positions, and for both an accrual
 * conceded by the side to play (alpha) and secured by it (beta):
 *   1. threadStartDistances: nothing is known, no accrual can be undone and no end is forced
 *   2. threadUpdateHold: how long held accruals can be kept, as for the distance to a mate. The ones which can't be undone are still at 0 at the end
 *   3. threadSetStanding: these are there for good, in 0
 *   4. threadUpdateDto with waitingPhase 0: going backwards from there and from resets, positions where the end is forced
 *   5. threadClearHold, threadRefineHold with yieldingPhase 0: hold again, now that this is known. Only moves which stay in the same case count
 *   6. threadSetYields, threadRefineHold with yieldingPhase 1: for the ones left, how fast the accrual can be undone by giving a forced end. Both sides
 *      want it. Then the same with yieldingPhase 2 for the ones still left: how fast a forced end can be given without undoing it
 *   7. threadUpdateDto with waitingPhase 1: the positions where the end is not forced
 *   8. threadCompare: finds what changed since the previous accrual, for the extra data
 */

#define DTO_UNKNOWN 2047

static int waitingPhase;

void* threadStartDistances(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	TBPattern* pattern = data->pattern;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		pattern->dto[i] = (uint16_t) ((pattern->dto[i] & ~2047u) | DTO_UNKNOWN);
		pattern->dtoBeta[i] = (uint16_t) ((pattern->dtoBeta[i] & ~2047u) | DTO_UNKNOWN);
		pattern->hold[i] = pattern->holdBeta[i] = (uint16_t) HOLD_WAITS;
	}

	return NULL;
}

//The shortest of two holds, or the longest one. 0 means for ever

static inline int chooseHold(int a, int b, int longest)
{
	if(!a || !b)
		return longest ? 0 : a | b;
	return longest ? max_int(a, b) : min_int(a, b);
}

void* threadUpdateHold(void* arg)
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

		int alpha = pattern->rmobData[i], beta = pattern->rmobBeta[i];
		int alphaHeld = isHeld(alpha, - threshold), betaHeld = isHeld(beta, threshold);

		if(!alphaHeld && !betaHeld)
			continue;

		Board b;
		Move moves[256];
		indexToBoard(i, &b, pattern, 1);

		int nMoves = generate_non_resets(&b, moves, pattern->movegenData);

		//Resets undo the accrual

		int alphaHold = pattern->resetRmob[i] == alpha;
		int betaHold = pattern->resetRmob[i] == beta, betaFound = betaHold;

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);
			int set = other->accrual[index] & 128;

			//If the other side has just conceded more than what it holds, the accrual is undone

			if(alphaHeld && (alpha == - (set ? other->rmobData[index] : other->rmobBeta[index])))
				alphaHold = chooseHold(alphaHold, set ? 1 : holdAfterMove(other->holdBeta[index] & HOLD_MASK), 0);

			if(betaHeld && (beta == - other->rmobData[index]))
			{
				int hold = holdAfterMove(other->hold[index] & HOLD_MASK);
				betaHold = betaFound ? chooseHold(betaHold, hold, 1) : hold;
				betaFound = 1;
			}

			undoMove(&b, &(moves[j]));
		}

		int changed = 0;

		if(alphaHeld && (alphaHold != (pattern->hold[i] & HOLD_MASK)))
		{
			pattern->hold[i] = (uint16_t) (alphaHold | HOLD_WAITS);
			changed = 1;
		}
		if(betaHeld && (betaHold != (pattern->holdBeta[i] & HOLD_MASK)))
		{
			pattern->holdBeta[i] = (uint16_t) (betaHold | HOLD_WAITS);
			changed = 1;
		}

		if(changed)
		{
			data->updated += 1;
			markPrevious(&b, other);
		}
	}

	return NULL;
}

void* threadSetStanding(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	TBPattern* pattern = data->pattern;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		for(int beta=0; beta<2; beta++)
		{
			int accrual = beta ? data->rmobThreshold : - data->rmobThreshold, rmob = beta ? pattern->rmobBeta[i] : pattern->rmobData[i];
			uint16_t* hold = (beta ? pattern->holdBeta : pattern->hold) + i;
			uint16_t* dto = (beta ? pattern->dtoBeta : pattern->dto) + i;

			if(!isHeld(rmob, accrual) || (*hold & HOLD_MASK))
				continue;

			if(rmob != accrual)
			{
				fprintf(stderr, "%s: position %" PRIu64 " can't get its score\n", pattern->pattern, i);
				exit(EXIT_FAILURE);
			}

			*hold = 0;
			*dto &= (uint16_t) ~2047u;
		}
	}

	return NULL;
}

static int yieldingPhase;

void* threadClearHold(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	TBPattern* pattern = data->pattern;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(!(pattern->accrual[i] & 128))
		{
			pattern->hold[i] &= HOLD_WAITS;
			pattern->holdBeta[i] &= HOLD_WAITS;
		}

	return NULL;
}

void* threadSetYields(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	TBPattern* pattern = data->pattern;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;
		const uint16_t flags = HOLD_WAITS | (yieldingPhase == 2 ? HOLD_YIELDS : 0), added = yieldingPhase == 2 ? HOLD_GIVES_UP : HOLD_YIELDS;

		if((pattern->hold[i] == flags) && isHeld(pattern->rmobData[i], - data->rmobThreshold))
			pattern->hold[i] |= added;
		if((pattern->holdBeta[i] == flags) && isHeld(pattern->rmobBeta[i], data->rmobThreshold))
			pattern->holdBeta[i] |= added;
	}

	return NULL;
}

//A move for the hold of a position in the same case. res is -1 before the first one, and 0 is for ever

static inline int addHold(int res, int hold, int longest)
{
	return res < 0 ? hold : chooseHold(res, hold, longest);
}

void* threadRefineHold(void* arg)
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

		int rmob[2] = {pattern->rmobData[i], pattern->rmobBeta[i]};
		uint16_t* holds[2] = {pattern->hold + i, pattern->holdBeta + i};
		int done[2];
		done[0] = !isHeld(rmob[0], - threshold) || (!(*(holds[0]) & HOLD_WAITS) && !(pattern->dto[i] & 2047));
		done[1] = !isHeld(rmob[1], threshold) || (!(*(holds[1]) & HOLD_WAITS) && !(pattern->dtoBeta[i] & 2047));

		if(yieldingPhase)
			for(int beta=0; beta<2; beta++)
				done[beta] |= !(*(holds[beta]) & (yieldingPhase == 2 ? HOLD_GIVES_UP : HOLD_YIELDS));

		if(done[0] && done[1])
			continue;

		Board b;
		Move moves[256];
		indexToBoard(i, &b, pattern, 1);

		int nMoves = generate_non_resets(&b, moves, pattern->movegenData);
		int res[2] = {-1, -1};

		if(pattern->resetRmob[i] == rmob[0])
		{
			int anyWaits = pattern->resetDto[i] >= RESET_WAITS; //otherwise they all give a forced end
			if((yieldingPhase == 1) || (!yieldingPhase && (anyWaits == ((*(holds[0]) & HOLD_WAITS) != 0))))
				res[0] = 1;
		}
		if((pattern->resetRmob[i] == rmob[1]) && !yieldingPhase && ((pattern->resetDto[i] >= RESET_WAITS) == ((*(holds[1]) & HOLD_WAITS) != 0)))
			res[1] = 1;

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);
			int set = other->accrual[index] & 128;

			for(int beta=0; beta<2; beta++)
			{
				int fromSet = beta || set;
				if(done[beta] || (rmob[beta] != - (fromSet ? other->rmobData[index] : other->rmobBeta[index])))
					continue;

				int child = fromSet ? other->hold[index] : other->holdBeta[index];
				int undone = !beta && set, hold = undone ? 1 : holdAfterMove(child & HOLD_MASK);

				if(yieldingPhase)
				{
					if(!(child & HOLD_WAITS)) //only for the side which has conceded
					{
						if(yieldingPhase == 1 ? undone : (child & HOLD_MASK) != 0) //if not undone, it must not be there for good
							res[beta] = addHold(res[beta], 1, 0);
					}
					else if((child & HOLD_YIELDS) && !undone && ((yieldingPhase == 2) == ((child & HOLD_GIVES_UP) != 0)))
						res[beta] = addHold(res[beta], hold, 0);
				}
				else if((child & HOLD_WAITS) == (*(holds[beta]) & HOLD_WAITS))
					res[beta] = addHold(res[beta], (!undone && (child & HOLD_YIELDS)) ? 0 : hold, beta);
			}

			undoMove(&b, &(moves[j]));
		}

		int changed = 0;

		for(int beta=0; beta<2; beta++)
		{
			int hold = max_int(res[beta], 0);
			if(!done[beta] && (hold != (*(holds[beta]) & HOLD_MASK)))
			{
				*(holds[beta]) = (uint16_t) ((*(holds[beta]) & ~HOLD_MASK) | hold);
				changed = 1;
			}
		}

		if(changed)
		{
			data->updated += 1;
			markPrevious(&b, other);
		}
	}

	return NULL;
}

//The best move with the right score seen so far for a side to play

typedef struct Choice
{
	int benefits, held;
	int anyWaits; //whether the end is not forced after one of them
	int forced; //best dto when the end is forced after the move, -1 if there is none
	int dto, hold; //best move, dto is -1 if there is none
} Choice;

static inline void startChoice(Choice* c, int rmob, int accrual)
{
	c->benefits = isBenefiting(rmob, accrual);
	c->held = isHeld(rmob, accrual);
	c->anyWaits = 0;
	c->forced = c->dto = -1;
	c->hold = 0;
}

static inline void addChoice(Choice* c, int dto, int hold)
{
	int waits = hold & HOLD_WAITS;
	c->anyWaits |= waits;

	if(!waits && ((c->forced < 0) || (c->benefits ? dto < c->forced : dto > c->forced)))
		c->forced = dto;

	if((c->dto < 0) || isBetterMove(dto, hold, c->dto, c->hold, c->held, c->benefits))
	{
		c->dto = dto;
		c->hold = hold;
	}
}

static inline void addResetChoice(Choice* c, const TBPattern* pattern, uint64_t i)
{
	int value = pattern->resetDto[i];
	addChoice(c, value & 2047, 1 | (value & RESET_WAITS ? HOLD_WAITS : 0));
}

//New distance, or DTO_UNKNOWN

static inline int chosenDto(const Choice* c)
{
	if(!waitingPhase && !c->benefits && c->anyWaits)
		return DTO_UNKNOWN;
	int dto = waitingPhase ? c->dto : c->forced;
	return dto < 0 ? DTO_UNKNOWN : dto;
}

void* threadUpdateDto(void* arg)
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

		int alpha = pattern->rmobData[i], beta = pattern->rmobBeta[i];

		//In 0 for good, or forced during the previous phase

		int doAlpha = waitingPhase ? pattern->hold[i] & HOLD_WAITS : (pattern->hold[i] & HOLD_MASK) || !isHeld(alpha, - threshold);
		int doBeta = waitingPhase ? pattern->holdBeta[i] & HOLD_WAITS : (pattern->holdBeta[i] & HOLD_MASK) || !isHeld(beta, threshold);

		if(!doAlpha && !doBeta)
			continue;

		Board b;
		Move moves[256];
		indexToBoard(i, &b, pattern, 1);

		int nMoves = generate_non_resets(&b, moves, pattern->movegenData);

		Choice alphaChoice, betaChoice;
		startChoice(&alphaChoice, alpha, - threshold);
		startChoice(&betaChoice, beta, threshold);

		if(pattern->resetRmob[i] == alpha)
			addResetChoice(&alphaChoice, pattern, i);
		if(pattern->resetRmob[i] == beta)
			addResetChoice(&betaChoice, pattern, i);

		for(int j=0; j < nMoves; j++)
		{
			if(!makeMove(&b, &(moves[j]), pattern->movegenData))
				continue;

			uint64_t index = data->pattern->pawnful ? boardToIndexPawnful(&b, other, boardToIndex) : boardToIndexPawnless(&b, other, boardToIndex);
			int set = other->accrual[index] & 128;

			if(doAlpha && (alpha == - (set ? other->rmobData[index] : other->rmobBeta[index])))
			{
				int hold = set ? other->hold[index] : other->holdBeta[index], dto = (set ? other->dto[index] : other->dtoBeta[index]) & 2047;
				addChoice(&alphaChoice, dtoAfterMove(alpha, dto), set ? 1 | (hold & HOLD_WAITS) : holdAfterMove(hold & HOLD_MASK) | (hold & ~HOLD_MASK));
			}

			if(doBeta && (beta == - other->rmobData[index]))
			{
				int hold = other->hold[index];
				addChoice(&betaChoice, dtoAfterMove(beta, other->dto[index] & 2047), holdAfterMove(hold & HOLD_MASK) | (hold & ~HOLD_MASK));
			}

			undoMove(&b, &(moves[j]));
		}

		int changed = 0;

		if(doAlpha)
		{
			int dto = chosenDto(&alphaChoice);
			if(dto != (pattern->dto[i] & 2047))
			{
				pattern->dto[i] = (uint16_t) ((pattern->dto[i] & ~2047u) | (unsigned) dto);
				if(!waitingPhase)
					pattern->hold[i] &= HOLD_MASK;
				changed = 1;
			}
		}
		if(doBeta)
		{
			int dto = chosenDto(&betaChoice);
			if(dto != (pattern->dtoBeta[i] & 2047))
			{
				pattern->dtoBeta[i] = (uint16_t) ((pattern->dtoBeta[i] & ~2047u) | (unsigned) dto);
				if(!waitingPhase)
					pattern->holdBeta[i] &= HOLD_MASK;
				changed = 1;
			}
		}

		if(changed)
		{
			data->updated += 1;
			markPrevious(&b, other);
		}
	}

	return NULL;
}

//Distances for the previous accrual, in 24 bits: 11 for dto, 2 for the case, 11 for hold. A longer hold is not known, and counts as a change each time:
//this only costs a few more entries in the extra data. Changes of the scores are found as they happen, by threadSetAlphaBeta and threadUpdateRMob

#define LONG_HOLD 2047u

static inline uint32_t packDistances(uint32_t dto, uint32_t hold)
{
	uint32_t flags = (hold & HOLD_WAITS ? 1 : 0) + (hold & HOLD_YIELDS ? 1 : 0) + (hold & HOLD_GIVES_UP ? 1 : 0); //each one needs the one before
	return dto | (flags << 11) | (((hold & HOLD_MASK) < LONG_HOLD ? (hold & HOLD_MASK) : LONG_HOLD) << 13);
}

//Whether it has changed. The new value replaces the previous one

static inline int updatePrevious(uint8_t previous[3], uint32_t value)
{
	uint32_t before = (uint32_t) previous[0] | ((uint32_t) previous[1] << 8) | ((uint32_t) previous[2] << 16);
	previous[0] = (uint8_t) value;
	previous[1] = (uint8_t) (value >> 8);
	previous[2] = (uint8_t) (value >> 16);
	return (value != before) || ((value >> 13) == LONG_HOLD);
}

void* threadCompare(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	TBPattern* pattern = data->pattern;
	int threshold = data->rmobThreshold;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		PreviousValues* p = pattern->previous + i;

		if(threshold == XTRA_FIRST_ACCRUAL) //first value of the extra data: the accrual, in 0
			memset(p, 0, sizeof(PreviousValues));

		int dto = pattern->dto[i] & 2047, dtoBeta = pattern->dtoBeta[i] & 2047;
		int missing = (isHeld(pattern->rmobData[i], - threshold) && (dto || (pattern->hold[i] & HOLD_WAITS)) && !(pattern->hold[i] & HOLD_MASK))
				|| (isHeld(pattern->rmobBeta[i], threshold) && (dtoBeta || (pattern->holdBeta[i] & HOLD_WAITS)) && !(pattern->holdBeta[i] & HOLD_MASK));

		if((dto == DTO_UNKNOWN) || (dtoBeta == DTO_UNKNOWN) || missing)
		{
			fprintf(stderr, "%s: position %" PRIu64 " has no distance for accrual %d, scores %d %d, holds %d %d\n", pattern->pattern, i, threshold,
					pattern->rmobData[i], pattern->rmobBeta[i], pattern->hold[i], pattern->holdBeta[i]);
			exit(EXIT_FAILURE);
		}

		if(updatePrevious(p->alpha, packDistances((uint32_t) dto, pattern->hold[i])))
			pattern->dto[i] |= XTRA_CHANGED;
		if(updatePrevious(p->beta, packDistances((uint32_t) dtoBeta, pattern->holdBeta[i])))
			pattern->dtoBeta[i] |= XTRA_CHANGED;
	}

	return NULL;
}

void* threadSet(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(!(data->pattern->accrual[i] & 128)) // position is unset
			setPosition(data, i, data->rmobThreshold, data->dtoThreshold, 0);

	return NULL;
}

void* threadSet2(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(data->pattern->accrual[i] == data->rmobThreshold) // position is unset and its accrual is at threshold
			setPosition(data, i, data->pattern->rmobData[i], data->pattern->dto[i] & 2047, data->pattern->hold[i]);

	return NULL;
}

//Starting scores for a new threshold. The ones of the previous threshold are kept if they are still possible, they can only improve for the side
//which has conceded, as it has conceded less. Scores equal to the accrual are a single value for the extra data: it changes if a score becomes equal to
//the accrual because of the new one only

void* threadSetAlphaBeta(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	TBPattern* pattern = data->pattern;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(pattern->accrual[i] & 128) //Position set or illegal
			continue;

		if(pattern->rmobData[i] == - data->rmobThreshold)
			pattern->dto[i] |= XTRA_CHANGED;
		if(pattern->rmobBeta[i] == data->rmobThreshold)
			pattern->dtoBeta[i] |= XTRA_CHANGED;

		if(pattern->rmobData[i] < - data->rmobThreshold)
			pattern->rmobData[i] = - data->rmobThreshold;
		if(pattern->rmobBeta[i] > data->rmobThreshold)
			pattern->rmobBeta[i] = data->rmobThreshold;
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

	//Mates and Stalemates - simpler because path independent, and always forced

	forcedOnly = 1;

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

		//Then the distances, now that all the scores are known for this accrual

		runOnBothSides(sides, threadStartDistances);
		repeatPasses(sides, threadUpdateHold);
		runOnBothSides(sides, threadSetStanding);

		waitingPhase = 0;
		repeatPasses(sides, threadUpdateDto);

		runOnBothSides(sides, threadClearHold);
		yieldingPhase = 0;
		repeatPasses(sides, threadRefineHold);
		for(yieldingPhase = 1; yieldingPhase <= 2; yieldingPhase++)
		{
			runOnBothSides(sides, threadSetYields);
			repeatPasses(sides, threadRefineHold);
		}

		waitingPhase = 1;
		repeatPasses(sides, threadUpdateDto);

		runOnBothSides(sides, threadCompare);

		//We store what's needed as extradata to be able to recover status of positions in unnatural accrual.
		//This has to be done now, as the alphas and betas at this accrual are overwritten below

		recordXtraData(data, rMobThreshold);

		//Now for those whose natual accrual is -GX, it does not go further - the position is set at this point

		runOnBothSides(sides, threadSet2);

		//Now we can also complete all the unconditionals GX in N moves / -GX in N moves

		for(forcedOnly = 1; forcedOnly >= 0; forcedOnly--)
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


//Leaves only what is saved in dto: the distance, whether a held accrual is undone by the next ply, and whether the end is not forced

void* threadFinishDto(void* arg)
{
	ThreadData* data = (ThreadData*) arg;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		data->pattern->dto[i] = (uint16_t) ((data->pattern->dto[i] & 2047) | ((data->pattern->hold[i] & (HOLD_GIVES_UP | HOLD_MASK)) == 1 ? DTO_UNDONE_NEXT : 0)
				| (data->pattern->hold[i] & HOLD_WAITS ? DTO_WAITS : 0) | (data->pattern->hold[i] & HOLD_YIELDS ? DTO_YIELDS : 0));

	return NULL;
}

void saveUncompressed(TBPattern* pattern)
{
	pthread_t writeThread[3];
	ThreadWriteData writeData[3];

	snprintf(writeData[0].path, sizeof(writeData[0].path), "%s/%s.rmobU", tempRmobPath, pattern->pattern);
	writeData[0].buffer = (char*) pattern->rmobData;
	writeData[0].size = pattern->nIndex * sizeof(int8_t);

	snprintf(writeData[1].path, sizeof(writeData[1].path), "%s/%s.dtoU", tempDtoPath, pattern->pattern);
	writeData[1].buffer = (char*) pattern->dto;
	writeData[1].size = pattern->nIndex * sizeof(uint16_t);

	snprintf(writeData[2].path, sizeof(writeData[2].path), "%s/%s.holdU", tempXtraPath, pattern->pattern);
	writeData[2].buffer = (char*) pattern->hold;
	writeData[2].size = pattern->nIndex * sizeof(uint16_t);

	for(int i=0; i<3; i++)
		pthread_create(writeThread+i,NULL,threadSaveUncompressed,(void*) (writeData+i));

	for(int i=0;i<3;i++)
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
