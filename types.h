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

#define pext(b, m) _pext_u64(b, m)
#define pdep(b, m)  _pdep_u64(b, m);
#define ctz(b) __builtin_ctzll(b);
#define clz(b) __builtin_clzll(b);
#define popcnt(b) __builtin_popcountll(b)


enum {
    SQUARE_NB = 64,  PIECE_NB  = 6, MAX_MOVES=1024, MAX_RMOB=512
};


inline int pop_lsb(uint64_t* b)
{
	int res = ctz(*b);
	*b &= *b - 1;
	return res;
}

inline int nBits(uint64_t size) //number of bits needed to encode a number up to size
{
	return 64 - clz(size);
}

inline int min(int a, int b)
{
	return (a < b) ? a : b;
}

inline int max(int a, int b)
{
	return (a > b) ? a : b;
}

inline int compare(const void* a, const void* b)
{
	return (*(const int*) a) - (*(const int*) b);
}


int sumsTo(int k, int n, int N, int offset, char* res);


#endif /* TYPES_H_ */
