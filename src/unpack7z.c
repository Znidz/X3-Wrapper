/* Unpacks a .7z file into a folder, a piece at a time, so a 375 MB disc needs only a few MB of memory.
   Uses the 7-Zip decoder by Igor Pavlov (public domain), which android/build.sh downloads. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"
#include "LzmaDec.h"
#include "Lzma2Dec.h"

static const ISzAlloc A = { SzAlloc, SzFree };
static int wanted(const char *s) { const char *e = strrchr(s, '.'); if (!e) return 0; static const char *k[] = { ".bin", ".cue", ".chd", ".img", ".iso", ".pbp" }; for (int i = 0; i < 6; i++) if (!strcasecmp(e, k[i])) return 1; return 0; }
static void name_of(const CSzArEx *db, UInt32 i, char *out, int n)            /* the name without its folders; letters outside ASCII become _ */
{
    size_t len = SzArEx_GetFileNameUtf16(db, i, NULL); UInt16 *w = malloc(len * 2 + 2); SzArEx_GetFileNameUtf16(db, i, w); int k = 0; for (size_t q = 0; w[q]; q++) { if (w[q] == '/' || w[q] == '\\') { k = 0; continue; } if (k < n - 1) out[k++] = w[q] < 32 || w[q] > 126 || w[q] == '"' ? '_' : (char)w[q]; } out[k] = 0; free(w); if (out[0] == '.') out[0] = '_';
}
int unpack_7z(const char *file, const char *folder, volatile float *done)     /* 1 = something came out */
{
    CFileInStream in; CLookToRead2 look; CSzArEx db; int count = 0, bad = 0; if (InFile_Open(&in.file, file)) return 0;
    FileInStream_CreateVTable(&in); LookToRead2_CreateVTable(&look, False); look.buf = malloc(1 << 18); look.bufSize = 1 << 18; look.realStream = &in.vt; LookToRead2_INIT(&look)
    CrcGenerateTable(); SzArEx_Init(&db); if (SzArEx_Open(&db, &look.vt, &A, &A) != SZ_OK) { free(look.buf); File_Close(&in.file); return 0; }
    UInt64 all = 0, sofar = 0; for (UInt32 i = 0; i < db.NumFiles; i++) all += SzArEx_GetFileSize(&db, i);
    Byte *ib = malloc(1 << 18), *ob = malloc(1 << 20);
    for (UInt32 fo = 0; fo < db.db.NumFolders && !bad; fo++) {
        CSzFolder f; CSzData sd; const Byte *props = db.db.CodersData + db.db.FoCodersOffsets[fo]; sd.Data = props; sd.Size = db.db.FoCodersOffsets[fo + 1] - db.db.FoCodersOffsets[fo];
        if (SzGetNextFolderItem(&f, &sd) != SZ_OK || f.NumCoders != 1) { bad = 1; break; }              /* one plain packing method, as 7-Zip uses for disc images */
        const CSzCoderInfo *c = &f.Coders[0]; const int m = c->MethodID == 0x21 ? 2 : c->MethodID == 0x30101 ? 1 : c->MethodID == 0 ? 0 : -1; CLzmaDec l1; CLzma2Dec l2; LzmaDec_CONSTRUCT(&l1) Lzma2Dec_CONSTRUCT(&l2)
        if (m < 0 || (m == 1 && LzmaDec_Allocate(&l1, props + c->PropsOffset, (unsigned)c->PropsSize, &A)) || (m == 2 && Lzma2Dec_Allocate(&l2, props[c->PropsOffset], &A))) { bad = 1; break; } if (m == 1) LzmaDec_Init(&l1); if (m == 2) Lzma2Dec_Init(&l2);
        const UInt32 ps = db.db.FoStartPackStreamIndex[fo]; Int64 at = (Int64)(db.dataPos + db.db.PackPositions[ps]); UInt64 left = db.db.PackPositions[ps + 1] - db.db.PackPositions[ps]; File_Seek(&in.file, &at, SZ_SEEK_SET);
        size_t ip = 0, il = 0; UInt32 fi = db.FolderToFile[fo], last = db.FolderToFile[fo + 1]; FILE *o = 0; UInt64 need = 0; UInt32 crc = CRC_INIT_VAL, cur = fi; int open = 0;
        for (;;) {
            while (!open && fi < last) { cur = fi++; if (SzArEx_IsDir(&db, cur)) continue; need = SzArEx_GetFileSize(&db, cur); if (!need) continue; char n[200], p[500]; name_of(&db, cur, n, sizeof n); o = 0; if (wanted(n)) { snprintf(p, sizeof p, "%s/%s", folder, n); if (!(o = fopen(p, "wb"))) bad = 1; } crc = CRC_INIT_VAL; open = 1; }
            if (!open || bad) break;
            if (ip == il && left) { il = left < (1 << 18) ? (size_t)left : 1 << 18; ip = 0; if (File_Read(&in.file, ib, &il) || !il) { bad = 1; break; } left -= il; }
            SizeT on = need < (1 << 20) ? (SizeT)need : 1 << 20, sn = il - ip; ELzmaStatus st; SRes r = SZ_OK;
            if (m == 2) r = Lzma2Dec_DecodeToBuf(&l2, ob, &on, ib + ip, &sn, LZMA_FINISH_ANY, &st); else if (m == 1) r = LzmaDec_DecodeToBuf(&l1, ob, &on, ib + ip, &sn, LZMA_FINISH_ANY, &st); else { if (on > sn) on = sn; sn = on; memcpy(ob, ib + ip, on); }
            if (r != SZ_OK || (!on && !sn)) { bad = 1; break; } ip += sn; crc = CrcUpdate(crc, ob, on); if (o && fwrite(ob, 1, on, o) != on) { bad = 1; break; } need -= on; sofar += on; if (done && all) *done = (float)((double)sofar / all);
            if (!need) { open = 0; if (o) { if (fclose(o)) bad = 1; o = 0; count++; } if (SzBitWithVals_Check(&db.CRCs, cur) && CRC_GET_DIGEST(crc) != db.CRCs.Vals[cur]) bad = 1; }
        }
        if (o) fclose(o); LzmaDec_Free(&l1, &A); Lzma2Dec_Free(&l2, &A);
    }
    free(ib); free(ob); free(look.buf); SzArEx_Free(&db, &A); File_Close(&in.file); return count && !bad;
}
