/*
 * tbresume.h
 *
 * Continues a generation which was interrupted, even by a power failure: "resume n" instead of "generate n".
 *
 * Files are first written with a .part extension. They get their final name once their content is on the disk, so a file with its final name is
 * complete. What is skipped or restored:
 *   - a table whose .rmob, .dto and .xtra files are complete is not solved again
 *   - in the table which was being solved, neither are the patterns (ranks of the pawns) whose uncompressed files are complete
 *   - missing uncompressed files (.rmobU and .dtoU) are made again from the compressed ones, when a table needs them
 *
 * Files older than the last "generate" are ignored, as that command starts everything again. Its date is the one of the file GENERATION_START, in the
 * folder of the .rmob files. Without this file, all the tables found are accepted.
 */

#ifndef TBRESUME_H_
#define TBRESUME_H_

#include <stdint.h>

#include "tb.h"

#define GENERATION_START "generation.start"

void startGeneration(int resume);

int isFinished(TBFile* file); //the compressed files are complete

int isSolved(TBPattern* pattern); //all the uncompressed files are complete

//Makes the missing uncompressed files needed to solve the table. Exits if this is not possible

void restoreDependencies(TBFile* file);

//Gives its final name to a complete file, once it is on the disk, and closes it. Exits if anything is wrong

void publishFile(int fd, const char* partialPath, const char* path);

//Writes and publishes a file

void writeFile(const char* path, const void* buffer, uint64_t size);

#endif /* TBRESUME_H_ */
