// Host gate for the produced Re:LieF pack and the production VM.
#include "relief_pack.h"
#include "relief_vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); ++failures; } } while (0)

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *p = malloc((size_t)n);
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return p;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s relief_script.bin\n", argv[0]); return 2; }
    size_t size = 0;
    unsigned char *data = read_file(argv[1], &size);
    CHECK(data != NULL, "script pack readable");
    if (!data) return 1;

    relief_pack_t pack;
    CHECK(relief_pack_open(&pack, data, size), "pack validates (CRC/offsets/bounds)");
    CHECK(pack.node_count == 8, "seven story nodes + the 2_6 OP-entry node");
    CHECK(pack.frame_count == 1334, "1334 packed frames");
    CHECK(pack.chapter_count == 101, "91 source chapters + 10 memories");
    CHECK(pack.gallery_r18_groups > 0, "R18 gallery metadata present");
    CHECK(pack.gallery_groups > pack.gallery_r18_groups, "all-age gallery metadata present");
    CHECK(pack.key_count == 17, "source variable set");

    relief_vm_t vm;
    CHECK(relief_vm_init(&vm, &pack), "VM init");
    CHECK(relief_vm_start(&vm, RELIEF_NODE_NONE, false, true), "VM starts at graph initial");
    const relief_view_t *v = relief_vm_locate(&vm);
    CHECK(v && v->kind == RELIEF_VM_TEXT, "first view is text");
    relief_frame_t frame;
    CHECK(relief_vm_current_frame(&vm, &frame), "first frame");
    const char *text = relief_pack_text(&pack, &frame);
    CHECK(text && strcmp(text, "我现在是被告人。") == 0, "first source line exact");

    unsigned text_frames = 0, choices = 0, ops = 0;
    int saw_choice = 0;
    for (unsigned step = 0; step < 5000; ++step) {
        v = relief_vm_locate(&vm);
        CHECK(v != NULL, "locate");
        if (!v || v->kind == RELIEF_VM_ERROR) {
            fprintf(stderr, "VM error: %s at node %u index %u\n",
                    v && v->error ? v->error : "?", (unsigned)vm.state.node, (unsigned)vm.state.index);
            break;
        }
        if (v->kind == RELIEF_VM_END) break;
        if (v->kind == RELIEF_VM_CHOICE) {
            ++choices;
            CHECK(v->choice_count == 2, "1_2 offers two visible choices");
            relief_edge_t a, b;
            CHECK(relief_pack_edge(&pack, true, v->choices[0], &a), "choice 0 edge");
            CHECK(relief_pack_edge(&pack, true, v->choices[1], &b), "choice 1 edge");
            CHECK(strcmp(relief_pack_string(&pack, a.label), "赞成") == 0, "choice 0 is 赞成");
            CHECK(strcmp(relief_pack_string(&pack, b.label), "反对") == 0, "choice 1 is 反对");
            saw_choice = 1;
            relief_vm_choose(&vm, 0);
            continue;
        }
        if (v->kind == RELIEF_VM_OP) ++ops;
        if (v->kind == RELIEF_VM_TEXT) {
            CHECK(relief_vm_current_frame(&vm, &frame), "frame readable");
            const char *t = relief_pack_text(&pack, &frame);
            CHECK(t != NULL, "text readable");
            ++text_frames;
        }
        relief_vm_advance(&vm);
    }
    fprintf(stderr, "walk: text=%u choices=%u ops=%u node=%u index=%u kind=%d scope=%d\n",
            text_frames, choices, ops, (unsigned)vm.state.node, (unsigned)vm.state.index,
            (int)(relief_vm_locate(&vm)->kind), (int)relief_vm_locate(&vm)->scope_end);
    CHECK(saw_choice, "reached source choice naturally");
    CHECK(text_frames == 1159, "walked one complete branch of the near story path");
    CHECK(choices == 1, "one choice in near scope");
    CHECK(ops == 0, "no OP marker in the 1_0..1_3 natural path");
    v = relief_vm_locate(&vm);
    CHECK(v && v->kind == RELIEF_VM_END && v->scope_end, "clean development-scope end, not fake completion");

    // Source OP entry: 2_6_選択合流 index 171 is a kind=op frame. The chapter
    // list can jump to that source chapter; the production VM must expose it.
    const int op_node = relief_pack_find_node(&pack, "2_6_選択合流");
    CHECK(op_node >= 0, "OP-entry chapter node present");
    relief_vm_t op_vm;
    relief_vm_init(&op_vm, &pack);
    CHECK(relief_vm_start(&op_vm, (uint16_t)op_node, true, true), "OP-entry chapter starts");
    int op_seen = 0;
    for (int i = 0; i < 300; ++i) {
        const relief_view_t *ov = relief_vm_locate(&op_vm);
        if (!ov) break;
        if (ov->kind == RELIEF_VM_OP) { op_seen = 1; break; }
        if (ov->kind == RELIEF_VM_END) break;
        relief_vm_advance(&op_vm);
    }
    CHECK(op_seen, "source story OP frame reached from 2_6_選択合流");
    if (op_seen) {
        relief_vm_advance(&op_vm);
        const relief_view_t *after = relief_vm_locate(&op_vm);
        CHECK(after && after->kind == RELIEF_VM_END && after->scope_end,
              "after story OP, unpacked route target becomes scope end");
    }

    // Save/restore at a stable mid-point, with adult mode and page.
    relief_vm_t save_vm;
    relief_vm_init(&save_vm, &pack);
    relief_vm_start(&save_vm, RELIEF_NODE_NONE, false, false);
    for (int i = 0; i < 130; ++i) relief_vm_advance(&save_vm);
    unsigned char save[1024];
    size_t save_len = relief_vm_save_encode(&save_vm, 3, save, sizeof(save));
    CHECK(save_len > 0, "save encodes");
    uint16_t node = 0, page = 0; uint32_t index = 0; bool preview = false;
    CHECK(relief_vm_save_peek(&pack, save, save_len, &node, &index, &page, &preview), "save peeks");
    CHECK(page == 3, "save page round-trips");
    relief_vm_t load_vm;
    relief_vm_init(&load_vm, &pack);
    CHECK(relief_vm_save_decode(&load_vm, save, save_len, &page), "save decodes");
    CHECK(load_vm.state.node == save_vm.state.node && load_vm.state.index == save_vm.state.index,
          "save restores node/index");
    CHECK(load_vm.state.adult_mode == false, "save restores adult mode");
    unsigned char bad[1024];
    memcpy(bad, save, save_len);
    bad[20] ^= 0x80;
    CHECK(!relief_vm_save_decode(&load_vm, bad, save_len, &page), "corrupt save rejected");
    CHECK(!relief_vm_save_decode(&load_vm, save, save_len - 1, &page), "truncated save rejected");

    // A chapter outside the pack is retained as a disabled record.
    int disabled = 0;
    for (uint32_t i = 0; i < pack.chapter_count; ++i) {
        relief_chapter_t c;
        if (relief_pack_chapter(&pack, i, &c) && c.node == RELIEF_NODE_NONE) ++disabled;
    }
    CHECK(disabled > 0, "unpacked chapters retained as disabled GATE rows");

    free(data);
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("PASS relief pack/vm: %u frames, %u choice, %u disabled chapters, save %zu bytes\n",
           text_frames, choices, (unsigned)disabled, save_len);
    return 0;
}

