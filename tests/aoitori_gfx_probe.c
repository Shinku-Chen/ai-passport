// This TU includes the production implementation to test the MCU callback,
// without exporting test controls in firmware or copying the algorithm.
#include "../main/aoitori/aoitori_gfx.c"
#include <stdlib.h>
int aoi_test_geometry(void)
{
    unsigned failures = 0;
    unsigned seed = 7361;
    static uint8_t rgb[16 * 16 * 3], alpha[(320 * 180 + 1) / 2];
    for (unsigned test = 0; test < 200; ++test) {
        seed = seed * 1664525u + 1013904223u;
        const int sw = test == 0 ? 256 : 1 + (int)(seed % 320);
        seed = seed * 1664525u + 1013904223u;
        const int sh = test == 0 ? 144 : 1 + (int)(seed % 180);
        const int dw = test == 0 ? 320 : 1 + (int)((seed >> 8) % 500);
        const int dh = test == 0 ? 180 : 1 + (int)((seed >> 16) % 300);
        const int x0 = test == 0 ? 0 : (int)(seed % 161) - 80;
        const int y0 = test == 0 ? 0 : (int)((seed >> 6) % 101) - 50;
        const bool with_alpha = (test & 1) != 0;
        for (int p = 0; p < (sw * sh + 1) / 2; ++p) alpha[p] = (uint8_t)(p * 13);
        for (int p = 0; p < CW * CH; ++p) s_cache[p] = 0x39e7;
        s_blend = (blend_t){x0, y0, dw, dh, sw, sh, with_alpha ? alpha : NULL};
        for (int y = 0; y < sh; y += 16) for (int x = 0; x < sw; x += 16) {
            const int w = sw - x < 16 ? sw - x : 16;
            const int h = sh - y < 16 ? sh - y : 16;
            for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
                uint8_t *p = rgb + (j * w + i) * 3;
                p[0] = (uint8_t)((x + i) * 17); p[1] = (uint8_t)((y + j) * 19);
                p[2] = (uint8_t)((x + i + y + j) * 11);
            }
            JRECT r = {x, x + w - 1, y, y + h - 1};
            jpeg_output(NULL, rgb, &r);
        }
        for (int y = 0; y < CH; ++y) for (int x = 0; x < CW; ++x) {
            uint16_t expected = 0x39e7;
            if (x >= x0 && x < x0 + dw && y >= y0 && y < y0 + dh) {
                const unsigned sx = (unsigned)(x - x0) * sw / dw;
                const unsigned sy = (unsigned)(y - y0) * sh / dh;
                const unsigned b = (uint8_t)(sx * 17), g = (uint8_t)(sy * 19);
                const unsigned r = (uint8_t)((sx + sy) * 11);
                unsigned a = 255;
                if (with_alpha) { unsigned i = sy * sw + sx; a = ((i & 1) ? alpha[i/2] & 15 : alpha[i/2] >> 4) * 17; }
                unsigned rr = ((r >> 3) * a + ((expected >> 11) & 31) * (255-a) + 127) / 255;
                unsigned gg = ((g >> 2) * a + ((expected >> 5) & 63) * (255-a) + 127) / 255;
                unsigned bb = ((b >> 3) * a + (expected & 31) * (255-a) + 127) / 255;
                expected = (uint16_t)((rr << 11) | (gg << 5) | bb);
            }
            if (s_cache[y * CW + x] != expected) { ++failures; goto next; }
        }
        next:;
    }
    aoi_gfx_invalidate();
    printf("GEOMETRY 200 clipped/up/down/alpha cases: %u failures\n", failures);
    return failures;
}
void aoi_test_op_crc_reset(void) { memset(s_op_crc, 0, sizeof(s_op_crc)); }

// Independent source decoder: reconstruct a JPEG only on the host, decode
// MCUs without any placement/scaling, then apply a simple per-destination
// reference compositor. Production uses its bounded virtual stream instead.
static uint16_t oracle_source[320*320], oracle_canvas[320*180];
typedef struct { const uint8_t *data; size_t size,pos; } oracle_stream_t;
static size_t oracle_input(JDEC *jd,uint8_t *out,size_t size)
{
    oracle_stream_t *s=jd->device;
    if(size>s->size-s->pos)size=s->size-s->pos;
    if(out)memcpy(out,s->data+s->pos,size); s->pos+=size; return size;
}
static int oracle_output(JDEC *jd,void *bitmap,JRECT *r)
{
    const uint8_t *p=bitmap;
    for(unsigned y=r->top;y<=r->bottom;y++) for(unsigned x=r->left;x<=r->right;x++,p+=3)
        oracle_source[y*jd->width+x]=(uint16_t)(((p[2]&248u)<<8)|((p[1]&252u)<<3)|(p[0]>>3));
    return 1;
}
static bool oracle_decode(const aoi_pack_t *pk,uint16_t image)
{
    aoi_jpeg_ref_t ref; const aoi_image_t *im=aoi_pack_image(pk,image);
    if(!im||!aoi_pack_jpeg_ref(pk,im,&ref)||im->w*(unsigned)im->h>320*320)return false;
    size_t bytes=4+ref.pre_len+ref.sof_len+ref.dht_len+ref.sos_len+ref.entropy_len;
    uint8_t *jpeg=malloc(bytes); if(!jpeg)return false;
    size_t at=0; jpeg[at++]=255; jpeg[at++]=216;
    const seg_t parts[]={{ref.pre,ref.pre_len},{ref.sof,ref.sof_len},{ref.dht,ref.dht_len},
                         {ref.sos,ref.sos_len},{ref.entropy,ref.entropy_len}};
    for(unsigned i=0;i<5;i++){memcpy(jpeg+at,parts[i].ptr,parts[i].len);at+=parts[i].len;}
    jpeg[at++]=255; jpeg[at++]=217;
    oracle_stream_t stream={jpeg,at,0}; JDEC jd; uint8_t work[4096];
    bool ok=jd_prepare(&jd,oracle_input,work,sizeof(work),&stream)==JDR_OK;
    if(ok)ok=jd.width==im->w&&jd.height==im->h&&jd_decomp(&jd,oracle_output,0)==JDR_OK;
    free(jpeg); return ok;
}
static void oracle_place(const aoi_image_t *im,int x,int y,int w,int h,const uint8_t *alpha)
{
    for(int dy=0;dy<180;dy++) for(int dx=0;dx<320;dx++) {
        if(dx<x||dy<y||dx>=x+w||dy>=y+h)continue;
        unsigned sx=(unsigned)(dx-x)*im->w/w,sy=(unsigned)(dy-y)*im->h/h;
        uint16_t c=oracle_source[sy*im->w+sx],d=oracle_canvas[dy*320+dx];
        unsigned a=255;
        if(alpha) {unsigned p=sy*im->w+sx; a=((p&1)?alpha[p/2]&15:alpha[p/2]>>4)*17;}
        unsigned r=(((c>>11)&31)*a+((d>>11)&31)*(255-a)+127)/255;
        unsigned g=(((c>>5)&63)*a+((d>>5)&63)*(255-a)+127)/255;
        unsigned b=((c&31)*a+(d&31)*(255-a)+127)/255;
        oracle_canvas[dy*320+dx]=(uint16_t)((r<<11)|(g<<5)|b);
    }
}
static bool oracle_sprite(const aoi_pack_t *pk,uint16_t id,int x,int y,int w,int h)
{
    const aoi_image_t *im=aoi_pack_image(pk,id); if(!im||!oracle_decode(pk,id))return false;
    const uint8_t *alpha; uint32_t bytes;
    if(!aoi_pack_alpha(pk,im,&alpha,&bytes))return false;
    oracle_place(im,x,y,w,h,alpha); aoi_pack_scratch_release(pk,AOI_SCRATCH_READER); return true;
}
int aoi_test_corpus(aoi_pack_t *pk)
{
    char err[96];
    for(uint16_t i=0;i<pk->meta->image_count;i++) {
        if(!oracle_decode(pk,i))return 1;
        memset(oracle_canvas,0,sizeof(oracle_canvas));
        oracle_place(&pk->images[i],0,0,320,180,NULL);
        if(!aoi_gfx_show_image_at(pk,i,0,0,320,180,err,sizeof(err))||
            memcmp(oracle_canvas,s_cache,sizeof(s_cache))) {printf("JPEG mismatch image%u\n",i);return 1;}
    }
    for(uint16_t v=0;v<pk->meta->visual_count;v++) {
        uint16_t bg; uint8_t count;
        if(!aoi_pack_visual_record(pk,v,&bg,&count,NULL)||!oracle_decode(pk,bg))return 1;
        memset(oracle_canvas,0,sizeof(oracle_canvas)); oracle_place(&pk->images[bg],0,0,320,180,NULL);
        for(uint8_t k=0;k<count;k++) {
            aoi_visual_inst_t p; if(!aoi_pack_visual_inst(pk,v,k,&p))return 1;
            const aoi_sprite_visual_t *s=aoi_pack_sprite_visual(pk,p.visual); if(!s)return 1;
            if(s->body!=AOI_NONE16&&!s->full_replace&&!oracle_sprite(pk,s->body,p.x,p.y,p.w,p.h))return 1;
            if(s->face!=AOI_NONE16&&!oracle_sprite(pk,s->face,s->full_replace?p.x:p.x+s->fx,
                 s->full_replace?p.y:p.y+s->fy,s->full_replace?p.w:s->fw,s->full_replace?p.h:s->fh))return 1;
        }
        if(!aoi_gfx_show_visual(pk,v,err,sizeof(err))||memcmp(oracle_canvas,s_cache,sizeof(s_cache))) {
            printf("COMPOSITE mismatch visual%u\n",v); return 1;
        }
    }
    // Corruption is a cold-path failure: no stale image remains visible.
    uint8_t *bad=(uint8_t *)pk->image_data+pk->images[0].entropy_off; *bad^=1;
    aoi_gfx_invalidate(); bool rejected=!aoi_gfx_show_image(pk,0,err,sizeof(err)); *bad^=1;
    if(!rejected)return 1;
    for(unsigned i=0;i<320*180;i++)if(s_cache[i])return 1;
    memset(s_op_crc,0,sizeof(s_op_crc));
    bad=(uint8_t *)pk->op_data+pk->op_table[0].entropy_off; *bad^=1;
    rejected=!aoi_gfx_show_op(pk,0,err,sizeof(err)); *bad^=1;
    if(!rejected)return 1;
    for(unsigned i=0;i<320*180;i++)if(s_cache[i])return 1;
    printf("CORPUS %u JPEGs / %u composites vs independent source mapping: 0 mismatches; CRC clears PASS\n",
           (unsigned)pk->meta->image_count,(unsigned)pk->meta->visual_count);
    return 0;
}
