#ifndef PSYZ_N64_H
#define PSYZ_N64_H

void N64_AudioPump(void);

#ifdef FF7_SPU_RSP
void Psyz_SpuRspInit(void);
unsigned Psyz_SpuRspQueue(short* out, int chunk);
int Psyz_SpuRspReady(unsigned ticket);
void Psyz_SpuRspWait(unsigned ticket);
#endif
void N64_CdInit(void);
int N64_CdSetDisc(int disc);
int N64_CdDisc(void);


// Game data files (n64_cd.c): sd:/ff7.dat or the ROM filesystem
const char* N64_DataPath(const char* path);
int N64_DataOpen(const char* path);
int N64_DataSeek(int fd, int off);
int N64_DataRead(void* dst, int len, int fd);
int N64_DataSize(int fd);
int N64_DataClose(int fd);
#endif
