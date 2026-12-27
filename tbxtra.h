/*
 * tbxtra.h
 *
 * Extra data on disk while solving, as it can take more memory than everything else.
 *
 * Each thread appends the values which have changed at each accrual to the log of the pattern. When the pattern is solved, the log is merged
 * into the .xtraU file (see tbgen.h). The log is unlinked as soon as it is created: its space is released when the pattern is done, whatever happens.
 *
 * The log is a sequence of chunks, listed in ThreadData. For a thread and an accrual, entries are ordered by position. Each one is a uint32_t:
 *   bits 0-10 : dto
 *   bit  11   : XTRA_TRACKS flag
 *   bits 12-19: rmob (encodeFromRmob)
 *   bit  20   : 0 for alpha, 1 for beta
 *   bit  21   : another uint32_t follows with the hold, which is 0 otherwise
 *   bits 22-31: difference with the position of the previous entry (or with the first position of the thread).
 *               If it does not fit it is XTRA_LOG_LONG, and the next 2 uint32_t are the difference, low bits first, before the hold
 */

#ifndef TBXTRA_H_
#define TBXTRA_H_

#include <stdint.h>

#include "tb.h"
#include "tbgen.h"

typedef struct XtraLog
{
	int fd;
	uint64_t size; //in bytes, updated atomically
	char path[1100];
} XtraLog;

typedef struct XtraChunk
{
	uint64_t offset;
	uint32_t nWords;
	uint8_t accrual;
} XtraChunk;

XtraLog* openXtraLog(TBPattern* pattern);

void closeXtraLog(XtraLog* log);

void* threadAllocateXtraData(void* arg);

void* threadRecordXtraData(void* arg);

void recordXtraData(ThreadData* data[2], int8_t accrual);

//Writes the .xtraU file of a solved pattern

void saveXtraData(ThreadData* data, TBPattern* pattern);

#endif /* TBXTRA_H_ */
