/*
 * tbpairs.c
 *
 * The format is described in tbpairs.h
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "tbpairs.h"

#ifndef PAIRS_SYMBOLS_PER_SPAN
#define PAIRS_SYMBOLS_PER_SPAN 16u //on average, at least. Less is faster and makes larger files
#endif

#define MIN_FREQUENCY 8u //a pair takes 4 bytes
#define MAX_CONFLICTS 16

typedef struct Pair
{
	uint32_t frequency;
	uint32_t key; //left * PAIRS_MAX_SYMBOLS + right
} Pair;

struct PairsMemory
{
	uint32_t* table; //by key, all 0 between uses
	uint16_t* text;
	Pair* pairs;
};

PairsMemory* newPairsMemory(uint32_t maxScores)
{
	PairsMemory* memory = (PairsMemory*) calloc(1, sizeof(PairsMemory));
	if(!memory)
		return NULL;

	memory->table = (uint32_t*) calloc((size_t) PAIRS_MAX_SYMBOLS * PAIRS_MAX_SYMBOLS, sizeof(uint32_t));
	memory->text = (uint16_t*) malloc(maxScores * sizeof(uint16_t));
	memory->pairs = (Pair*) malloc(maxScores * sizeof(Pair));

	if(!memory->table || !memory->text || !memory->pairs)
	{
		freePairsMemory(memory);
		return NULL;
	}
	return memory;
}

void freePairsMemory(PairsMemory* memory)
{
	if(!memory)
		return;
	free(memory->table);
	free(memory->text);
	free(memory->pairs);
	free(memory);
}

static int comparePairs(const void* x, const void* y) //most frequent first
{
	const Pair* a = (const Pair*) x;
	const Pair* b = (const Pair*) y;

	if(a->frequency != b->frequency)
		return a->frequency < b->frequency ? 1 : -1;
	return (a->key > b->key) - (a->key < b->key);
}

static uint32_t pairKey(const uint16_t* text)
{
	return text[0] * PAIRS_MAX_SYMBOLS + text[1];
}

static uint32_t symbolLength(uint32_t symbol)
{
	return (symbol >> 24) + 1;
}

//Lists the pairs of the text which can become a symbol, if they are at least half as frequent as the best one. Returns their number

static uint32_t listPairs(PairsMemory* memory, uint32_t nText, const uint32_t* symbols)
{
	uint32_t* table = memory->table;
	const uint16_t* text = memory->text;

	for(uint32_t i = 0; i + 1 < nText; i++)
	{
		table[pairKey(text + i)]++;
		if((i + 2 < nText) && (text[i] == text[i + 1]) && (text[i] == text[i + 2]))
			i++; //in a run of the same symbol, pairs must not overlap
	}

	uint32_t n = 0, best = 0;

	for(uint32_t i = 0; i + 1 < nText; i++)
	{
		uint32_t key = pairKey(text + i), frequency = table[key];
		table[key] = 0;

		if((frequency >= MIN_FREQUENCY) && (symbolLength(symbols[text[i]]) + symbolLength(symbols[text[i + 1]]) <= PAIRS_MAX_LENGTH))
		{
			memory->pairs[n++] = (Pair) {frequency, key};
			if(frequency > best)
				best = frequency;
		}
	}

	uint32_t kept = 0;
	for(uint32_t i = 0; i < n; i++)
		if(memory->pairs[i].frequency > best / 2)
			memory->pairs[kept++] = memory->pairs[i];

	qsort(memory->pairs, kept, sizeof(Pair), comparePairs);
	return kept;
}

//Replaces scores by symbols in memory->text. Returns the number of symbols defined, and the length of the text in nText

static uint32_t makeSymbols(PairsMemory* memory, const uint8_t* scores, uint32_t n, uint32_t* symbols, uint32_t* nText)
{
	uint16_t* text = memory->text;
	int symbolOf[256];
	uint32_t nSymbols = 0, length = n;

	memset(symbolOf, -1, sizeof(symbolOf));

	for(uint32_t i = 0; i < n; i++)
	{
		if(symbolOf[scores[i]] < 0)
		{
			symbolOf[scores[i]] = (int) nSymbols;
			symbols[nSymbols++] = scores[i];
		}
		text[i] = (uint16_t) symbolOf[scores[i]];
	}

	//At each step, replace several pairs which don't compete for the same symbols: none is on the left of a pair and on the right of another

	while(nSymbols < PAIRS_MAX_SYMBOLS)
	{
		uint8_t isLeft[PAIRS_MAX_SYMBOLS] = {0}, isRight[PAIRS_MAX_SYMBOLS] = {0};
		uint32_t first = nSymbols, nPairs = listPairs(memory, length, symbols);
		int conflicts = 0;

		if(!nPairs)
			break;

		for(uint32_t i = 0; (i < nPairs) && (nSymbols < PAIRS_MAX_SYMBOLS) && (conflicts < MAX_CONFLICTS); i++)
		{
			uint32_t key = memory->pairs[i].key;
			uint32_t left = key / PAIRS_MAX_SYMBOLS, right = key % PAIRS_MAX_SYMBOLS;

			if(isRight[left] || isLeft[right] || ((left == right) && isLeft[left]))
			{
				conflicts++;
				continue;
			}
			isLeft[left] = 1;
			isRight[right] = 1;
			memory->table[key] = nSymbols; //never 0, which is a score
			symbols[nSymbols++] = left | (right << 12) | ((symbolLength(symbols[left]) + symbolLength(symbols[right]) - 1) << 24);
		}

		uint32_t out = 0;
		for(uint32_t i = 0; i < length; )
		{
			uint32_t symbol = (i + 1 < length) && isLeft[text[i]] ? memory->table[pairKey(text + i)] : 0;
			text[out++] = symbol ? (uint16_t) symbol : text[i];
			i += symbol ? 2 : 1;
		}
		length = out;

		for(uint32_t s = first; s < nSymbols; s++)
			memory->table[(symbols[s] & 4095) * PAIRS_MAX_SYMBOLS + ((symbols[s] >> 12) & 4095)] = 0;
	}

	*nText = length;
	return nSymbols;
}

static uint32_t readSymbol(const uint8_t* text, uint64_t rank, uint32_t bits)
{
	uint64_t word;
	memcpy(&word, text + rank * bits / 8, sizeof(uint64_t));
	return (uint32_t) (word >> (rank * bits % 8)) & ((1u << bits) - 1);
}

//Writes the scores of a symbol

static uint32_t expand(const uint32_t* symbols, uint32_t symbol, uint8_t* scores)
{
	uint32_t s = symbols[symbol];

	if(symbolLength(s) == 1)
	{
		*scores = (uint8_t) s;
		return 1;
	}

	uint32_t left = expand(symbols, s & 4095, scores);
	return left + expand(symbols, (s >> 12) & 4095, scores + left);
}

//Reads the compressed data as a probe does, only from its content, and compares with the original scores

static int isRight(const uint8_t* data, const uint8_t* scores, uint32_t n)
{
	PairsHeader header;
	memcpy(&header, data, sizeof(PairsHeader));

	const uint32_t* symbols = (const uint32_t*) (const void*) (data + sizeof(PairsHeader));
	const uint32_t* index = symbols + header.nSymbols;
	const uint8_t* text = (const uint8_t*) (index + ((n - 1) >> header.spanLog) + 1);
	uint32_t position = 0, span = 1u << header.spanLog;

	for(uint32_t i = 0; i < header.nText; i++)
	{
		uint8_t expanded[PAIRS_MAX_LENGTH];
		uint32_t symbol = readSymbol(text, i, header.symbolBits);

		if(symbol >= header.nSymbols)
			return 0;

		uint32_t length = expand(symbols, symbol, expanded);

		if((length != symbolLength(symbols[symbol])) || (length > n - position) || memcmp(expanded, scores + position, length))
			return 0;
		for(uint32_t p = (position + span - 1) & ~(span - 1); p < position + length; p += span)
			if(index[p >> header.spanLog] != ((i << 8) | (p - position)))
				return 0;
		position += length;
	}
	return position == n;
}

uint8_t* compressPairs(PairsMemory* memory, const uint8_t* scores, uint32_t n, size_t* size)
{
	uint32_t symbols[PAIRS_MAX_SYMBOLS];
	PairsHeader header = {.symbolBits = 1};

	header.nSymbols = makeSymbols(memory, scores, n, symbols, &header.nText);

	while((1u << header.symbolBits) < header.nSymbols)
		header.symbolBits++;
	while((header.spanLog < 16) && (((uint64_t) header.nText << header.spanLog) < (uint64_t) n * PAIRS_SYMBOLS_PER_SPAN))
		header.spanLog++;

	size_t indexSize = (size_t) (((n - 1) >> header.spanLog) + 1) * sizeof(uint32_t);
	size_t start = sizeof(PairsHeader) + header.nSymbols * sizeof(uint32_t) + indexSize;

	*size = (start + ((uint64_t) header.nText * header.symbolBits + 7) / 8 + PAIRS_PADDING + 3) & ~(size_t) 3;

	uint8_t* data = (uint8_t*) calloc(1, *size);
	if(!data)
		return NULL;

	memcpy(data, &header, sizeof(PairsHeader));
	memcpy(data + sizeof(PairsHeader), symbols, header.nSymbols * sizeof(uint32_t));

	uint32_t* index = (uint32_t*) (void*) (data + start - indexSize);
	uint8_t* text = data + start;
	uint32_t position = 0, span = 1u << header.spanLog;

	for(uint32_t i = 0; i < header.nText; i++)
	{
		uint64_t word, bit = (uint64_t) i * header.symbolBits;
		uint32_t length = symbolLength(symbols[memory->text[i]]);

		memcpy(&word, text + bit / 8, sizeof(uint64_t));
		word |= (uint64_t) memory->text[i] << (bit % 8);
		memcpy(text + bit / 8, &word, sizeof(uint64_t));

		for(uint32_t p = (position + span - 1) & ~(span - 1); p < position + length; p += span)
			index[p >> header.spanLog] = (i << 8) | (p - position);
		position += length;
	}

	if(!isRight(data, scores, n))
	{
		free(data);
		return NULL;
	}
	return data;
}

int decompressPairs(const uint8_t* data, size_t size, uint8_t* scores, uint32_t n)
{
	PairsHeader header;
	if(!n || (size < sizeof(PairsHeader)))
		return 0;
	memcpy(&header, data, sizeof(PairsHeader));

	if((header.nSymbols > PAIRS_MAX_SYMBOLS) || !header.symbolBits || (header.symbolBits > 12) || (header.spanLog > 16))
		return 0;

	const uint32_t* symbols = (const uint32_t*) (const void*) (data + sizeof(PairsHeader));
	size_t start = sizeof(PairsHeader) + (header.nSymbols + (size_t) ((n - 1) >> header.spanLog) + 1) * sizeof(uint32_t);

	if(start + ((uint64_t) header.nText * header.symbolBits + 7) / 8 + PAIRS_PADDING > size)
		return 0;

	//A pair is always made of symbols defined before it

	for(uint32_t s = 0; s < header.nSymbols; s++)
	{
		uint32_t left = symbols[s] & 4095, right = (symbols[s] >> 12) & 4095;
		if((symbolLength(symbols[s]) > 1) && ((left >= s) || (right >= s) || (symbolLength(symbols[left]) + symbolLength(symbols[right]) != symbolLength(symbols[s]))))
			return 0;
	}

	uint32_t position = 0;

	for(uint32_t i = 0; i < header.nText; i++)
	{
		uint32_t symbol = readSymbol(data + start, i, header.symbolBits);
		if((symbol >= header.nSymbols) || (symbolLength(symbols[symbol]) > n - position))
			return 0;
		position += expand(symbols, symbol, scores + position);
	}
	return position == n;
}
