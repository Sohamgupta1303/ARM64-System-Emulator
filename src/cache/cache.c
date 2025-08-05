/**************************************************************************
  * C S 429 system emulator
 * 
 * cache.c - A cache simulator that can replay traces from Valgrind
 *     and output statistics such as number of hits, misses, and
 *     evictions, both dirty and clean.  The replacement policy is LRU. 
 *     The cache is a writeback cache. 
 * 
 * Copyright (c) 2021, 2023, 2024, 2025. 
 * Authors: M. Hinton, Z. Leeper.
 * All rights reserved.
 * May not be used, modified, or copied without permission.
 **************************************************************************/ 
#include <getopt.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <assert.h>
#include <limits.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>  // For va_list and related functions
#include "cache.h"

#define ADDRESS_LENGTH 64

/* Counters used to record cache statistics in printSummary().
   test-cache uses these numbers to verify correctness of the cache. */

//Increment when a miss occurs
int miss_count = 0;

//Increment when a hit occurs
int hit_count = 0;

//Increment when a dirty eviction occurs
int dirty_eviction_count = 0;

//Increment when a clean eviction occurs
int clean_eviction_count = 0;

/* STUDENT TO-DO: add more globals, structs, macros if necessary */
uword_t next_lru;

FILE *debug_log = NULL;
FILE *mem_debug_log = NULL;  // New file for memory debug logging

// Function to write to memory debug log
void mem_debug(const char *format, ...) {
    if (!mem_debug_log) {
        mem_debug_log = fopen("mem_debug.log", "w");
        if (!mem_debug_log) {
            fprintf(stderr, "Error opening memory debug log file\n");
            return;
        }
    }
    
    va_list args;
    va_start(args, format);
    vfprintf(mem_debug_log, format, args);
    va_end(args);
    fflush(mem_debug_log);
}

static size_t _log(size_t x) {
  size_t result = 0;
  while(x>>=1)  {
    result++;
  }
  return result;
}

/*
 * Initialize the cache according to specified arguments
 * Called by cache-runner so do not modify the function signature
 *
 * The code provided here shows you how to initialize a cache structure
 * defined above. It's not complete and feel free to modify/add code.
 */
cache_t *create_cache(int A_in, int B_in, int C_in, int d_in) {
    // Open log file
    debug_log = fopen("cache_debug.log", "w");
    if (!debug_log) {
        fprintf(stderr, "Error opening debug log file\n");
        debug_log = stderr; // Fallback to stderr
    }
    
    /* see cache-runner for the meaning of each argument */
    cache_t *cache = malloc(sizeof(cache_t));
    cache->A = A_in;
    cache->B = B_in;
    cache->C = C_in;
    cache->d = d_in;
    unsigned int S = cache->C / (cache->A * cache->B);

    cache->sets = (cache_set_t*) calloc(S, sizeof(cache_set_t));
    for (unsigned int i = 0; i < S; i++){
        cache->sets[i].lines = (cache_line_t*) calloc(cache->A, sizeof(cache_line_t));
        for (unsigned int j = 0; j < cache->A; j++){
            cache->sets[i].lines[j].valid = 0;
            cache->sets[i].lines[j].tag   = 0;
            cache->sets[i].lines[j].lru   = 0;
            cache->sets[i].lines[j].dirty = 0;
            cache->sets[i].lines[j].data  = calloc(cache->B, sizeof(byte_t));
        }
    }

    /* TODO: add more code for initialization */
    next_lru = 0;
    return cache;
}

cache_t *create_checkpoint(cache_t *cache) {
    unsigned int S = (unsigned int) cache->C / (cache->A * cache->B);
    cache_t *copy_cache = malloc(sizeof(cache_t));
    memcpy(copy_cache, cache, sizeof(cache_t));
    copy_cache->sets = (cache_set_t*) calloc(S, sizeof(cache_set_t));
    for (unsigned int i = 0; i < S; i++) {
        copy_cache->sets[i].lines = (cache_line_t*) calloc(cache->A, sizeof(cache_line_t));
        for (unsigned int j = 0; j < cache->A; j++) {
            memcpy(&copy_cache->sets[i].lines[j], &cache->sets[i].lines[j], sizeof(cache_line_t));
            copy_cache->sets[i].lines[j].data = calloc(cache->B, sizeof(byte_t));
            memcpy(copy_cache->sets[i].lines[j].data, cache->sets[i].lines[j].data, sizeof(byte_t));
        }
    }
    
    return copy_cache;
}

void display_set(cache_t *cache, unsigned int set_index) {
    unsigned int S = (unsigned int) cache->C / (cache->A * cache->B);
    if (set_index < S) {
        cache_set_t *set = &cache->sets[set_index];
        for (unsigned int i = 0; i < cache->A; i++) {
            printf ("Valid: %d Tag: %llx Lru: %lld Dirty: %d\n", set->lines[i].valid, 
                set->lines[i].tag, set->lines[i].lru, set->lines[i].dirty);
        }
    } else {
        printf ("Invalid Set %d. 0 <= Set < %d\n", set_index, S);
    }
}

/*
 * Free allocated memory. Feel free to modify it
 */
void free_cache(cache_t *cache) {
    unsigned int S = (unsigned int) cache->C / (cache->A * cache->B);
    for (unsigned int i = 0; i < S; i++){
        for (unsigned int j = 0; j < cache->A; j++) {
            free(cache->sets[i].lines[j].data);
        }
        free(cache->sets[i].lines);
    }
    free(cache->sets);
    free(cache);
    
    if (debug_log && debug_log != stderr) {
        fclose(debug_log);
    }
    
    // Close memory debug log if it exists
    if (mem_debug_log) {
        fclose(mem_debug_log);
    }
}

/* STUDENT TO-DO:
 * Get the line for address contained in the cache
 * On hit, return the cache line holding the address
 * On miss, returns NULL
 */
cache_line_t *get_line(cache_t *cache, uword_t addr) {
    // Calculate set index and tag from the address
    unsigned int S = cache->C / (cache->A * cache->B);
    unsigned int block_bits = _log(cache->B);
    unsigned int set_bits = _log(S);
    
    unsigned int set_index = (addr >> block_bits) & ((1 << set_bits) - 1);
    uword_t tag = addr >> (block_bits + set_bits);
    
    cache_set_t *set = &cache->sets[set_index];
    for (unsigned int i = 0; i < cache->A; i++) {
        if (set->lines[i].valid && set->lines[i].tag == tag) {
            return &set->lines[i];
        }
    }
    
    return NULL;
}

/* STUDENT TO-DO:
 * Select the line to fill with the new cache line
 * Return the cache line selected to filled in by addr
 */
cache_line_t *select_line(cache_t *cache, uword_t addr) {
    // Calculate set index from the address
    unsigned int S = cache->C / (cache->A * cache->B); // Number of sets
    unsigned int block_bits = _log(cache->B); // Number of bits for block offset
    unsigned int set_bits = _log(S); // Number of bits for set index
    
    // Extract set index from address
    unsigned int set_index = (addr >> block_bits) & ((1 << set_bits) - 1);
    
    // Get the set
    cache_set_t *set = &cache->sets[set_index];
    
    // First, check for an invalid line (not yet used)
    for (unsigned int i = 0; i < cache->A; i++) {
        if (!set->lines[i].valid) {
            return &set->lines[i];
        }
    }
    
    // If no invalid line, find the least recently used line
    cache_line_t *lru_line = &set->lines[0];
    
    for (unsigned int i = 1; i < cache->A; i++) {
        if (set->lines[i].lru < lru_line->lru) {
            lru_line = &set->lines[i];
        }
    }
    
    return lru_line;
}

/*  STUDENT TO-DO:
 *  Check if the address is hit in the cache, updating hit and miss data.
 *  Return true if pos hits in the cache.
 */
bool check_hit(cache_t *cache, uword_t addr, operation_t operation) {
    cache_line_t *line = get_line(cache, addr);
    
    if (line) {
        hit_count++;
        
        line->lru = next_lru++;
        
        if (operation == WRITE) {
            line->dirty = 1;
        }
        
        return true;
    }
    
    miss_count++;
    
    return false;
}

/*  STUDENT TO-DO:
 *  Handles Misses, evicting from the cache if necessary.
 *  Fill out the evicted_line_t struct with info regarding the evicted line.
 */
evicted_line_t *handle_miss(cache_t *cache, uword_t addr, operation_t operation, byte_t *incoming_data) {
    evicted_line_t *evicted_line = malloc(sizeof(evicted_line_t));
    evicted_line->data = (byte_t *) calloc(cache->B, sizeof(byte_t));    
    unsigned int S = cache->C / (cache->A * cache->B); 
    unsigned int block_bits = _log(cache->B);
    unsigned int set_bits = _log(S);
    unsigned int set_index = (addr >> block_bits) & ((1 << set_bits) - 1);
    uword_t tag = addr >> (block_bits + set_bits);    
    uword_t block_addr = addr & ~((uword_t)(cache->B - 1));
    
    cache_line_t *victim_line = select_line(cache, addr);
    
    if (victim_line->valid && victim_line->dirty) {
        unsigned int victim_set_index = set_index; 
        uword_t victim_tag = victim_line->tag;
        uword_t victim_addr = (victim_tag << (block_bits + set_bits)) | 
                             (victim_set_index << block_bits);
        
        evicted_line->valid = true;
        evicted_line->dirty = true;
        evicted_line->addr = victim_addr;
        memcpy(evicted_line->data, victim_line->data, cache->B);
        
        dirty_eviction_count++;
    } else if (victim_line->valid) {
        unsigned int victim_set_index = set_index;
        uword_t victim_tag = victim_line->tag;
        uword_t victim_addr = (victim_tag << (block_bits + set_bits)) | 
                             (victim_set_index << block_bits);
        
        evicted_line->valid = true;
        evicted_line->dirty = false;
        evicted_line->addr = victim_addr;
        memcpy(evicted_line->data, victim_line->data, cache->B);
        
        clean_eviction_count++;
    } else {
        evicted_line->valid = false;
        evicted_line->dirty = false;
        evicted_line->addr = 0;
    }    
    
    victim_line->valid = true;
    victim_line->tag = tag;
    victim_line->lru = next_lru++;    
    if (operation == WRITE) {
        victim_line->dirty = true;
    } else {
        victim_line->dirty = false;
    }
    
    if (incoming_data) {
        memcpy(victim_line->data, incoming_data, cache->B);
    } else {
        memset(victim_line->data, 0, cache->B);
    }
    
    return evicted_line;
}

/* STUDENT TO-DO:
 * Get 8 bytes from the cache and write it to dest.
 * Preconditon: addr is contained within the cache.
 */
void get_word_cache(cache_t *cache, uword_t addr, word_t *dest) {
    cache_line_t *line = get_line(cache, addr);
    
    if (!line) {
        return;
    }
    
    unsigned int block_bits = _log(cache->B);
    unsigned int offset = addr & ((1 << block_bits) - 1);
    
    if (offset + sizeof(word_t) > cache->B) {
        return;
    }
    
    memcpy(dest, line->data + offset, sizeof(word_t));
}

/* STUDENT TO-DO:
 * Set 8 bytes in the cache to val at pos.
 * Preconditon: addr is contained within the cache.
 */
void set_word_cache(cache_t *cache, uword_t addr, word_t val) {
    cache_line_t *line = get_line(cache, addr);
    
    if (!line) {
        return;
    }
    
    unsigned int block_bits = _log(cache->B);
    unsigned int offset = addr & ((1 << block_bits) - 1);
    
    if (offset + sizeof(word_t) > cache->B) {
        return;
    }
    
    line->dirty = true;
    
    memcpy(line->data + offset, &val, sizeof(word_t));
}

/*
 * Access data at memory address addr
 * If it is already in cache, increase hit_count
 * If it is not in cache, bring it in cache, increase miss count
 * Also increase eviction_count if a line is evicted
 *
 * Called by cache-runner; no need to modify it if you implement
 * check_hit() and handle_miss()
 */
void access_data(cache_t *cache, uword_t addr, operation_t operation) {
    bool hit = check_hit(cache, addr, operation);
    
    if(!hit) {
        evicted_line_t *evicted = handle_miss(cache, addr, operation, NULL);
        
        free(evicted->data);
        free(evicted);
    }
}
