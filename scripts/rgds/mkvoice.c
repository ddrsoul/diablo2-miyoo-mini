// Pack the loose Russian speech (PCM wavs) and cinematics (stored) into MPQs; speech gets Storm's wave (ADPCM) compression.
// usage: cd <data dir>; find data/local/sfx -type f | mkvoice OUT.mpq
#include <StormLib.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char** argv) {
    static char line[1024], name[1024];
    HANDLE mpq; int n = 0, plain = 0;
    if (argc < 2) return 2;
    remove(argv[1]);
    if (!SFileCreateArchive(argv[1], MPQ_CREATE_ARCHIVE_V1 | MPQ_CREATE_LISTFILE, 4096, &mpq)) { fprintf(stderr, "create %u\n", GetLastError()); return 1; }
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        strcpy(name, line);
        for (char* p = name; *p; ++p) if (*p == '/') *p = '\\';
        if (strstr(line, ".bik")) {   // cinematics: stored as they are
            if (!SFileAddFileEx(mpq, line, name, 0, 0, 0)) { fprintf(stderr, "%s: %u\n", line, GetLastError()); return 1; }
        } else if (!SFileAddWave(mpq, line, name, MPQ_FILE_COMPRESS, MPQ_WAVE_QUALITY_MEDIUM)) {
            // not a wave Storm understands: keep it as it is
            if (!SFileAddFileEx(mpq, line, name, MPQ_FILE_COMPRESS, MPQ_COMPRESSION_ZLIB, MPQ_COMPRESSION_ZLIB)) { fprintf(stderr, "%s: %u\n", line, GetLastError()); return 1; }
            ++plain;
        }
        ++n;
    }
    if (!SFileCloseArchive(mpq)) { fprintf(stderr, "close %u\n", GetLastError()); return 1; }
    printf("%d files, %d without adpcm\n", n, plain);
}
