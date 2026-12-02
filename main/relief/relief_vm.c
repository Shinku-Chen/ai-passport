// Interpreter of the already-converted Watch graph, not the original PC VM.
#include "relief_vm.h"
#include "relief_crc32.h"
#include <limits.h>
#include <string.h>

static bool has(const uint8_t *bits,uint16_t key){return (bits[key/8]&(1u<<(key%8)))!=0;}
static void mark(uint8_t *bits,uint16_t key){bits[key/8]|=(uint8_t)(1u<<(key%8));}
static const relief_view_t *error(relief_vm_t*v,const char*s){memset(&v->view,0,sizeof(v->view));v->view.kind=RELIEF_VM_ERROR;v->view.error=s;return &v->view;}
static void remember(relief_vm_t*v){
    if(v->history_count==RELIEF_HISTORY_MAX){memmove(v->history,v->history+1,(RELIEF_HISTORY_MAX-1)*sizeof(v->history[0]));v->history_count--;}
    v->history[v->history_count++]=v->state;
}
int32_t relief_vm_condition_value(const relief_vm_t*v,uint16_t key){
    if(!v||!v->pack||key>=v->pack->key_count)return 0;
    if(key==v->pack->true_clear_key){
        const uint16_t h=v->pack->hinako_key,r=v->pack->ruka_key,m=v->pack->momo_key;
        return (h!=RELIEF_NODE_NONE&&r!=RELIEF_NODE_NONE&&m!=RELIEF_NODE_NONE&&
                v->state.progress[h]&&v->state.progress[r]&&v->state.progress[m])?1:0;
    }
    if(key==v->pack->adult_key)return v->state.adult_mode?1:0;
    return relief_pack_key_persistent(v->pack,key)?v->state.progress[key]:v->state.flag[key];
}
bool relief_vm_matches(const relief_vm_t*v,uint32_t first,uint32_t count){
    bool stack[64];unsigned depth=0;
    if(!v||!v->pack||first>v->pack->condition_count||count>v->pack->condition_count-first)return false;
    if(!count)return true;
    for(uint32_t i=0;i<count;i++){
        relief_condition_t c;if(!relief_pack_condition(v->pack,first+i,&c))return false;
        if(c.op==RELIEF_COND_AND){
            if(c.value<0||(unsigned)c.value>depth)return false;
            bool out=true;for(int32_t j=0;j<c.value;j++)out=stack[--depth]&&out;
            if(depth==64)return false;
            stack[depth++]=out;continue;
        }
        if(c.op==RELIEF_COND_NOT){
            if(!depth)return false;
            stack[depth-1]=!stack[depth-1];continue;
        }
        if(depth==64)return false;
        int32_t cur=relief_vm_condition_value(v,c.key);bool out;
        switch(c.op){
        case RELIEF_COND_TRUE:out=true;break;
        case RELIEF_COND_EQ:out=cur==c.value;break;case RELIEF_COND_NE:out=cur!=c.value;break;
        case RELIEF_COND_LT:out=cur<c.value;break;case RELIEF_COND_LE:out=cur<=c.value;break;
        case RELIEF_COND_GT:out=cur>c.value;break;case RELIEF_COND_GE:out=cur>=c.value;break;
        default:return false;
        }stack[depth++]=out;
    }return depth==1&&stack[0];
}
static bool apply(relief_vm_t*v,uint32_t first,uint32_t count){
    for(uint32_t i=0;i<count;i++){
        relief_effect_t ef;if(!relief_pack_effect(v->pack,first+i,&ef)||ef.key>=v->pack->key_count)return false;
        bool permanent=relief_pack_key_persistent(v->pack,ef.key);
        if(permanent&&v->state.preview)continue;
        int32_t *values=permanent?v->state.progress:v->state.flag;
        int64_t val=ef.value;if(ef.add)val+=values[ef.key];
        if(val<INT32_MIN||val>INT32_MAX)return false;
        values[ef.key]=(int32_t)val;mark(permanent?v->state.progress_set:v->state.flag_set,ef.key);
    }return true;
}
bool relief_vm_init(relief_vm_t*v,relief_pack_t*p){
    if(!v||!p||!p->data)return false;
    memset(v,0,sizeof(*v));v->pack=p;v->state.node=p->start;return true;
}
bool relief_vm_start(relief_vm_t*v,uint16_t node,bool preview,bool adult_mode){
    if(!v||!v->pack)return false;
    if(node==RELIEF_NODE_NONE)node=v->pack->start;
    if(node>=v->pack->node_count)return false;
    memset(v->state.flag,0,sizeof(v->state.flag));memset(v->state.flag_set,0,sizeof(v->state.flag_set));
    v->state.node=node;v->state.index=0;v->state.preview=preview;
    v->state.adult_mode=adult_mode;v->history_count=0;
    return relief_vm_locate(v)->kind!=RELIEF_VM_ERROR;
}
const relief_view_t *relief_vm_locate(relief_vm_t*v){
    if(!v||!v->pack)return NULL;
    for(unsigned step=0;step<500;step++){
        memset(&v->view,0,sizeof(v->view));v->view.node=v->state.node;v->view.index=v->state.index;
        if(v->state.node==RELIEF_NODE_NONE){v->view.kind=RELIEF_VM_END;return &v->view;}
        relief_node_t n;if(!relief_pack_node(v->pack,v->state.node,&n))return error(v,"missing node");
        if(v->state.index>n.frame_count)return error(v,"frame cursor out of bounds");
        if(v->state.index<n.frame_count){
            relief_frame_t f;v->view.frame=n.first_frame+v->state.index;
            if(!relief_pack_frame(v->pack,v->view.frame,&f))return error(v,"missing frame");
            v->view.kind=f.kind==RELIEF_FRAME_OP?RELIEF_VM_OP:RELIEF_VM_TEXT;return &v->view;
        }
        if(!apply(v,n.first_effect,n.effect_count))return error(v,"invalid effect");
        if(n.choice_count){
            v->view.kind=RELIEF_VM_CHOICE;
            if(v->pack->filter_choices)for(uint32_t i=0;i<n.choice_count;i++){
                relief_edge_t edge;if(!relief_pack_edge(v->pack,true,n.first_choice+i,&edge))return error(v,"missing choice");
                if(relief_vm_matches(v,edge.first_condition,edge.condition_count))v->view.choices[v->view.choice_count++]=n.first_choice+i;
            }
            // engine.js returns an empty visible set as-is; it does not invent
            // a fallback choice. A pack with zero visible choices is invalid.
            if(!v->view.choice_count)return error(v,"no visible choice");
            return &v->view;
        }
        bool found=false;for(uint32_t i=0;i<n.next_count;i++){
            relief_edge_t edge;if(!relief_pack_edge(v->pack,false,n.first_next+i,&edge))return error(v,"missing next");
            if(relief_vm_matches(v,edge.first_condition,edge.condition_count)){
                // Source next edges do not have effects; this rejects accidental
                // semantic expansion if a corrupted pack adds such an effect.
                if(edge.effect_count)return error(v,"unexpected next effect");
                if(edge.to!=RELIEF_NODE_NONE&&edge.to>=v->pack->node_count){
                    v->view.kind=RELIEF_VM_END;v->view.scope_end=true;return &v->view;
                }
                v->state.node=edge.to;v->state.index=0;found=true;break;
            }
        }if(!found)return error(v,"no matching next");
    }return error(v,"graph hop limit");
}
const relief_view_t *relief_vm_advance(relief_vm_t*v){
    const relief_view_t*p=relief_vm_locate(v);if(!p)return NULL;
    if(p->kind!=RELIEF_VM_TEXT&&p->kind!=RELIEF_VM_OP)return p;
    remember(v);v->state.index++;return relief_vm_locate(v);
}
const relief_view_t *relief_vm_choose(relief_vm_t*v,uint32_t index){
    const relief_view_t*p=relief_vm_locate(v);if(!p)return NULL;
    if(p->kind!=RELIEF_VM_CHOICE||index>=p->choice_count)return error(v,"invalid choice");
    relief_edge_t e;if(!relief_pack_edge(v->pack,true,p->choices[index],&e))return error(v,"missing selected edge");
    remember(v);if(!apply(v,e.first_effect,e.effect_count))return error(v,"invalid choice effect");
    if(e.to!=RELIEF_NODE_NONE&&e.to>=v->pack->node_count){
        memset(&v->view,0,sizeof(v->view));v->view.kind=RELIEF_VM_END;
        v->view.node=v->state.node;v->view.index=v->state.index;v->view.scope_end=true;
        return &v->view;
    }
    v->state.node=e.to;v->state.index=0;return relief_vm_locate(v);
}
const relief_view_t *relief_vm_previous(relief_vm_t*v){
    if(!v||!v->pack)return NULL;
    if(v->history_count)v->state=v->history[--v->history_count];
    return relief_vm_locate(v);
}
const relief_view_t *relief_vm_skip_chapter(relief_vm_t*v){
    const relief_view_t*p=relief_vm_locate(v);if(!p||p->kind!=RELIEF_VM_TEXT)return p;
    relief_node_t initial;if(!relief_pack_node(v->pack,v->state.node,&initial))return error(v,"missing chapter");
    remember(v);
    for(unsigned step=0;step<500;step++){
        relief_node_t n;if(!relief_pack_node(v->pack,v->state.node,&n))return error(v,"missing skip node");
        uint32_t to=n.frame_count;for(uint32_t i=v->state.index+1;i<n.frame_count;i++){
            relief_frame_t f;if(!relief_pack_frame(v->pack,n.first_frame+i,&f))return error(v,"invalid skip frame");
            if(f.kind==RELIEF_FRAME_OP){to=i;break;}
        }v->state.index=to;p=relief_vm_locate(v);
        if(p->kind!=RELIEF_VM_TEXT)return p;
        if(!relief_pack_node(v->pack,v->state.node,&n))return error(v,"missing chapter node");
        if(n.chapter!=initial.chapter)return p;
    }return error(v,"chapter hop limit");
}
bool relief_vm_current_frame(const relief_vm_t*v,relief_frame_t*out){
    return v&&(v->view.kind==RELIEF_VM_TEXT||v->view.kind==RELIEF_VM_OP)&&relief_pack_frame(v->pack,v->view.frame,out);
}

static uint32_t read32(const uint8_t*p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void write32(uint8_t*p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
#define SAVE_MAGIC 0x3253564eu
#define SAVE_VERSION 2u
#define PROGRESS_MAGIC 0x3150564eu
static bool record(const relief_pack_t*p,const uint8_t*d,size_t size,uint32_t magic,size_t expect){
    const uint32_t version = magic == SAVE_MAGIC ? SAVE_VERSION : 1u;
    return p&&d&&size==expect&&size>=28&&read32(d)==magic&&read32(d+4)==version&&
           read32(d+8)==p->episode&&read32(d+12)==p->identity&&read32(d+16)==size&&
           read32(d+size-4)==relief_crc32_bytes(d,size-4);
}
size_t relief_vm_save_encode(const relief_vm_t*v,uint16_t page,uint8_t*out,size_t cap){
    if(!v||!v->pack||!out)return 0;
    uint32_t keys=v->pack->key_count;size_t size=44+keys*8+32+4;if(cap<size)return 0;
    memset(out,0,size);write32(out,SAVE_MAGIC);write32(out+4,SAVE_VERSION);write32(out+8,v->pack->episode);write32(out+12,v->pack->identity);write32(out+16,(uint32_t)size);
    write32(out+20,v->state.node);write32(out+24,v->state.index);write32(out+28,page);write32(out+32,v->state.preview);write32(out+36,keys);write32(out+40,v->state.adult_mode);
    for(uint32_t i=0;i<keys;i++){write32(out+44+i*4,(uint32_t)v->state.flag[i]);write32(out+44+keys*4+i*4,(uint32_t)v->state.progress[i]);}
    memcpy(out+44+keys*8,v->state.flag_set,16);memcpy(out+60+keys*8,v->state.progress_set,16);write32(out+size-4,relief_crc32_bytes(out,size-4));return size;
}
bool relief_vm_save_peek(const relief_pack_t*p,const uint8_t*d,size_t size,uint16_t*node,uint32_t*index,uint16_t*page,bool*preview){
    if(!p||!record(p,d,size,SAVE_MAGIC,44+p->key_count*8+32+4)||read32(d+36)!=p->key_count||read32(d+28)>UINT16_MAX||read32(d+32)>1||read32(d+40)>1)return false;
    uint32_t n=read32(d+20),i=read32(d+24);relief_node_t nr;
    if(n!=RELIEF_NODE_NONE&&(!relief_pack_node(p,(uint16_t)n,&nr)||n>=p->node_count||i>nr.frame_count))return false;
    if(n==RELIEF_NODE_NONE&&i)return false;
    if(node)*node=(uint16_t)n;
    if(index)*index=i;
    if(page)*page=(uint16_t)read32(d+28);
    if(preview)*preview=read32(d+32)!=0;
    return true;
}
bool relief_vm_save_decode(relief_vm_t*v,const uint8_t*d,size_t size,uint16_t*page){
    uint16_t node,pg;uint32_t index;bool preview;
    if(!v||!relief_vm_save_peek(v->pack,d,size,&node,&index,&pg,&preview))return false;
    relief_state_t next;memset(&next,0,sizeof(next));next.node=node;next.index=index;next.preview=preview;
    next.adult_mode=read32(d+40)!=0;
    uint32_t keys=v->pack->key_count;
    for(uint32_t i=0;i<keys;i++){next.flag[i]=(int32_t)read32(d+44+i*4);next.progress[i]=(int32_t)read32(d+44+keys*4+i*4);}
    memcpy(next.flag_set,d+44+keys*8,16);memcpy(next.progress_set,d+60+keys*8,16);
    // A chapter preview restores its exact isolated snapshot. Normal play loads
    // the snapshot's local flags while keeping the newest permanent record.
    if(!preview)for(uint32_t i=0;i<keys;i++)if(has(v->state.progress_set,(uint16_t)i)){
        next.progress[i]=v->state.progress[i];mark(next.progress_set,(uint16_t)i);
    }
    v->state=next;v->history_count=0;if(page)*page=pg;
    // No locate here: index==count is a valid pending boundary, whose effects
    // execute only when the caller actually resumes the VM.
    memset(&v->view,0,sizeof(v->view));return true;
}
size_t relief_vm_progress_encode(const relief_vm_t*v,uint8_t*out,size_t cap){
    if(!v||!v->pack||!out)return 0;
    uint32_t keys=v->pack->key_count;size_t size=24+keys*4+16+4;if(cap<size)return 0;
    memset(out,0,size);write32(out,PROGRESS_MAGIC);write32(out+4,1);write32(out+8,v->pack->episode);write32(out+12,v->pack->identity);write32(out+16,(uint32_t)size);write32(out+20,keys);
    for(uint32_t i=0;i<keys;i++)write32(out+24+i*4,(uint32_t)v->state.progress[i]);
    memcpy(out+24+keys*4,v->state.progress_set,16);write32(out+size-4,relief_crc32_bytes(out,size-4));return size;
}
bool relief_vm_progress_decode(relief_vm_t*v,const uint8_t*d,size_t size){
    if(!v||!v->pack||!record(v->pack,d,size,PROGRESS_MAGIC,24+v->pack->key_count*4+16+4)||read32(d+20)!=v->pack->key_count)return false;
    for(uint32_t i=0;i<v->pack->key_count;i++)v->state.progress[i]=(int32_t)read32(d+24+i*4);
    memcpy(v->state.progress_set,d+24+v->pack->key_count*4,16);return true;
}
