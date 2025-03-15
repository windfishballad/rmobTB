/*
 * types.h
 *
 *  Created on: Nov 9, 2024
 *      Author: david
 */

#ifndef TYPES_H_
#define TYPES_H_


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <immintrin.h>
#include <pthread.h>
#include <sys/mman.h>

#define pext(b, m) _pext_u64(b, m)
#define pdep(b, m)  _pdep_u64(b, m)
#define ctz(b) __builtin_ctzll(b)
#define clz(b) __builtin_clzll(b)
#define popcnt(b) __builtin_popcountll(b)

extern int nThreads;
extern int nCores;
extern int cores[2048];
extern int numaNodes[2048];
extern int activeNumaNodes[32];
extern int representativeCore[32];

extern int thisNode;
extern int thisCore;

extern pthread_t* threads;

enum {
    SQUARE_NB = 64,  PIECE_NB  = 6, MAX_MOVES=1024, MAX_RMOB=512
};


inline int pop_lsb(uint64_t* b)
{
	int res = ctz(*b);
	*b &= *b - 1;
	return res;
}

inline uint8_t nBits(uint64_t size) //number of bits needed to encode a number up to size
{
	return (uint8_t) 64 - clz(size);
}

inline uint64_t min(uint64_t a, uint64_t b)
{
	return (a < b) ? a : b;
}

inline uint64_t max(uint64_t a, uint64_t b)
{
	return (a > b) ? a : b;
}

inline int max_int(int a, int b)
{
	return (a > b) ? a : b;
}

inline int min_int(int a, int b)
{
	return (a > b) ? b : a;
}

int compare(const void* a, const void* b);

int find_index(int x, int* sortedArray, int n);

int sumsTo(int k, int n, int N, int offset, uint8_t* res);

inline uint64_t rand64(uint64_t s) {

        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return s * 2685821657736338717LL;
}

inline uint64_t mul_hi64(uint64_t a, uint64_t b) {

	return ((unsigned __int128) a) * ((unsigned __int128) b) >> 64;
}

inline void* large_page_alloc(uint64_t size)
{
	uint64_t usedSize;

	if(size % (1<<21))
	{
		usedSize = ((size>>21)+1)<<21;
	}
	else
	{
		usedSize = size;
	}

	void* res =  aligned_alloc(1<<21, usedSize);
	madvise(res, usedSize, MADV_HUGEPAGE);

	return res;
}

int GetCPUCount();

#endif /* TYPES_H_ */
