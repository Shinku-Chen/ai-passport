// Bounded Flash parser and shared zlib workspace. Inflate design is adapted from
// Shinku-Chen/ai-passport PARQUET 0ad8ba41 main/parquet/parquet_inflate.c.
#include "relief_pack.h"
#include "relief_crc32.h"
#include "miniz.h"
#include <limits.h>
#include <stdio.h>
static bool pack_dbg(int line){fprintf(stderr,"pack fail line %d\n",line);return false;}
#include <string.h>

enum { S_NODE, S_FRAME, S_BLOCK, S_VISUAL, S_LAYER, S_VAR, S_COND, S_EFFECT,
       S_EDGE, S_CHAPTER, S_ENDING, S_GALLERY, S_STRING, S_TITLE };
_Static_assert(sizeof(relief_script_header_t) == 256, "script header layout");
_Static_assert(sizeof(relief_node_record_t) == 48, "node layout");
static uint32_t rd(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static bool range(uint32_t first,uint32_t count,uint32_t total) { return first<=total && count<=total-first; }
static bool table(relief_pack_t *p,unsigned s,uint32_t off,uint32_t count,uint32_t stride) {
    if (off > p->size || (uint64_t)count*stride > p->size-off) return false;
    p->offsets[s]=off; p->counts[s]=count; p->sizes[s]=count*stride; return true;
}
static const uint8_t *row(const relief_pack_t *p,unsigned s,uint32_t i,uint32_t stride) {
    return p && i<p->counts[s] ? p->data+p->offsets[s]+(size_t)i*stride : NULL;
}
const char *relief_pack_string(const relief_pack_t *p,uint32_t off) {
    if (!p || off>=p->sizes[S_STRING]) return NULL;
    const char *s=(const char*)p->data+p->offsets[S_STRING]+off;
    return memchr(s,0,p->sizes[S_STRING]-off) ? s : NULL;
}
const char *relief_pack_title(const relief_pack_t *p) { return p?relief_pack_string(p,p->offsets[S_TITLE]):NULL; }
const char *relief_pack_key(const relief_pack_t *p,uint16_t key) {
    const uint8_t *r=row(p,S_VAR,key,8); return r?relief_pack_string(p,rd(r)):NULL;
}
bool relief_pack_key_persistent(const relief_pack_t *p,uint16_t key) {
    const uint8_t *r=row(p,S_VAR,key,8); return r && (rd(r+4)&RELIEF_VAR_PERSISTENT)!=0;
}
int relief_pack_find_key(const relief_pack_t *p,const char *name) {
    if(!p || !name) return -1;
    for(uint32_t i=0;i<p->key_count;i++) { const char *s=relief_pack_key(p,(uint16_t)i); if(s && !strcmp(s,name)) return (int)i; }
    return -1;
}
bool relief_pack_node(const relief_pack_t *p,uint16_t i,relief_node_t *o) {
    const uint8_t *r=row(p,S_NODE,i,48); if(!r || !o) return false;
    memset(o,0,sizeof(*o)); o->first_frame=rd(r);o->frame_count=rd(r+4);
    o->first_effect=rd(r+8);o->effect_count=rd(r+12);
    o->first_next=rd(r+16);o->next_count=rd(r+20);
    o->first_choice=rd(r+24);o->choice_count=rd(r+28);
    o->title=rd(r+32);o->chapter=rd(r+36);o->name=rd(r+40);return true;
}
int relief_pack_find_node(const relief_pack_t *p,const char *name) {
    if(!p || !name) return -1;
    relief_node_t n;
    for(uint32_t i=0;i<p->node_count;i++) if(relief_pack_node(p,(uint16_t)i,&n)) {
        const char *s=relief_pack_string(p,n.name);if(s && !strcmp(s,name))return (int)i;
    } return -1;
}
bool relief_pack_frame(const relief_pack_t *p,uint32_t i,relief_frame_t *o) {
    const uint8_t*r=row(p,S_FRAME,i,24);if(!r||!o)return false;
    o->kind=(uint8_t)rd(r);o->visual=rd(r+4);o->text_block=rd(r+8);
    o->text_offset=rd(r+12);o->text_length=(uint16_t)rd(r+16);o->speaker=rd(r+20);return true;
}
bool relief_pack_condition(const relief_pack_t*p,uint32_t i,relief_condition_t*o) {
    const uint8_t*r=row(p,S_COND,i,12);if(!r||!o)return false;
    o->op=(uint8_t)rd(r);o->key=(uint16_t)rd(r+4);o->value=(int32_t)rd(r+8);return true;
}
bool relief_pack_effect(const relief_pack_t*p,uint32_t i,relief_effect_t*o) {
    const uint8_t*r=row(p,S_EFFECT,i,12);if(!r||!o)return false;
    o->add=rd(r)==RELIEF_EFFECT_ADD;o->key=(uint16_t)rd(r+4);o->value=(int32_t)rd(r+8);return true;
}
bool relief_pack_edge(const relief_pack_t*p,bool choice,uint32_t i,relief_edge_t*o) {
    (void)choice;const uint8_t*r=row(p,S_EDGE,i,24);if(!r||!o)return false;
    const uint32_t to=rd(r);o->to=to==RELIEF_NONE?RELIEF_NODE_NONE:(uint16_t)to;
    o->first_condition=rd(r+4);o->condition_count=rd(r+8);o->first_effect=rd(r+12);
    o->effect_count=rd(r+16);o->label=rd(r+20);return true;
}
bool relief_pack_chapter(const relief_pack_t*p,uint32_t i,relief_chapter_t*o) {
    const uint8_t*r=row(p,S_CHAPTER,i,12);if(!r||!o)return false;
    o->title=rd(r);o->preview=rd(r+4);o->node=(uint16_t)rd(r+8);return true;
}
bool relief_pack_ending(const relief_pack_t*p,uint32_t i,relief_ending_t*o) {
    const uint8_t*r=row(p,S_ENDING,i,12);if(!r||!o)return false;
    o->name=rd(r);o->key=(uint16_t)rd(r+4);o->description=rd(r+8);return true;
}
bool relief_pack_visual(const relief_pack_t*p,uint32_t i,relief_visual_record_t*o) {
    const uint8_t*r=row(p,S_VISUAL,i,8);if(!r||!o)return false;
    o->first_layer=rd(r);o->layer_count=rd(r+4);return true;
}
bool relief_pack_layer(const relief_pack_t*p,uint32_t i,relief_layer_record_t*o) {
    if(!p||!o||i>=p->counts[S_LAYER])return false;
    const uint8_t*r;
    if(p->version>=4){
        uint32_t map=rd(p->data+p->offsets[S_LAYER]+(size_t)i*4);
        if(map>=p->unique_layer_count)return false;
        r=p->data+p->unique_layers_offset+(size_t)map*24;
    }else{
        r=row(p,S_LAYER,i,24);
    }
    if(!r)return false;
    o->image=rd(r);o->x=(int32_t)rd(r+4);o->y=(int32_t)rd(r+8);
    o->width=rd(r+12);o->height=rd(r+16);o->opacity=rd(r+20);return true;
}
bool relief_pack_gallery(const relief_pack_t*p,uint32_t i,relief_gallery_record_t*o) {
    const uint8_t*r=row(p,S_GALLERY,i,12);if(!r||!o)return false;
    o->name_str=rd(r);o->image=rd(r+4);o->group=rd(r+8);return true;
}
uint32_t relief_pack_gallery_count(const relief_pack_t*p){return p?p->counts[S_GALLERY]:0;}
bool relief_pack_visual_contains(const relief_pack_t*p,uint32_t visual,uint32_t image){
    relief_visual_record_t v;if(!relief_pack_visual(p,visual,&v))return false;
    for(uint32_t i=0;i<v.layer_count;i++){relief_layer_record_t l;if(!relief_pack_layer(p,v.first_layer+i,&l))return false;if(l.image==image&&l.opacity)return true;}return false;
}
static tinfl_decompressor s_inflate;
static bool s_inflate_busy;
size_t relief_inflate(void*dst,size_t cap,const uint8_t*src,size_t size) {
    if(!dst||!src||s_inflate_busy)return SIZE_MAX;
    s_inflate_busy=true;tinfl_init(&s_inflate);size_t in=size,out=cap;
    tinfl_status st=tinfl_decompress(&s_inflate,src,&in,dst,dst,&out,
        TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    s_inflate_busy=false;return st==TINFL_STATUS_DONE && in==size?out:SIZE_MAX;
}
const char *relief_pack_text(relief_pack_t*p,const relief_frame_t*f) {
    if(!p||!f||f->kind!=RELIEF_FRAME_TEXT)return NULL;
    const uint8_t*r=row(p,S_BLOCK,f->text_block,16);if(!r)return NULL;
    uint32_t off=rd(r),comp=rd(r+4),raw=rd(r+8);
    if(!range(off,comp,p->size)||raw>RELIEF_TEXT_BLOCK_MAX||!range(f->text_offset,f->text_length,raw))return NULL;
    if(p->cached_block!=f->text_block){
        p->cached_block=RELIEF_NONE;
        if(relief_inflate(p->text_cache,raw,p->data+off,comp)!=raw || relief_crc32_bytes(p->text_cache,raw)!=rd(r+12))return NULL;
        p->cached_block=f->text_block;
    }
    // Packer stores a NUL following every frame text; never scan outside raw.
    uint32_t end=f->text_offset+f->text_length;
    if(end>=raw || p->text_cache[end])return NULL;
    return (const char*)p->text_cache+f->text_offset;
}

bool relief_pack_open(relief_pack_t*p,const uint8_t*d,size_t size) {
    if(!p||!d||size<256||size>UINT32_MAX)return pack_dbg(__LINE__);
    const uint32_t version=rd(d+8);
    if(memcmp(d,RELIEF_SCRIPT_MAGIC,8)||(version!=3&&version!=4)||rd(d+12)!=size)return pack_dbg(__LINE__);
    const uint32_t crc=relief_crc32_zero(d,size,16,4);
    if(crc!=rd(d+16))return pack_dbg(__LINE__);
    memset(p,0,sizeof(*p));p->data=d;p->size=(uint32_t)size;p->identity=crc;p->cached_block=RELIEF_NONE;
    p->version=version;
    const uint32_t stride[]={48,24,16,8,(version>=4?4:24),8,12,12,24,12,12,12};
    for(unsigned s=0;s<12;s++)if(!table(p,s,rd(d+40+s*8),rd(d+36+s*8),stride[s]))return pack_dbg(__LINE__);
    if(!table(p,S_STRING,rd(d+132),rd(d+136),1))return pack_dbg(__LINE__);
    p->offsets[S_TITLE]=rd(d+24);p->node_count=p->counts[S_NODE];p->frame_count=p->counts[S_FRAME];
    p->condition_count=p->counts[S_COND];p->effect_count=p->counts[S_EFFECT];p->choice_count=p->next_count=p->counts[S_EDGE];
    p->key_count=p->counts[S_VAR];p->chapter_count=p->counts[S_CHAPTER];p->ending_count=p->counts[S_ENDING];
    p->gallery_count=p->counts[S_GALLERY];p->visual_count=p->counts[S_VISUAL];
    if(!p->node_count||p->node_count>=RELIEF_NODE_NONE||p->key_count>RELIEF_KEY_MAX||rd(d+32)>=p->node_count)return pack_dbg(__LINE__);
    p->start=(uint16_t)rd(d+32);
    const char*ep=relief_pack_string(p,rd(d+20));if(!ep||!relief_pack_title(p)||!relief_pack_string(p,rd(d+28)))return pack_dbg(__LINE__);
    (void)ep;
    p->episode=rd(d+148);p->gallery_groups=rd(d+152);
    if(p->episode!=1)return pack_dbg(__LINE__);
    // engine.js filters choices in source order; adultMode/trueClear are derived.
    p->filter_choices=true;
    p->gallery_r18_groups=rd(d+168);p->source_node_count=rd(d+172);
    p->unique_layer_count=rd(d+176);p->unique_layers_offset=rd(d+180);
    if(version>=4&&(p->unique_layer_count>p->counts[S_LAYER]||
       !range(p->unique_layers_offset,p->unique_layer_count*24,p->size)))return pack_dbg(__LINE__);
    if(version>=4){
        const uint8_t*map=d+p->offsets[S_LAYER];
        for(uint32_t i=0;i<p->counts[S_LAYER];i++)if(rd(map+(size_t)i*4)>=p->unique_layer_count)return pack_dbg(__LINE__);
    }
    p->true_clear_key=(uint16_t)rd(d+140);
    p->adult_key=(uint16_t)rd(d+144);
    p->hinako_key=(uint16_t)rd(d+156);
    p->ruka_key=(uint16_t)rd(d+160);
    p->momo_key=(uint16_t)rd(d+164);
    const uint16_t derived[] = { p->true_clear_key, p->adult_key, p->hinako_key,
                                 p->ruka_key, p->momo_key };
    if (p->gallery_r18_groups > p->gallery_groups || p->source_node_count < p->node_count || p->source_node_count > 65535u) { fprintf(stderr,"dbg r18=%u groups=%u src=%u nodes=%u\n",(unsigned)p->gallery_r18_groups,(unsigned)p->gallery_groups,(unsigned)p->source_node_count,(unsigned)p->node_count); return pack_dbg(__LINE__); }
    for (unsigned i = 0; i < sizeof(derived)/sizeof(derived[0]); ++i)
        if (derived[i] != RELIEF_NODE_NONE && derived[i] >= p->key_count) return pack_dbg(__LINE__);
    relief_node_t n;relief_edge_t e;relief_frame_t f;
    for(uint32_t i=0;i<p->node_count;i++){
        if(!relief_pack_node(p,(uint16_t)i,&n)||!range(n.first_frame,n.frame_count,p->frame_count)||!range(n.first_effect,n.effect_count,p->effect_count)||
           !range(n.first_choice,n.choice_count,p->choice_count)||n.choice_count>RELIEF_CHOICE_MAX||!range(n.first_next,n.next_count,p->next_count)||
           !relief_pack_string(p,n.name)||!relief_pack_string(p,n.title)||(n.chapter!=RELIEF_NONE&&n.chapter>=p->chapter_count))return pack_dbg(__LINE__);
    }
    for(uint32_t i=0;i<p->counts[S_EDGE];i++){
        if(!relief_pack_edge(p,true,i,&e)||(e.to!=RELIEF_NODE_NONE&&e.to>=p->node_count&&e.to!=RELIEF_SCOPE_END)||!range(e.first_condition,e.condition_count,p->condition_count)||
           !range(e.first_effect,e.effect_count,p->effect_count)||!relief_pack_string(p,e.label))return pack_dbg(__LINE__);
    }
    for(uint32_t i=0;i<p->condition_count;i++){
        const uint8_t*r=row(p,S_COND,i,12);uint32_t op=rd(r),var=rd(r+4);int32_t val=(int32_t)rd(r+8);
        if(op>RELIEF_COND_NOT || (op>=RELIEF_COND_EQ&&op<=RELIEF_COND_GE&&var>=p->key_count)||
           (op==RELIEF_COND_AND&&(val<0||val>64))||(op==RELIEF_COND_NOT&&var!=0))return pack_dbg(__LINE__);
    }
    for(uint32_t i=0;i<p->effect_count;i++){
        const uint8_t*r=row(p,S_EFFECT,i,12);if(rd(r)>RELIEF_EFFECT_ADD||rd(r+4)>=p->key_count)return pack_dbg(__LINE__);
    }
    for(uint32_t i=0;i<p->counts[S_BLOCK];i++){
        const uint8_t*r=row(p,S_BLOCK,i,16);if(!range(rd(r),rd(r+4),p->size)||!rd(r+8)||rd(r+8)>RELIEF_TEXT_BLOCK_MAX)return pack_dbg(__LINE__);
    }
    for(uint32_t i=0;i<p->frame_count;i++){
        const uint8_t*r=row(p,S_FRAME,i,24);relief_pack_frame(p,i,&f);
        if(rd(r)>RELIEF_FRAME_OP || (f.visual!=RELIEF_NONE&&f.visual>=p->counts[S_VISUAL])||!relief_pack_string(p,f.speaker))return pack_dbg(__LINE__);
        if(f.kind==RELIEF_FRAME_TEXT){const uint8_t*b=row(p,S_BLOCK,f.text_block,16);
            if(!b||rd(r+16)>=RELIEF_TEXT_MAX||!range(f.text_offset,rd(r+16)+1,rd(b+8)))return pack_dbg(__LINE__);
        }
    }
    for(uint32_t i=0;i<p->counts[S_VISUAL];i++){relief_visual_record_t v;relief_pack_visual(p,i,&v);if(!range(v.first_layer,v.layer_count,p->counts[S_LAYER])||v.layer_count>32)return pack_dbg(__LINE__);}
    for(uint32_t i=0;i<p->counts[S_LAYER];i++){relief_layer_record_t l;relief_pack_layer(p,i,&l);if(l.width>4096||l.height>4096||l.opacity>255)return pack_dbg(__LINE__);}
    for(uint32_t i=0;i<p->chapter_count;i++){relief_chapter_t c;relief_pack_chapter(p,i,&c);if((c.node!=RELIEF_NODE_NONE&&c.node>=p->node_count)||!relief_pack_string(p,c.title)||!relief_pack_string(p,c.preview))return pack_dbg(__LINE__);}
    for(uint32_t i=0;i<p->ending_count;i++){relief_ending_t en;relief_pack_ending(p,i,&en);if(en.key>=p->key_count||!relief_pack_string(p,en.name)||!relief_pack_string(p,en.description))return pack_dbg(__LINE__);}
    for(uint32_t i=0;i<p->counts[S_GALLERY];i++){relief_gallery_record_t g;relief_pack_gallery(p,i,&g);if(!relief_pack_string(p,g.name_str))return pack_dbg(__LINE__);}
    return true;
}
