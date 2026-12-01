#include "gal_pack.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(int argc,char **argv)
{
    if(argc==3){
        FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
        uint8_t*b=malloc(n);assert(b&&fread(b,1,n,f)==(size_t)n);fclose(f);
        static gal_pack_t real;char err[96];assert(gal_pack_load(&real,b,n,err,sizeof(err)));
        f=fopen(argv[2],"wb");assert(f);uint8_t scratch[128];
        for(unsigned t=0;t<real.audio_count;t++){
            gal_audio_t a=gal_pack_audio(&real,t);uint32_t pos=a.off;
            uint32_t header[5]={t,a.packets,a.samples,a.rate,a.pre_skip};fwrite(header,sizeof(header),1,f);
            for(unsigned i=0;i<a.packets;i++){
                gal_audio_packet_t p;assert(gal_pack_audio_packet(&real,&a,i,pos,scratch,sizeof(scratch),&p));
                fwrite(&p.len,2,1,f);fwrite(p.data,p.len,1,f);pos+=p.stored_len;
            }
            assert(pos==a.off+a.len);
        }
        fclose(f);free(b);puts("production audio packet dump: PASS");return 0;
    }
    assert(argc==1);
    gal_pack_t pk={0};
    const uint8_t compact_index[]={0x83,0x05};
    const uint8_t payload[]={0x11,0x22,0x33,0x44,0x55,0x66};
    pk.audio_compact=true;pk.audio_index=compact_index;pk.audio_index_len=sizeof(compact_index);
    pk.audio_packets=payload;pk.audio_packets_len=sizeof(payload);
    gal_audio_t a={.off=0,.len=6,.idx_off=0,.packets=2};
    uint8_t buf[128];gal_audio_packet_t out;
    assert(gal_pack_audio_packet(&pk,&a,0,0,buf,sizeof(buf),&out));
    assert(out.len==3&&out.stored_len==2&&!memcmp(out.data,(uint8_t[]){0xf8,0x11,0x22},3));
    assert(gal_pack_audio_packet(&pk,&a,1,2,buf,sizeof(buf),&out));
    assert(out.len==5&&out.stored_len==4&&!memcmp(out.data,(uint8_t[]){0x78,0x33,0x44,0x55,0x66},5));
    uint32_t len=0;assert(gal_pack_audio_offset(&pk,&a,1,&len)==2&&len==5);
    assert(!gal_pack_audio_packet(&pk,&a,2,2,buf,sizeof(buf),&out));
    assert(!gal_pack_audio_packet(&pk,&a,1,2,buf,4,&out));
    assert(!gal_pack_audio_packet(&pk,&a,1,3,buf,sizeof(buf),&out));
    pk.audio_index_len=1;assert(!gal_pack_audio_packet(&pk,&a,0,0,buf,sizeof(buf),&out));
    pk.audio_index_len=2;
    a.off=0xffffffffu;assert(!gal_pack_audio_packet(&pk,&a,0,0,buf,sizeof(buf),&out));a.off=0;
    const uint8_t invalid_index[]={0,1};pk.audio_index=invalid_index;
    assert(!gal_pack_audio_packet(&pk,&a,0,0,buf,sizeof(buf),&out));
    assert(!gal_pack_audio_packet(&pk,&a,1,0,buf,sizeof(buf),&out));
    const uint8_t legacy_index[]={2,0,4,0};pk.audio_compact=false;pk.audio_index=legacy_index;pk.audio_index_len=4;
    assert(gal_pack_audio_packet(&pk,&a,1,2,NULL,0,&out));
    assert(out.data==payload+2&&out.len==4&&out.stored_len==4);
    assert(gal_pack_audio_offset(&pk,&a,1,&len)==2&&len==4);
    puts("audio envelope v1/v2, exact bytes and bounds: PASS");return 0;
}
