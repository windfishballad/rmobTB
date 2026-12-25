/*
 * tbresume.c
 *
 * See tbresume.h
 */

#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <lzma.h>

#include "types.h"
#include "board.h"
#include "tb.h"
#include "tbgen.h"
#include "tbcompress.h"
#include "tbpairs.h"
#include "tbresume.h"

#define INDICES_PER_STEP 65536u
#define MAX_WRITE (1u << 30)

static struct timespec generationStart; //0 if everything is accepted

static void fail(const char* name, const char* message)
{
	fflush(stdout);
	fprintf(stderr, "%s: %s\n", name, message);
	exit(EXIT_FAILURE);
}

static void* checkedMalloc(uint64_t size)
{
	void* res = malloc(size ? size : 1);
	if(!res)
		fail("resume", "out of memory");
	return res;
}

/* ---------------------------------------------------- Writing ---------------------------------------------------- */

void publishFile(int fd, const char* partialPath, const char* path)
{
	if(fsync(fd) || close(fd) || rename(partialPath, path))
		fail(path, strerror(errno));

	//The new name is only safe once the folder is on the disk too

	char folder[1100];
	snprintf(folder, sizeof(folder), "%s", path);
	char* end = strrchr(folder, '/');
	if(end)
		*end = '\0';

	int folderFd = open(end ? folder : ".", O_RDONLY | O_DIRECTORY);
	if((folderFd < 0) || fsync(folderFd) || close(folderFd))
		fail(folder, strerror(errno));
}

void writeFile(const char* path, const void* buffer, uint64_t size)
{
	char partialPath[1110];
	snprintf(partialPath, sizeof(partialPath), "%s.part", path);

	int fd = open(partialPath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	if(fd < 0)
		fail(partialPath, strerror(errno));

	for(uint64_t done = 0; done < size; )
	{
		ssize_t n = write(fd, (const char*) buffer + done, min(size - done, (uint64_t) MAX_WRITE));
		if((n < 0) && (errno == EINTR))
			continue;
		if(n <= 0)
			fail(partialPath, n ? strerror(errno) : "write error");
		done += (uint64_t) n;
	}

	publishFile(fd, partialPath, path);
}

/* ------------------------------------------------- What is complete ------------------------------------------------- */

void startGeneration(int resume)
{
	char path[1100];
	struct stat s;
	snprintf(path, sizeof(path), "%s/%s", rmobPath, GENERATION_START);

	if(!resume)
	{
		const char* text = "Tables older than this file are ignored by the resume command of rmobTB\n";
		writeFile(path, text, strlen(text));
	}

	memset(&generationStart, 0, sizeof(generationStart));

	if(!stat(path, &s))
		generationStart = s.st_mtim;
	else if(!resume || (errno != ENOENT))
		fail(path, strerror(errno));
}

//Returns 0 if the file is missing or older than the start of the generation

static int isCurrent(const char* path, uint64_t* size)
{
	struct stat s;

	if(stat(path, &s))
	{
		if(errno != ENOENT)
			fail(path, strerror(errno));
		return 0;
	}

	*size = (uint64_t) s.st_size;
	return (s.st_mtim.tv_sec > generationStart.tv_sec)
			|| ((s.st_mtim.tv_sec == generationStart.tv_sec) && (s.st_mtim.tv_nsec >= generationStart.tv_nsec));
}

static void compressedPath(char path[1100], const TBFile* file, int type)
{
	const char* folders[COMPRESSED_TYPES] = {rmobPath, dtoPath, xtraPath};
	const char* extensions[COMPRESSED_TYPES] = {"rmob", "dto", "xtra"};
	snprintf(path, 1100, "%s/%s.%s", folders[type], file->pattern, extensions[type]);
}

static void uncompressedPath(char path[1100], const TBPattern* pattern, int type)
{
	const char* folders[COMPRESSED_TYPES] = {tempRmobPath, tempDtoPath, tempXtraPath};
	const char* extensions[COMPRESSED_TYPES] = {"rmobU", "dtoU", "xtraU"};
	snprintf(path, 1100, "%s/%s.%s", folders[type], pattern->pattern, extensions[type]);
}

typedef struct CompressedFile
{
	const uint8_t* bytes;
	uint64_t size;
	CompressedHeader header;
	const CompressedBlock* blocks;
} CompressedFile;

static void closeCompressed(CompressedFile* c)
{
	munmap((void*) (uintptr_t) c->bytes, c->size);
}

//Returns 0 if the file is missing, or is not a complete file for this table. The content of the blocks is not checked

static int openCompressed(CompressedFile* c, const TBFile* file, int type)
{
	const uint32_t blockSizes[COMPRESSED_TYPES] = {COMPRESSED_RMOB_BLOCK, COMPRESSED_BLOCK, COMPRESSED_XTRA_BLOCK};
	char path[1100];
	compressedPath(path, file, type);

	if(!isCurrent(path, &c->size) || (c->size < sizeof(CompressedHeader)))
		return 0;

	int fd = open(path, O_RDONLY);
	void* bytes = fd < 0 ? MAP_FAILED : mmap(NULL, c->size, PROT_READ, MAP_SHARED, fd, 0);
	if(bytes == MAP_FAILED)
		fail(path, strerror(errno));
	close(fd);

	c->bytes = (const uint8_t*) bytes;
	memcpy(&c->header, bytes, sizeof(CompressedHeader));
	c->blocks = (const CompressedBlock*) (const void*) (c->bytes + sizeof(CompressedHeader));

	uint64_t nPositions = file->size[0] + file->size[1];
	uint64_t nBlocks = (nPositions + blockSizes[type] - 1) / blockSizes[type];
	uint64_t end = sizeof(CompressedHeader) + nBlocks * sizeof(CompressedBlock);

	int ok = (c->header.magic == COMPRESSED_MAGIC) && (c->header.version == (type == COMPRESSED_RMOB ? COMPRESSED_RMOB_VERSION : COMPRESSED_VERSION))
			&& (c->header.type == (uint32_t) type) && (c->header.blockPositions == blockSizes[type]) && (c->header.nBlocks == nBlocks)
			&& (c->header.size[0] == file->size[0]) && (c->header.size[1] == file->size[1])
			&& !memcmp(c->header.materialKey, file->materialKey, sizeof(c->header.materialKey)) && (end <= c->size);

	for(uint64_t i = 0; ok && (i < nBlocks); i++)
	{
		const CompressedBlock* block = c->blocks + i;
		ok = (block->offset >= end) && (block->offset - end < COMPRESSED_RMOB_ALIGNMENT) && (block->offset + block->compressedSize <= c->size);
		end = block->offset + block->compressedSize;
	}

	if(ok && (end == c->size))
		return 1;

	closeCompressed(c);
	return 0;
}

int isFinished(TBFile* file)
{
	for(int type=0; type < COMPRESSED_TYPES; type++)
	{
		CompressedFile c;
		if(!openCompressed(&c, file, type))
			return 0;
		closeCompressed(&c);
	}
	return 1;
}

//Scores and distances of a pattern

static int hasScores(const TBPattern* pattern)
{
	char path[1100];
	uint64_t size;

	uncompressedPath(path, pattern, COMPRESSED_RMOB);
	if(!isCurrent(path, &size) || (size != pattern->nIndex * sizeof(int8_t)))
		return 0;
	uncompressedPath(path, pattern, COMPRESSED_DTO);
	return isCurrent(path, &size) && (size == pattern->nIndex * sizeof(uint16_t));
}

int isSolved(TBPattern* pattern)
{
	char path[1100];
	uint64_t size;

	uncompressedPath(path, pattern, COMPRESSED_XTRA);
	return isCurrent(path, &size) && hasScores(pattern);
}

/* ---------------------------------------------------- Restoring ---------------------------------------------------- */

typedef struct RestoreJob //shared by all the threads
{
	TBFile* file;
	CompressedFile compressed[2]; //COMPRESSED_RMOB and COMPRESSED_DTO
	uint8_t* scores; //of the whole table, by slow index
	uint16_t* distances;
	TBPattern* pattern;
	int8_t* rmob; //of the pattern, by fast index
	uint16_t* dto;
	uint64_t next[2]; //next block of each compressed file, or next indices of the pattern
} RestoreJob;

typedef struct RestoreThreadData
{
	RestoreJob* job;
	int core;
	int numaNode;
} RestoreThreadData;

static void pinToCore(int core)
{
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(core, &cpuset);
	pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
}

static void failDamaged(const TBFile* file, int type)
{
	char path[1100];
	compressedPath(path, file, type);
	fail(path, "this file is damaged. Delete it and resume to solve this table again");
}

static void* threadDecompress(void* arg)
{
	RestoreThreadData* data = (RestoreThreadData*) arg;
	RestoreJob* job = data->job;
	uint64_t nPositions = job->file->size[0] + job->file->size[1], i;

	pinToCore(data->core);

	const CompressedFile* c = job->compressed + COMPRESSED_RMOB;
	while((i = __atomic_fetch_add(job->next, 1, __ATOMIC_RELAXED)) < c->header.nBlocks)
	{
		uint64_t first = i * COMPRESSED_RMOB_BLOCK, n = min((uint64_t) COMPRESSED_RMOB_BLOCK, nPositions - first);
		if(!decompressPairs(c->bytes + c->blocks[i].offset, c->blocks[i].compressedSize, job->scores + first, (uint32_t) n))
			failDamaged(job->file, COMPRESSED_RMOB);
	}

	uint8_t* bytes = (uint8_t*) checkedMalloc(2 * COMPRESSED_BLOCK);

	c = job->compressed + COMPRESSED_DTO;
	while((i = __atomic_fetch_add(job->next + 1, 1, __ATOMIC_RELAXED)) < c->header.nBlocks)
	{
		uint64_t first = i * COMPRESSED_BLOCK, n = min((uint64_t) COMPRESSED_BLOCK, nPositions - first), memoryLimit = UINT64_MAX;
		size_t in = 0, out = 0;

		if((lzma_stream_buffer_decode(&memoryLimit, 0, NULL, c->bytes + c->blocks[i].offset, &in, c->blocks[i].compressedSize, bytes, &out, 2 * n) != LZMA_OK)
				|| (out != 2 * n))
			failDamaged(job->file, COMPRESSED_DTO);

		for(uint64_t j = 0; j < n; j++)
			job->distances[first + j] = (uint16_t) (bytes[j] | (bytes[n + j] << 8));
	}

	free(bytes);
	return NULL;
}

//As in threadInitializePattern, indices which are not a legal position have a score of -128

static void* threadRestorePattern(void* arg)
{
	RestoreThreadData* data = (RestoreThreadData*) arg;
	RestoreJob* job = data->job;
	TBPattern* pattern = job->pattern->copies[data->numaNode];
	TBFile* file = job->file->copies[data->numaNode];
	uint64_t first;

	pinToCore(data->core);

	while((first = __atomic_fetch_add(job->next, INDICES_PER_STEP, __ATOMIC_RELAXED)) < pattern->nIndex)
		for(uint64_t i = first; i < min(first + INDICES_PER_STEP, pattern->nIndex); i++)
		{
			Board b;
			job->rmob[i] = -128;
			job->dto[i] = 0;

			if(indexToBoard(i, &b, pattern, 0))
			{
				uint64_t slow = pattern->pawnful ? boardToSlowIndexPawnful(&b, file, boardToSlowIndex) : boardToSlowIndexPawnless(&b, file, boardToSlowIndex);
				job->rmob[i] = rMobFromEncode(job->scores[slow]);
				job->dto[i] = job->distances[slow];
			}
		}

	return NULL;
}

static void runThreads(void* (*function)(void*), RestoreThreadData* data)
{
	data->job->next[0] = data->job->next[1] = 0;

	for(int i=1; i<nThreads; i++)
		if(pthread_create(threads+i, NULL, function, (void*) (data+i)))
			fail(data->job->file->pattern, "can't create thread");

	function(data);

	for(int i=1; i<nThreads; i++)
		pthread_join(threads[i], NULL);
}

//Restores patterns of a single table

static void restorePatterns(TBFile* file, TBPattern** patterns, int nPatterns)
{
	RestoreJob job;
	memset(&job, 0, sizeof(RestoreJob));
	job.file = file;

	printf("Restoring %d uncompressed pattern(s) of %s\n", nPatterns, file->pattern);
	fflush(stdout);

	for(int type = COMPRESSED_RMOB; type <= COMPRESSED_DTO; type++)
		if(!openCompressed(job.compressed + type, file, type))
		{
			char path[1100];
			compressedPath(path, file, type);
			fail(path, "missing or incomplete, but needed to restore an uncompressed file");
		}

	uint64_t nPositions = file->size[0] + file->size[1];
	job.scores = (uint8_t*) checkedMalloc(nPositions);
	job.distances = (uint16_t*) checkedMalloc(nPositions * sizeof(uint16_t));

	RestoreThreadData* data = (RestoreThreadData*) checkedMalloc((uint64_t) nThreads * sizeof(RestoreThreadData));
	for(int i=0; i<nThreads; i++)
	{
		data[i].job = &job;
		data[i].core = cores[i];
		data[i].numaNode = numaNodes[i];
	}

	runThreads(threadDecompress, data);

	for(int i=0; i<nPatterns; i++)
	{
		char path[1100];
		job.pattern = patterns[i];
		job.rmob = (int8_t*) checkedMalloc(patterns[i]->nIndex * sizeof(int8_t));
		job.dto = (uint16_t*) checkedMalloc(patterns[i]->nIndex * sizeof(uint16_t));

		runThreads(threadRestorePattern, data);

		uncompressedPath(path, patterns[i], COMPRESSED_RMOB);
		writeFile(path, job.rmob, patterns[i]->nIndex * sizeof(int8_t));
		uncompressedPath(path, patterns[i], COMPRESSED_DTO);
		writeFile(path, job.dto, patterns[i]->nIndex * sizeof(uint16_t));

		free(job.rmob);
		free(job.dto);
	}

	for(int type = COMPRESSED_RMOB; type <= COMPRESSED_DTO; type++)
		closeCompressed(job.compressed + type);
	free(job.scores);
	free(job.distances);
	free(data);
}

void restoreDependencies(TBFile* file)
{
	TBPattern** missing = (TBPattern**) checkedMalloc((uint64_t) file->nPatterns * 100 * sizeof(TBPattern*));
	int nMissing = 0;

	for(int i=0; i < file->nPatterns; i++)
	{
		int keys[100];
		int nKeys = isSolved(TBPatterns[file->patternKeys[i]]) ? 0 : dependencies(TBPatterns[file->patternKeys[i]], keys);

		for(int k=0; k < nKeys; k++)
		{
			TBPattern* pattern = TBPatterns[keys[k]];
			int known = pattern->fileKey == TBPatterns[file->patternKeys[0]]->fileKey; //solved just before

			for(int m=0; (m < nMissing) && !known; m++)
				known = missing[m] == pattern;

			if(!known && !hasScores(pattern))
				missing[nMissing++] = pattern;
		}
	}

	//One table at a time

	while(nMissing)
	{
		TBPattern* selected[256];
		int nSelected = 0, left = 0, fileKey = missing[0]->fileKey;

		for(int m=0; m < nMissing; m++)
			if((missing[m]->fileKey == fileKey) && (nSelected < 256))
				selected[nSelected++] = missing[m];
			else
				missing[left++] = missing[m];

		nMissing = left;
		restorePatterns(TBFiles[fileKey], selected, nSelected);
	}

	free(missing);
}
