#pragma once
static void test_sprite_encode(uint8_t r[26], const gal_sprite_t *sp)
{
    const uint16_t fields[13] = {sp->src,sp->w,sp->h,(uint16_t)sp->left,(uint16_t)sp->top,
        (uint16_t)(sp->opacity | ((uint16_t)sp->patch << 8)),sp->patch_w,sp->patch_h,
        (uint16_t)sp->patch_left,(uint16_t)sp->patch_top,(uint16_t)sp->img_left,
        (uint16_t)sp->img_top,sp->face};
    for (int i=0;i<13;i++) { r[2*i]=(uint8_t)fields[i]; r[2*i+1]=(uint8_t)(fields[i]>>8); }
}
