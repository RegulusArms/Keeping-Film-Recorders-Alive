/* iotest.exe - tiny self test: opens a file and issues a bogus DeviceIoControl and a fake SPT buffer */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
  if (argc == 1) { STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi; char c[MAX_PATH+8]; GetModuleFileNameA(NULL, c, MAX_PATH); strcat(c, " child"); if (CreateProcessA(NULL, c, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { WaitForSingleObject(pi.hProcess, 5000); } }
  if (argc > 1 && strcmp(argv[1], "wait") == 0) Sleep(4000);
  HANDLE h = CreateFileA("C:\\iotest.tmp", GENERIC_READ|GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  unsigned char buf[0x2c + 16] = {0x2c,0, 0, 0,4,0, 6,0, 0, 16,0,0,0, 0xe8,3,0,0, 0x2c,0,0,0, 0,0,0,0, 0x12,0,0,0,0x10,0};
  DWORD ret = 0;
  BOOL ok = DeviceIoControl(h, 0x4D004, buf, sizeof buf, buf, sizeof buf, &ret, NULL);
  printf("ioctl -> %d err %lu\n", ok, GetLastError());
  { unsigned char w[182] = {0}; unsigned char data[16] = {0x28,0,0,0,1, 0,1, 0,2, 0,3, 0,4, 0,5, 0xff};
    unsigned char *srb = w + 0x68; srb[0] = 2; srb[3] = 0x10 | 0x40; srb[8] = 4; *(unsigned int *)(srb + 12) = sizeof data;
    *(unsigned char **)(srb + 16) = data; srb[20] = 14; srb[21] = 6; memcpy(srb + 48, "\x0a\x00\x00\x00\x10\x00", 6);
    w[4] = 182; w[8] = 1;
    ok = DeviceIoControl(h, 0x9090E080, w, sizeof w, w, sizeof w, &ret, NULL);
    printf("aspi ioctl -> %d err %lu\n", ok, GetLastError()); }
  CloseHandle(h); DeleteFileA("C:\\iotest.tmp");
  LoadLibraryA("version.dll");
  return 0;
}
