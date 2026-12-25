/*
 * tbxtra.c
 *
 * See tbxtra.h
 */

#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "types.h"
#include "tb.h"
#include "tbgen.h"
#include "tbxtra.h"

#define XTRA_LOG_LONG 2047u
#define XTRA_LOG_WORDS (1u << 18) //largest chunk
#define XTRA_READ_WORDS (1u << 14) //read at once for each accrual when merging
#define XTRA_WRITE_BYTES (1u << 20)
#define XTRA_WINDOW 256 //positions merged at once

typedef struct XtraRun //entries of a thread for an accrual
{
	const XtraChunk* chunks;
	int nChunks;
	int chunk; //being read
	uint32_t wordsRead; //of this chunk
	uint32_t* buffer;
	uint32_t available, next; //in buffer
	uint8_t accrual;
	int done;
	uint64_t position; //of the current entry
	uint32_t word; //current entry
} XtraRun;

typedef struct XtraOutput //buffered writes at consecutive offsets
{
	uint8_t* buffer;
	size_t used;
	uint64_t offset;
} XtraOutput;

typedef struct XtraMergeData
{
	ThreadData* data;
	XtraLog* log;
	const char* path;
	int fd;
	int writeEntries; //0 to write the counts, 1 to write the offsets and the entries
	uint64_t nEntries;
	uint64_t firstEntry;
	uint64_t blocksOffset, countsOffset, entriesOffset; //in the file
} XtraMergeData;

static void fail(const char* path)
{
	perror(path);
	exit(EXIT_FAILURE);
}

static void* checkedMalloc(size_t size)
{
	void* res = malloc(size ? size : 1);
	if(!res)
		fail("Extra data");
	return res;
}

static void writeAt(int fd, const void* buffer, size_t size, uint64_t offset, const char* path)
{
	const char* bytes = (const char*) buffer;

	while(size)
	{
		ssize_t n = pwrite(fd, bytes, size, (off_t) offset);
		if((n < 0) && (errno == EINTR))
			continue;
		if(n <= 0)
			fail(path);
		bytes += n;
		size -= (size_t) n;
		offset += (uint64_t) n;
	}
}

static void readAt(int fd, void* buffer, size_t size, uint64_t offset, const char* path)
{
	char* bytes = (char*) buffer;

	while(size)
	{
		ssize_t n = pread(fd, bytes, size, (off_t) offset);
		if((n < 0) && (errno == EINTR))
			continue;
		if(n <= 0)
			fail(path);
		bytes += n;
		size -= (size_t) n;
		offset += (uint64_t) n;
	}
}

static void setAffinity(const ThreadData* data)
{
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
}

XtraLog* openXtraLog(TBPattern* pattern)
{
	XtraLog* log = (XtraLog*) checkedMalloc(sizeof(XtraLog));

	log->size = 0;
	snprintf(log->path, sizeof(log->path), "%s/%s.xtraLog", tempXtraPath, pattern->pattern);
	log->fd = open(log->path, O_RDWR | O_CREAT | O_TRUNC, 0666);

	if((log->fd < 0) || unlink(log->path))
		fail(log->path);

	return log;
}

void closeXtraLog(XtraLog* log)
{
	if(!log)
		return;
	close(log->fd);
	free(log);
}

//Marks the positions whose value may depend on the accrual

void* threadAllocateXtraData(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	setAffinity(data);

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
		if(!(data->pattern->accrual[i] & 128)) // position is unset
			data->pattern->dtoBeta[i] |= XTRA_PRESENT;

	return NULL;
}

static void writeChunk(ThreadData* data, const uint32_t* words, uint32_t nWords)
{
	if(!nWords)
		return;

	if(data->nXtraChunks == data->maxXtraChunks)
	{
		data->maxXtraChunks = data->maxXtraChunks ? 2 * data->maxXtraChunks : 128;
		data->xtraChunks = (XtraChunk*) realloc(data->xtraChunks, data->maxXtraChunks * sizeof(XtraChunk));
		if(!data->xtraChunks)
			fail("Extra data");
	}

	XtraChunk* chunk = data->xtraChunks + data->nXtraChunks++;
	chunk->nWords = nWords;
	chunk->accrual = (uint8_t) data->accrual;
	chunk->offset = __atomic_fetch_add(&(data->xtraLog->size), nWords * sizeof(uint32_t), __ATOMIC_RELAXED);
	writeAt(data->xtraLog->fd, words, nWords * sizeof(uint32_t), chunk->offset, data->xtraLog->path);
}

//Records the values of all path dependent positions when reached with accrual data->accrual, if they may have changed since the previous one.
//Positions already set no longer depend on accruals at this level or below, so their final value is recorded on both sides.

void* threadRecordXtraData(void* arg)
{
	ThreadData* data = (ThreadData*) arg;
	setAffinity(data);

	TBPattern* pattern = data->pattern;
	uint32_t* words = NULL;
	uint32_t nWords = 0;
	uint64_t previous = data->firstIndex;

	for(uint64_t i = data->firstIndex; i < data->firstIndex+data->nIndices; i++)
	{
		if(!((pattern->dto[i] | pattern->dtoBeta[i]) & XTRA_CHANGED) || !(pattern->dtoBeta[i] & XTRA_PRESENT))
			continue;

		int set = pattern->accrual[i] & 128;

		for(int beta=0; beta<2; beta++)
		{
			uint16_t* dto = (beta ? pattern->dtoBeta : pattern->dto) + i;
			if(!(*dto & XTRA_CHANGED))
				continue;

			*dto &= (uint16_t) ~XTRA_CHANGED;

			int8_t rmob = beta ? pattern->rmobBeta[i] : pattern->rmobData[i];
			uint32_t word = (((uint32_t) encodeFromRmob(rmob)) << 12) | (*dto & 2047u) | ((uint32_t) beta << 20);

			if(!set && (rmob == (beta ? data->accrual : - data->accrual)) && !(*dto & 2047))
				word = (1u << 11) | ((uint32_t) beta << 20);

			if(!words)
				words = (uint32_t*) checkedMalloc(XTRA_LOG_WORDS * sizeof(uint32_t));

			uint64_t difference = i - previous;
			previous = i;

			if(difference < XTRA_LOG_LONG)
				words[nWords++] = word | ((uint32_t) difference << 21);
			else
			{
				words[nWords++] = word | (XTRA_LOG_LONG << 21);
				words[nWords++] = (uint32_t) difference;
				words[nWords++] = (uint32_t) (difference >> 32);
			}

			if(nWords > XTRA_LOG_WORDS - 3)
			{
				writeChunk(data, words, nWords);
				nWords = 0;
			}
		}
	}

	writeChunk(data, words, nWords);
	free(words);

	return NULL;
}

void recordXtraData(ThreadData* data[2], int8_t accrual)
{
	for(int j=0; j<2; j++)
	{
		if(!data[j]->xtraLog) //this side is not saved
			continue;

		for(int i=0; i<nThreads; i++)
			(data[j]+i)->accrual = accrual;

		for(int i=1; i<nThreads; i++)
			if(!(data[j]+i)->xtraDone)
				pthread_create(threads+i, NULL, threadRecordXtraData, (void*) (data[j]+i));

		if(!data[j]->xtraDone)
			threadRecordXtraData(data[j]);

		for(int i=1; i<nThreads; i++)
			if(!(data[j]+i)->xtraDone)
				pthread_join(threads[i], NULL);

		for(int i=0; i<nThreads; i++)
			(data[j]+i)->xtraDone = !(data[j]+i)->unset;
	}
}

static uint32_t nextWord(XtraRun* run, const XtraLog* log)
{
	if(run->next == run->available)
	{
		const XtraChunk* chunk = run->chunks + run->chunk;
		run->available = (uint32_t) min((uint64_t) XTRA_READ_WORDS, (uint64_t) (chunk->nWords - run->wordsRead));
		readAt(log->fd, run->buffer, run->available * sizeof(uint32_t), chunk->offset + run->wordsRead * sizeof(uint32_t), log->path);
		run->next = 0;
		run->wordsRead += run->available;
		if(run->wordsRead == chunk->nWords)
		{
			run->chunk++;
			run->wordsRead = 0;
		}
	}
	return run->buffer[run->next++];
}

static void nextEntry(XtraRun* run, const XtraLog* log)
{
	if((run->next == run->available) && (run->chunk == run->nChunks))
	{
		run->done = 1;
		return;
	}

	run->word = nextWord(run, log);
	uint64_t difference = run->word >> 21;
	if(difference == XTRA_LOG_LONG)
	{
		difference = nextWord(run, log);
		difference |= (uint64_t) nextWord(run, log) << 32;
	}
	run->position += difference;
}

static void flushOutput(XtraOutput* output, const XtraMergeData* merge)
{
	writeAt(merge->fd, output->buffer, output->used, output->offset, merge->path);
	output->offset += output->used;
	output->used = 0;
}

static void addOutput(XtraOutput* output, const void* bytes, size_t size, const XtraMergeData* merge)
{
	if(output->used + size > XTRA_WRITE_BYTES)
		flushOutput(output, merge);
	memcpy(output->buffer + output->used, bytes, size);
	output->used += size;
}

//Adds an entry to a list, unless the last one already gives that value

static inline void addEntry(uint32_t* entries, uint8_t* count, uint32_t entry)
{
	uint32_t* last = entries + *count - 1;

	if((*last & 0xffffffu) == (entry & 0xffffffu))
		return;

	if((*last >> 24) == (entry >> 24)) //same accrual, only happens for the initial entry
		*last = entry;
	else
		entries[(*count)++] = entry;
}

static void* threadMerge(void* arg)
{
	XtraMergeData* merge = (XtraMergeData*) arg;
	ThreadData* data = merge->data;
	setAffinity(data);

	XtraRun runs[XTRA_FIRST_ACCRUAL + 1];
	int nRuns = 0;

	for(int i=0; i < data->nXtraChunks; i++)
	{
		const XtraChunk* chunk = data->xtraChunks + i;
		if(nRuns && (runs[nRuns-1].accrual == chunk->accrual))
		{
			runs[nRuns-1].nChunks++;
			continue;
		}
		XtraRun* run = runs + nRuns++;
		memset(run, 0, sizeof(XtraRun));
		run->chunks = chunk;
		run->nChunks = 1;
		run->accrual = chunk->accrual;
		run->position = data->firstIndex;
	}

	for(int i=0; i<nRuns; i++)
	{
		uint32_t words = runs[i].nChunks > 1 ? XTRA_READ_WORDS : (uint32_t) min((uint64_t) XTRA_READ_WORDS, (uint64_t) runs[i].chunks->nWords);
		runs[i].buffer = (uint32_t*) checkedMalloc(words * sizeof(uint32_t));
		nextEntry(runs+i, merge->log);
	}

	uint32_t (*lists)[2][XTRA_FIRST_ACCRUAL] = (uint32_t (*)[2][XTRA_FIRST_ACCRUAL]) checkedMalloc(XTRA_WINDOW * sizeof(*lists));
	uint8_t counts[XTRA_WINDOW][2];

	uint64_t blockOffset = merge->blocksOffset + (data->firstIndex + XTRA_BLOCK - 1) / XTRA_BLOCK * sizeof(uint64_t);
	XtraOutput output = {(uint8_t*) checkedMalloc(XTRA_WRITE_BYTES), 0,
			merge->writeEntries ? merge->entriesOffset + merge->firstEntry * sizeof(uint32_t) : merge->countsOffset + data->firstIndex};
	XtraOutput blocks = {merge->writeEntries ? (uint8_t*) checkedMalloc(XTRA_WRITE_BYTES) : NULL, 0, blockOffset};

	uint64_t end = data->firstIndex + data->nIndices;
	merge->nEntries = 0;

	for(uint64_t first = data->firstIndex; first < end; first += XTRA_WINDOW)
	{
		int n = (int) min((uint64_t) XTRA_WINDOW, end - first);

		for(int i=0; i<n; i++)
		{
			counts[i][0] = counts[i][1] = (data->pattern->dtoBeta[first + i] & XTRA_PRESENT) != 0;
			lists[i][0][0] = lists[i][1][0] = ((uint32_t) XTRA_FIRST_ACCRUAL << 24) | XTRA_TRACKS;
		}

		for(int r=0; r<nRuns; r++) //by decreasing accrual
			while(!runs[r].done && (runs[r].position < first + n))
			{
				uint64_t i = runs[r].position - first;
				uint32_t word = runs[r].word;
				int beta = (word >> 20) & 1;
				uint32_t entry = ((uint32_t) runs[r].accrual << 24) | (((word >> 12) & 255u) << 16) | (((word >> 11) & 1u) * XTRA_TRACKS) | (word & 2047u);
				addEntry(lists[i][beta], &(counts[i][beta]), entry);
				nextEntry(runs+r, merge->log);
			}

		for(int i=0; i<n; i++)
		{
			uint8_t count = counts[i][0] + counts[i][1];

			if(!merge->writeEntries)
				addOutput(&output, &count, 1, merge);
			else
			{
				if(!((first + i) % XTRA_BLOCK))
				{
					uint64_t rank = merge->firstEntry + merge->nEntries;
					addOutput(&blocks, &rank, sizeof(uint64_t), merge);
				}
				for(int beta=0; beta<2; beta++)
					addOutput(&output, lists[i][beta], counts[i][beta] * sizeof(uint32_t), merge);
			}

			merge->nEntries += count;
		}
	}

	flushOutput(&output, merge);
	free(output.buffer);
	if(merge->writeEntries)
	{
		flushOutput(&blocks, merge);
		free(blocks.buffer);
	}

	free(lists);
	for(int i=0; i<nRuns; i++)
		free(runs[i].buffer);

	return NULL;
}

static void runMerge(XtraMergeData* merges)
{
	uint8_t started[2048]; //same limit as cores and numaNodes

	for(int i=1; i<nThreads; i++)
	{
		started[i] = 0;
		if(!merges[i].data->nIndices)
			continue;
		started[i] = !pthread_create(threads+i, NULL, threadMerge, (void*) (merges+i));
		if(!started[i])
			threadMerge(merges+i);
	}

	threadMerge(merges);

	for(int i=1; i<nThreads; i++)
		if(started[i])
			pthread_join(threads[i], NULL);
}

//The number of entries of each position has to be known before writing them, so the log is merged twice. The file only gets its final name once complete

void saveXtraData(ThreadData* data, TBPattern* pattern)
{
	char filePath[1100], partialPath[1110];

	snprintf(filePath, sizeof(filePath), "%s/%s.xtraU", tempXtraPath, pattern->pattern);
	snprintf(partialPath, sizeof(partialPath), "%s.part", filePath);

	int fd = open(partialPath, O_RDWR | O_CREAT | O_TRUNC, 0666);
	if(fd < 0)
		fail(partialPath);

	XtraHeader header = {XTRA_MAGIC, XTRA_VERSION, pattern->nIndex, 0};
	uint64_t nBlocks = (pattern->nIndex + XTRA_BLOCK - 1) / XTRA_BLOCK;
	int nChunks = 0;

	for(int i=0; i<nThreads; i++)
		nChunks += (data+i)->nXtraChunks;

	if(nChunks) //values always change at some accrual if any position is path dependent
	{
		XtraMergeData* merges = (XtraMergeData*) checkedMalloc(nThreads * sizeof(XtraMergeData));
		memset(merges, 0, nThreads * sizeof(XtraMergeData));

		for(int i=0; i<nThreads; i++)
		{
			merges[i].data = data+i;
			merges[i].log = data->xtraLog;
			merges[i].path = partialPath;
			merges[i].fd = fd;
			merges[i].blocksOffset = sizeof(XtraHeader);
			merges[i].countsOffset = merges[i].blocksOffset + nBlocks * sizeof(uint64_t);
			merges[i].entriesOffset = merges[i].countsOffset + pattern->nIndex;
		}

		runMerge(merges);

		for(int i=0; i<nThreads; i++)
		{
			merges[i].firstEntry = header.nEntries;
			header.nEntries += merges[i].nEntries;
			merges[i].writeEntries = 1;
		}

		runMerge(merges);
		free(merges);
	}

	writeAt(fd, &header, sizeof(XtraHeader), 0, partialPath);

	if(close(fd) || rename(partialPath, filePath))
		fail(filePath);
}
