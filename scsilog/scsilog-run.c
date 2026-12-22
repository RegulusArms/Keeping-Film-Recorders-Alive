/* scsilog-run.exe - load scsilog.dll into a program.
 *   scsilog-run.exe "C:\path\program.exe" [args]   start program with the DLL injected
 *   scsilog-run.exe -attach NAME.exe|PID [...]     inject into already running process(es)
 *   scsilog-run.exe -list                          list running processes (pid, name)
 * scsilog.dll must sit next to scsilog-run.exe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static char g_dll[MAX_PATH];

static int inject(HANDLE proc, DWORD pid) {
  SIZE_T len = strlen(g_dll) + 1;
  LPVOID mem = VirtualAllocEx(proc, NULL, len, MEM_COMMIT, PAGE_READWRITE);
  if (!mem || !WriteProcessMemory(proc, mem, g_dll, len, NULL)) { fprintf(stderr, "pid %lu: alloc/write failed %lu\n", pid, GetLastError()); return 0; }
  LPTHREAD_START_ROUTINE ll = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
  HANDLE th = CreateRemoteThread(proc, NULL, 0, ll, mem, 0, NULL);
  if (!th) { fprintf(stderr, "pid %lu: CreateRemoteThread failed %lu\n", pid, GetLastError()); return 0; }
  DWORD w = WaitForSingleObject(th, 15000);
  DWORD rc = 0; GetExitCodeThread(th, &rc); CloseHandle(th);
  if (w != WAIT_OBJECT_0) { printf("pid %lu: load thread still running after 15 s (process busy or deadlocked)\n", pid); return 0; }
  printf("pid %lu: scsilog.dll %s (LoadLibrary returned 0x%lx)\n", pid, rc ? "loaded" : "FAILED to load", rc);
  return rc != 0;
}

static void enable_debug_priv(void) {
  HANDLE tok; TOKEN_PRIVILEGES tp; LUID luid;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) return;
  if (LookupPrivilegeValueA(NULL, "SeDebugPrivilege", &luid)) {
    tp.PrivilegeCount = 1; tp.Privileges[0].Luid = luid; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL);
  }
  CloseHandle(tok);
}

static int for_each_process(int (*fn)(PROCESSENTRY32 *, void *), void *arg) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) { fprintf(stderr, "snapshot failed %lu\n", GetLastError()); return 0; }
  PROCESSENTRY32 pe; pe.dwSize = sizeof pe; int n = 0;
  if (Process32First(snap, &pe)) do { n += fn(&pe, arg); } while (Process32Next(snap, &pe));
  CloseHandle(snap); return n;
}
static int list_cb(PROCESSENTRY32 *pe, void *arg) { (void)arg; printf("%6lu  %s\n", pe->th32ProcessID, pe->szExeFile); return 1; }
static int attach_cb(PROCESSENTRY32 *pe, void *arg) {
  const char *want = (const char *)arg; DWORD pid = (DWORD)atol(want);
  if (pid ? pe->th32ProcessID != pid : _stricmp(pe->szExeFile, want) != 0) return 0;
  if (pe->th32ProcessID == GetCurrentProcessId()) return 0;
  HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pe->th32ProcessID);
  if (!proc) { fprintf(stderr, "pid %lu (%s): OpenProcess failed %lu\n", pe->th32ProcessID, pe->szExeFile, GetLastError()); return 0; }
  printf("attaching to pid %lu (%s)\n", pe->th32ProcessID, pe->szExeFile);
  int ok = inject(proc, pe->th32ProcessID); CloseHandle(proc); return ok;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: scsilog-run.exe program.exe [args]\n       scsilog-run.exe -attach NAME.exe|PID ...\n       scsilog-run.exe -list\n"); return 1; }
  GetModuleFileNameA(NULL, g_dll, sizeof g_dll);
  char *p = strrchr(g_dll, '\\'); if (p) p[1] = 0; strcat(g_dll, "scsilog.dll");
  enable_debug_priv();

  if (_stricmp(argv[1], "-list") == 0) { for_each_process(list_cb, NULL); return 0; }
  if (GetFileAttributesA(g_dll) == INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "scsilog.dll not found next to this exe\n"); return 1; }
  if (_stricmp(argv[1], "-attach") == 0) {
    int i, total = 0;
    for (i = 2; i < argc; i++) { int n = for_each_process(attach_cb, argv[i]); if (!n) printf("%s: no such running process (use -list)\n", argv[i]); total += n; }
    printf("%d process(es) hooked; log goes to C:\\scsilog.txt\n", total);
    return total ? 0 : 1;
  }

  char cmd[4096]; int i;
  snprintf(cmd, sizeof cmd, "\"%s\"", argv[1]);
  for (i = 2; i < argc; i++) { strncat(cmd, " ", sizeof cmd - strlen(cmd) - 1); strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 1); }
  char dir[MAX_PATH]; strncpy(dir, argv[1], sizeof dir - 1); dir[sizeof dir - 1] = 0;
  p = strrchr(dir, '\\'); if (p) *p = 0; else strcpy(dir, ".");

  STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
  if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, dir, &si, &pi)) {
    fprintf(stderr, "CreateProcess failed: %lu\n", GetLastError()); return 1;
  }
  inject(pi.hProcess, pi.dwProcessId);
  printf("started pid %lu; log goes to C:\\scsilog.txt\n", pi.dwProcessId);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  return 0;
}
