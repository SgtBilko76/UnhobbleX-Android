// Verified 2010-core packet layout. Storage belongs to the scheduler until join.
#pragma once
#include <stdint.h>
#include <string.h>
#include <malloc.h>
enum { PAR_CLONE_INLINE_NODES=128, PAR_CLONE_MAX_NODES=4096,
       PAR_CLONE_ARENA_NODES=1048576 }; // 16 MiB maximum extra node storage.
enum { PAR_CLONE_OK=0, PAR_CLONE_LIMIT=1, PAR_CLONE_LINKS=2,
       PAR_CLONE_MEMORY=3, PAR_CLONE_INDEX=4 };
#ifndef PAR_PACKET_ALLOC
#define PAR_PACKET_ALLOC(bytes) _aligned_malloc((bytes),16)
#endif
typedef struct ParPacketArena { unsigned char* data; unsigned capacity,used; } ParPacketArena;
static __inline int par_packet_arena_reserve(ParPacketArena* arena,unsigned wanted) {
    arena->used=0;
    if(wanted>PAR_CLONE_ARENA_NODES)wanted=PAR_CLONE_ARENA_NODES;
    if(wanted<=arena->capacity)return 1;
    unsigned capacity=arena->capacity?arena->capacity:4096;
    while(capacity<wanted)capacity*=2;
    unsigned char* data=(unsigned char*)PAR_PACKET_ALLOC((size_t)capacity*16);
    if(!data)return 0; // Keep the old arena usable if growth fails.
    _aligned_free(arena->data);arena->data=data;arena->capacity=capacity;return 1;
}
static __inline unsigned char* par_packet_arena_take(ParPacketArena* arena,unsigned count) {
    if(count>arena->capacity-arena->used)return NULL;
    unsigned char* data=arena->data+(size_t)arena->used*16;arena->used+=count;return data;
}
static __inline unsigned par_packet_count_shapes(const unsigned char* packet,unsigned* count) {
    const unsigned char* head=packet+0x38;const unsigned char* previous=head;*count=0;
    for(const unsigned char* node=*(unsigned char* const*)(head+4);node!=head;node=*(unsigned char* const*)(node+4)) {
        if(*count==PAR_CLONE_MAX_NODES){++*count;return PAR_CLONE_LIMIT;}
        if(!node || *(unsigned char* const*)node!=previous)return PAR_CLONE_LINKS;
        previous=node;++*count;
    }
    return *(unsigned char* const*)head==previous?PAR_CLONE_OK:PAR_CLONE_LINKS;
}
static __inline unsigned par_packet_clone(unsigned char* object,unsigned char* cell,
        const unsigned char* source,unsigned first,unsigned offset,unsigned length,
        unsigned char* nodes,unsigned node_count) {
    const unsigned char* src_cell=*(unsigned char* const*)(source+0x30);
    if(!src_cell || first!=*(const unsigned short*)(src_cell+8) ||
       offset>*(const unsigned short*)(src_cell+6) || !length ||
       length>*(const unsigned short*)(src_cell+6)-offset || first+offset+length>65535)
        return PAR_CLONE_INDEX;
    if(node_count>PAR_CLONE_MAX_NODES || (node_count && !nodes))return PAR_CLONE_MEMORY;
    memcpy(object,source,0x44);memcpy(cell,src_cell,10);
    *(unsigned short*)(cell+6)=(unsigned short)length;
    *(unsigned short*)(cell+8)=(unsigned short)(first+offset);*(void**)(object+0x30)=cell;
    const unsigned char* head=source+0x38;const unsigned char* original_previous=head;
    unsigned char* copy_head=object+0x38;unsigned char* previous=copy_head;unsigned i=0;
    for(const unsigned char* node=*(unsigned char* const*)(head+4);node!=head;node=*(unsigned char* const*)(node+4)) {
        if(i==node_count || !node || *(unsigned char* const*)node!=original_previous)return PAR_CLONE_LINKS;
        unsigned char* copy=nodes+(size_t)i++*16;
        memcpy(copy,node,16);*(void**)copy=previous;*(void**)(previous+4)=copy;
        previous=copy;original_previous=node;
    }
    if(i!=node_count || *(unsigned char* const*)head!=original_previous)return PAR_CLONE_LINKS;
    *(void**)(previous+4)=copy_head;*(void**)copy_head=previous;return PAR_CLONE_OK;
}
