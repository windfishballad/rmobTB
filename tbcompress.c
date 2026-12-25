/*
 * tbcompress.c
 *
 * Builds the compressed files of a TBFile from the uncompressed files of its patterns. Formats are described in tbcompress.h
 */

#define _GNU_SOURCE

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <lzma.h>

#include "types.h"
#include "board.h"
#include "tb.h"
#include "tbgen.h"
#include "tbcompress.h"
#include "tbpairs.h"
#include "tbresume.h"

#define MAX_SUM_OF_RANKS 20 //4 pawns
#define BLOCKS_PER_THREAD 16
#define RMOB_BLOCKS (COMPRESSED_RMOB_BLOCK / COMPRESSED_BLOCK)
#define XTRA_BLOCKS (COMPRESSED_BLOCK / COMPRESSED_XTRA_BLOCK)
#define OUTPUTS (COMPRESSED_XTRA + XTRA_BLOCKS)

typedef struct MappedFile
{
	const uint8_t* bytes;
	uint64_t size;
} MappedFile;

typedef struct PatternSource //uncompressed files of a pattern
{
	MappedFile rmob;
	MappedFile dto;
	MappedFile xtra;
	const uint8_t* xtraOffsets; //NULL if the pattern has no extra data
	const uint8_t* xtraCounts;
	const uint8_t* xtraEntries;
} PatternSource;

typedef struct BlockOutput //for COMPRESSED_BLOCK positions: a .dto block, up to XTRA_BLOCKS .xtra blocks, and a .rmob block once every RMOB_BLOCKS
{
	uint8_t* data[OUTPUTS]; //NULL if there is no such block, at the end of the file
	size_t size[OUTPUTS];
	size_t rawSize[OUTPUTS];
} BlockOutput;

typedef struct CompressJob //shared by all the threads
{
	TBFile* file;
	PatternSource sources[MAX_SUM_OF_RANKS + 1][2];
	uint64_t nPositions;
	uint64_t firstBlock; //of the current batch
	uint64_t nBlocks; //in the current batch
	uint64_t nextBlock;
	uint64_t nextRmobBlock; //counted from the start of the batch
	uint8_t* rmob; //scores of the current batch
	BlockOutput* outputs;
} CompressJob;

typedef struct CompressThreadData
{
	CompressJob* job;
	int core;
	int numaNode;
} CompressThreadData;

static void fail(const char* name, const char* message)
{
	fflush(stdout);
	fprintf(stderr, "%s: %s\n", name, message);
	exit(EXIT_FAILURE);
}

static void* checkedMalloc(size_t size)
{
	void* res = malloc(size ? size : 1);
	if(!res)
		fail("saveCompressed", "out of memory");
	return res;
}

static MappedFile mapFile(const char* folder, const char* pattern, const char* extension)
{
	char path[1100];
	snprintf(path, sizeof(path), "%s/%s.%s", folder, pattern, extension);

	MappedFile res;
	struct stat s;
	int fd = open(path, O_RDONLY);

	if((fd < 0) || fstat(fd, &s) || (s.st_size == 0))
		fail(path, "missing or empty uncompressed file");

	res.size = (uint64_t) s.st_size;
	void* bytes = mmap(NULL, res.size, PROT_READ, MAP_SHARED, fd, 0);
	close(fd);

	if(bytes == MAP_FAILED)
		fail(path, "can't map file");

	res.bytes = (const uint8_t*) bytes;
	return res;
}

static void unmapFile(MappedFile* file)
{
	munmap((void*) (uintptr_t) file->bytes, file->size);
}

static void openSource(PatternSource* source, const TBPattern* pattern)
{
	source->rmob = mapFile(tempRmobPath, pattern->pattern, "rmobU");
	source->dto = mapFile(tempDtoPath, pattern->pattern, "dtoU");
	source->xtra = mapFile(tempXtraPath, pattern->pattern, "xtraU");

	uint64_t n = pattern->nIndex;

	if((source->rmob.size != n * sizeof(int8_t)) || (source->dto.size != n * sizeof(uint16_t)))
		fail(pattern->pattern, "uncompressed file has the wrong size");

	XtraHeader header;

	if(source->xtra.size < sizeof(XtraHeader))
		fail(pattern->pattern, "extra data file is truncated");

	memcpy(&header, source->xtra.bytes, sizeof(XtraHeader));

	uint64_t offsetsSize = (n + XTRA_BLOCK - 1) / XTRA_BLOCK * sizeof(uint64_t);
	uint64_t expected = sizeof(XtraHeader) + (header.nEntries ? offsetsSize + n + header.nEntries * sizeof(uint32_t) : 0);

	if((header.magic != XTRA_MAGIC) || (header.version != XTRA_VERSION) || (header.nIndex != n) || (source->xtra.size != expected))
		fail(pattern->pattern, "extra data file is invalid");

	source->xtraOffsets = header.nEntries ? source->xtra.bytes + sizeof(XtraHeader) : NULL;
	source->xtraCounts = header.nEntries ? source->xtraOffsets + offsetsSize : NULL;
	source->xtraEntries = header.nEntries ? source->xtraCounts + n : NULL;
}

//Returns the number of entries of a position and points entries to its first entry (which may not be aligned)

static uint8_t findXtra(const PatternSource* source, uint64_t index, const uint8_t** entries)
{
	if(!source->xtraCounts || !source->xtraCounts[index])
		return 0;

	uint64_t rank;
	uint64_t first = index - index % XTRA_BLOCK;
	memcpy(&rank, source->xtraOffsets + index / XTRA_BLOCK * sizeof(uint64_t), sizeof(uint64_t));

	for(uint64_t i = first; i < index; i++)
		rank += source->xtraCounts[i];

	*entries = source->xtraEntries + rank * sizeof(uint32_t);
	return source->xtraCounts[index];
}

//Compresses a buffer and checks that it decompresses to the same content

static void compressBuffer(const char* name, const uint8_t* raw, size_t rawSize, uint8_t** data, size_t* size)
{
	lzma_options_lzma options;

	if(lzma_lzma_preset(&options, 6))
		fail(name, "LZMA preset not supported");

	options.dict_size = 1 << 20;

	lzma_filter filters[2] = {{.id = LZMA_FILTER_LZMA2, .options = &options}, {.id = LZMA_VLI_UNKNOWN, .options = NULL}};

	size_t bound = lzma_stream_buffer_bound(rawSize);
	uint8_t* out = (uint8_t*) checkedMalloc(bound);
	size_t outSize = 0;

	if(lzma_stream_buffer_encode(filters, LZMA_CHECK_CRC32, NULL, raw, rawSize, out, &outSize, bound) != LZMA_OK)
		fail(name, "compression failed");

	uint8_t* check = (uint8_t*) checkedMalloc(rawSize);
	uint64_t memoryLimit = UINT64_MAX;
	size_t inPos = 0, checkSize = 0;

	if((lzma_stream_buffer_decode(&memoryLimit, 0, NULL, out, &inPos, outSize, check, &checkSize, rawSize) != LZMA_OK)
			|| (checkSize != rawSize) || memcmp(check, raw, rawSize))
		fail(name, "compressed block does not decompress to its original content");

	free(check);

	uint8_t* shrunk = (uint8_t*) realloc(out, outSize);
	*data = shrunk ? shrunk : out;
	*size = outSize;
}

//Extra data of n positions, given the number of entries of each and the entries themselves. Returns the number of entries

static uint64_t compressXtra(const char* name, const uint8_t* counts, uint64_t n, const uint32_t* entries, BlockOutput* output, int slot)
{
	uint64_t nEntries = 0;

	for(uint64_t i = 0; i < n; i++)
		nEntries += counts[i];

	uint8_t* xtra = (uint8_t*) checkedMalloc(n + 4 * nEntries);
	memcpy(xtra, counts, n);

	for(uint64_t i = 0; i < nEntries; i++)
	{
		xtra[n + i] = (uint8_t) (entries[i] >> 24);
		xtra[n + nEntries + i] = (uint8_t) (entries[i] >> 16);
		xtra[n + 2 * nEntries + i] = (uint8_t) entries[i];
		xtra[n + 3 * nEntries + i] = (uint8_t) (entries[i] >> 8);
	}

	output->rawSize[slot] = n + 4 * nEntries;
	compressBuffer(name, xtra, output->rawSize[slot], &(output->data[slot]), &(output->size[slot]));
	free(xtra);

	return nEntries;
}

static void compressBlock(CompressJob* job, uint64_t block, int numaNode, BlockOutput* output)
{
	TBFile* file = job->file->copies[numaNode];
	uint64_t first = block * COMPRESSED_BLOCK;
	uint64_t n = min(COMPRESSED_BLOCK, job->nPositions - first);

	uint8_t* rmob = job->rmob + (block - job->firstBlock) * COMPRESSED_BLOCK;
	uint8_t* dto = (uint8_t*) checkedMalloc(2 * n);
	uint8_t* counts = (uint8_t*) checkedMalloc(n);
	uint64_t capacity = 4 * n + 256;
	uint32_t* entries = (uint32_t*) checkedMalloc(capacity * sizeof(uint32_t));
	uint64_t nEntries = 0;

	uint8_t lastRmob = encodeFromRmob(0);
	uint16_t lastDto = 0;

	for(uint64_t i = 0; i < n; i++)
	{
		Board b;
		counts[i] = 0;

		if(slowIndexToBoard(first + i, &b, file))
		{
			int flip = 0;
			TBPattern* pattern = TBPatterns[TBKey(&b, &flip)];

			if(flip || (pattern->fileKey != TBPatterns[file->patternKeys[0]]->fileKey))
				fail(file->pattern, "slow index leads to another file");

			uint64_t index = pattern->pawnful ? boardToIndexPawnful(&b, pattern->copies[numaNode], boardToIndex) : boardToIndexPawnless(&b, pattern->copies[numaNode], boardToIndex);
			PatternSource* source = &(job->sources[max_int(pattern->sumOfRanks, 0)][pattern->sideToPlay]);

			lastRmob = encodeFromRmob((int8_t) source->rmob.bytes[index]);

			if(!lastRmob) //encodes -128, which means illegal
				fail(pattern->pattern, "legal position is marked as illegal in the uncompressed file");

			memcpy(&lastDto, source->dto.bytes + index * sizeof(uint16_t), sizeof(uint16_t));
			lastDto &= 2047;

			const uint8_t* positionEntries = NULL;
			counts[i] = findXtra(source, index, &positionEntries);

			if(counts[i])
			{
				if(nEntries + counts[i] > capacity)
				{
					capacity *= 2;
					entries = (uint32_t*) realloc(entries, capacity * sizeof(uint32_t));
					if(!entries)
						fail(file->pattern, "out of memory");
				}
				memcpy(entries + nEntries, positionEntries, counts[i] * sizeof(uint32_t));
				nEntries += counts[i];
			}
		}

		//An illegal position repeats the last legal one

		rmob[i] = lastRmob;
		dto[i] = (uint8_t) (lastDto & 255);
		dto[n + i] = (uint8_t) (lastDto >> 8);
	}

	output->rawSize[COMPRESSED_DTO] = 2 * n;

	compressBuffer(file->pattern, dto, output->rawSize[COMPRESSED_DTO], &(output->data[COMPRESSED_DTO]), &(output->size[COMPRESSED_DTO]));

	uint64_t rank = 0;

	for(uint64_t i = 0; i < n; i += COMPRESSED_XTRA_BLOCK)
		rank += compressXtra(file->pattern, counts + i, min(COMPRESSED_XTRA_BLOCK, n - i), entries + rank, output, (int) (COMPRESSED_XTRA + i / COMPRESSED_XTRA_BLOCK));

	free(dto);
	free(counts);
	free(entries);
}

static void pinToCore(int core)
{
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(core, &cpuset);
	pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
}

static void* threadCompress(void* arg)
{
	CompressThreadData* data = (CompressThreadData*) arg;
	CompressJob* job = data->job;

	pinToCore(data->core);

	uint64_t i;

	while((i = __atomic_fetch_add(&(job->nextBlock), 1, __ATOMIC_RELAXED)) < job->nBlocks)
		compressBlock(job, job->firstBlock + i, data->numaNode, job->outputs + i);

	return NULL;
}

//Compresses the scores of the batch, once threadCompress has read all of them

static void* threadCompressRmob(void* arg)
{
	CompressThreadData* data = (CompressThreadData*) arg;
	CompressJob* job = data->job;
	PairsMemory* memory = NULL;

	pinToCore(data->core);

	uint64_t i;

	while((i = __atomic_fetch_add(&(job->nextRmobBlock), 1, __ATOMIC_RELAXED)) * RMOB_BLOCKS < job->nBlocks)
	{
		uint64_t first = i * COMPRESSED_RMOB_BLOCK;
		uint64_t n = min(COMPRESSED_RMOB_BLOCK, job->nPositions - job->firstBlock * COMPRESSED_BLOCK - first);
		BlockOutput* output = job->outputs + i * RMOB_BLOCKS;

		if(!memory && !(memory = newPairsMemory(COMPRESSED_RMOB_BLOCK)))
			fail(job->file->pattern, "out of memory");

		output->rawSize[COMPRESSED_RMOB] = n;
		output->data[COMPRESSED_RMOB] = compressPairs(memory, job->rmob + first, (uint32_t) n, &(output->size[COMPRESSED_RMOB]));

		if(!output->data[COMPRESSED_RMOB])
			fail(job->file->pattern, "compression of scores failed");
	}

	freePairsMemory(memory);
	return NULL;
}

//Runs a function on nUsed threads, including this one

static void runThreads(void* (*function)(void*), CompressThreadData* data, int nUsed)
{
	for(int i=1; i<nUsed; i++)
		if(pthread_create(threads+i, NULL, function, (void*) (data+i)))
			fail(data->job->file->pattern, "can't create thread");

	function(data);

	for(int i=1; i<nUsed; i++)
		pthread_join(threads[i], NULL);
}

static void checkedWrite(const void* buffer, size_t size, FILE* file, const char* path)
{
	if(fwrite(buffer, 1, size, file) != size)
		fail(path, "write error");
}

void saveCompressed(TBFile* file)
{
	const char* folders[COMPRESSED_TYPES] = {rmobPath, dtoPath, xtraPath};
	const char* extensions[COMPRESSED_TYPES] = {"rmob", "dto", "xtra"};

	CompressJob* job = (CompressJob*) checkedMalloc(sizeof(CompressJob));
	job->file = file;
	job->nPositions = file->size[0] + file->size[1];

	for(int i=0; i < file->nPatterns; i++)
	{
		TBPattern* pattern = TBPatterns[file->patternKeys[i]];
		openSource(&(job->sources[max_int(pattern->sumOfRanks, 0)][pattern->sideToPlay]), pattern);
	}

	uint64_t totalBlocks = (job->nPositions + COMPRESSED_BLOCK - 1) / COMPRESSED_BLOCK;

	//Prepare the files. The headers are complete, the list of blocks is only known at the end. Files get their final name once complete

	char paths[COMPRESSED_TYPES][1100];
	char partialPaths[COMPRESSED_TYPES][1110];
	FILE* files[COMPRESSED_TYPES];
	CompressedBlock* blocks[COMPRESSED_TYPES];
	uint64_t offsets[COMPRESSED_TYPES];
	uint64_t nBlocks[COMPRESSED_TYPES]; //of each file
	uint64_t written[COMPRESSED_TYPES];

	for(int t=0; t<COMPRESSED_TYPES; t++)
	{
		const uint32_t blockSizes[COMPRESSED_TYPES] = {COMPRESSED_RMOB_BLOCK, COMPRESSED_BLOCK, COMPRESSED_XTRA_BLOCK};
		uint32_t blockPositions = blockSizes[t];
		nBlocks[t] = (job->nPositions + blockPositions - 1) / blockPositions;
		written[t] = 0;

		snprintf(paths[t], sizeof(paths[t]), "%s/%s.%s", folders[t], file->pattern, extensions[t]);
		snprintf(partialPaths[t], sizeof(partialPaths[t]), "%s.part", paths[t]);

		files[t] = fopen(partialPaths[t], "wb");
		if(!files[t])
			fail(partialPaths[t], "can't create file");

		CompressedHeader header;
		memset(&header, 0, sizeof(CompressedHeader));
		header.magic = COMPRESSED_MAGIC;
		header.version = t == COMPRESSED_RMOB ? COMPRESSED_RMOB_VERSION : COMPRESSED_VERSION;
		header.type = (uint32_t) t;
		header.blockPositions = blockPositions;
		header.size[0] = file->size[0];
		header.size[1] = file->size[1];
		header.nBlocks = nBlocks[t];
		memcpy(header.materialKey, file->materialKey, sizeof(header.materialKey));

		blocks[t] = (CompressedBlock*) checkedMalloc(nBlocks[t] * sizeof(CompressedBlock));
		memset(blocks[t], 0, nBlocks[t] * sizeof(CompressedBlock));

		checkedWrite(&header, sizeof(CompressedHeader), files[t], partialPaths[t]);
		checkedWrite(blocks[t], nBlocks[t] * sizeof(CompressedBlock), files[t], partialPaths[t]);
		offsets[t] = sizeof(CompressedHeader) + nBlocks[t] * sizeof(CompressedBlock);
	}

	//Compress by batches, to bound the memory used while writing the blocks in order

	uint64_t batchSize = ((uint64_t) nThreads * BLOCKS_PER_THREAD + RMOB_BLOCKS - 1) / RMOB_BLOCKS * RMOB_BLOCKS;
	batchSize = min(totalBlocks, batchSize);
	job->outputs = (BlockOutput*) checkedMalloc(batchSize * sizeof(BlockOutput));
	job->rmob = (uint8_t*) checkedMalloc(batchSize * COMPRESSED_BLOCK);
	CompressThreadData* data = (CompressThreadData*) checkedMalloc(nThreads * sizeof(CompressThreadData));

	for(int i=0; i<nThreads; i++)
	{
		data[i].job = job;
		data[i].core = cores[i];
		data[i].numaNode = numaNodes[i];
	}

	for(uint64_t first = 0; first < totalBlocks; first += batchSize)
	{
		job->firstBlock = first;
		job->nBlocks = min(batchSize, totalBlocks - first);
		job->nextBlock = 0;
		job->nextRmobBlock = 0;
		memset(job->outputs, 0, job->nBlocks * sizeof(BlockOutput));

		runThreads(threadCompress, data, (int) min((uint64_t) nThreads, job->nBlocks));
		runThreads(threadCompressRmob, data, (int) min((uint64_t) nThreads, (job->nBlocks + RMOB_BLOCKS - 1) / RMOB_BLOCKS));

		for(uint64_t i=0; i < job->nBlocks; i++)
			for(int o=0; o<(int) OUTPUTS; o++)
			{
				BlockOutput* output = job->outputs + i;
				int t = o < COMPRESSED_XTRA ? o : COMPRESSED_XTRA;

				if(!output->data[o])
					continue;

				if(t == COMPRESSED_RMOB)
				{
					static const uint8_t zeros[COMPRESSED_RMOB_ALIGNMENT];
					size_t padding = (size_t) (-offsets[t] % COMPRESSED_RMOB_ALIGNMENT);
					checkedWrite(zeros, padding, files[t], partialPaths[t]);
					offsets[t] += padding;
				}

				CompressedBlock* info = blocks[t] + written[t]++;
				info->offset = offsets[t];
				info->compressedSize = (uint32_t) output->size[o];
				info->rawSize = (uint32_t) output->rawSize[o];
				checkedWrite(output->data[o], output->size[o], files[t], partialPaths[t]);
				offsets[t] += output->size[o];
				free(output->data[o]);
			}
	}

	for(int t=0; t<COMPRESSED_TYPES; t++)
	{
		if(written[t] != nBlocks[t])
			fail(partialPaths[t], "wrong number of blocks");
		if(fseeko(files[t], sizeof(CompressedHeader), SEEK_SET))
			fail(partialPaths[t], "seek error");
		checkedWrite(blocks[t], nBlocks[t] * sizeof(CompressedBlock), files[t], partialPaths[t]);

		int fd = fflush(files[t]) ? -1 : dup(fileno(files[t]));
		if((fd < 0) || fclose(files[t]))
			fail(paths[t], "can't complete file");
		publishFile(fd, partialPaths[t], paths[t]);
		free(blocks[t]);
	}

	for(int i=0; i < file->nPatterns; i++)
	{
		TBPattern* pattern = TBPatterns[file->patternKeys[i]];
		PatternSource* source = &(job->sources[max_int(pattern->sumOfRanks, 0)][pattern->sideToPlay]);
		unmapFile(&(source->rmob));
		unmapFile(&(source->dto));
		unmapFile(&(source->xtra));
	}

	free(data);
	free(job->rmob);
	free(job->outputs);
	free(job);
}
