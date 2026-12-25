/*
 * tbpairs.h
 *
 * Compression of scores for .rmob files, made for fast probing: a single score is decoded directly from the compressed data.
 *
 * Scores are replaced by symbols of 12 bits at most. A symbol stands for a score, or for a pair of other symbols, so for up to 256 scores.
 * Pairs are chosen by frequency (Re-Pair). All the symbols have the same number of bits, and an index gives the symbol holding one score out of
 * 2^spanLog, so that only a few lengths of symbols have to be added to find any score.
 *
 *   PairsHeader
 *   uint32_t symbols[nSymbols]   bits 0-11 left symbol, bits 12-23 right symbol, bits 24-31 number of scores - 1
 *                                with a single score, bits 0-11 are the score itself, encodeFromRmob(rmob)
 *   uint32_t index[]             for the scores 0, 2^spanLog, 2 * 2^spanLog...: bits 8-31 rank of the symbol holding it, bits 0-7 its place there
 *   uint8_t text[]               ranks of symbols, symbolBits each, lowest bits first, then 8 bytes of padding
 *
 * and zeros up to a multiple of 4 bytes.
 */

#ifndef TBPAIRS_H_
#define TBPAIRS_H_

#include <stddef.h>
#include <stdint.h>

#define PAIRS_MAX_SYMBOLS 4096u
#define PAIRS_MAX_LENGTH 256u
#define PAIRS_PADDING 8u

typedef struct PairsHeader
{
	uint32_t nSymbols;
	uint32_t nText; //symbols in the text
	uint32_t symbolBits;
	uint32_t spanLog;
} PairsHeader;

//Working memory of a thread, allocated by newPairsMemory for at most maxScores scores

typedef struct PairsMemory PairsMemory;

PairsMemory* newPairsMemory(uint32_t maxScores); //NULL if out of memory
void freePairsMemory(PairsMemory* memory);

//Compresses n > 0 scores and checks the result. Returns a buffer to free, or NULL if out of memory or if the check fails

uint8_t* compressPairs(PairsMemory* memory, const uint8_t* scores, uint32_t n, size_t* size);

//Writes all the n scores. Returns 0 if the data is damaged

int decompressPairs(const uint8_t* data, size_t size, uint8_t* scores, uint32_t n);

#endif /* TBPAIRS_H_ */
