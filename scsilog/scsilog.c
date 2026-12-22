/* scsilog.dll - logs CreateFile / DeviceIoControl calls of the process it is loaded
 * into, with full dumps of SCSI pass-through requests (IOCTL 0x4D004 / 0x4D014).
 * Target: Windows XP, 32-bit. Build: i686-w64-mingw32-gcc -shared -O2 -s -o scsilog.dll scsilog.c
 * Log file: C:\scsilog.txt (override with env SCSILOG=path). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

#define IOCTL_SCSI_PASS_THROUGH        0x4D004
#define IOCTL_SCSI_PASS_THROUGH_DIRECT 0x4D014
static DWORD g_maxdump = 65536; /* bytes of DATA dumped per transfer; env SCSILOG_MAX overrides */

typedef struct {
  USHORT Length; UCHAR ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
  ULONG DataTransferLength, TimeOutValue, DataBufferOffset, SenseInfoOffset; UCHAR Cdb[16];
} SPT;   /* SCSI_PASS_THROUGH; for _DIRECT DataBufferOffset is a pointer */

static HANDLE g_log = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_cs;
static HMODULE g_self;
static DWORD g_t0;

typedef HANDLE (WINAPI *CreateFileA_t)(LPCSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE);
typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE);
typedef BOOL   (WINAPI *CloseHandle_t)(HANDLE);
typedef BOOL   (WINAPI *DeviceIoControl_t)(HANDLE,DWORD,LPVOID,DWORD,LPVOID,DWORD,LPDWORD,LPOVERLAPPED);
typedef HMODULE(WINAPI *LoadLibraryA_t)(LPCSTR);
typedef HMODULE(WINAPI *LoadLibraryW_t)(LPCWSTR);
typedef HMODULE(WINAPI *LoadLibraryExA_t)(LPCSTR,HANDLE,DWORD);
typedef HMODULE(WINAPI *LoadLibraryExW_t)(LPCWSTR,HANDLE,DWORD);
typedef BOOL   (WINAPI *CreateProcessA_t)(LPCSTR,LPSTR,LPSECURITY_ATTRIBUTES,LPSECURITY_ATTRIBUTES,BOOL,DWORD,LPVOID,LPCSTR,LPSTARTUPINFOA,LPPROCESS_INFORMATION);
typedef BOOL   (WINAPI *CreateProcessW_t)(LPCWSTR,LPWSTR,LPSECURITY_ATTRIBUTES,LPSECURITY_ATTRIBUTES,BOOL,DWORD,LPVOID,LPCWSTR,LPSTARTUPINFOW,LPPROCESS_INFORMATION);
typedef UINT   (WINAPI *WinExec_t)(LPCSTR,UINT);
#ifndef APPINIT
static WinExec_t         o_WinExec;
static CreateProcessA_t  o_CreateProcessA;
static CreateProcessW_t  o_CreateProcessW;
#endif

static CreateFileA_t     o_CreateFileA;
static CreateFileW_t     o_CreateFileW;
static CloseHandle_t     o_CloseHandle;
static DeviceIoControl_t o_DeviceIoControl;
static LoadLibraryA_t    o_LoadLibraryA;
static LoadLibraryW_t    o_LoadLibraryW;
static LoadLibraryExA_t  o_LoadLibraryExA;
static LoadLibraryExW_t  o_LoadLibraryExW;

static void logw(const char *s, int n) {
  if (g_log == INVALID_HANDLE_VALUE) return;
  DWORD w; WriteFile(g_log, s, n, &w, NULL);
}
static void logf_(const char *fmt, ...) {
  char buf[1024]; va_list ap; va_start(ap, fmt);
  int n = _vsnprintf(buf, sizeof buf - 1, fmt, ap); va_end(ap);
  if (n < 0) n = sizeof buf - 1;
  logw(buf, n);
}
static void stamp(void) { logf_("[%8lu ms p%lu] ", GetTickCount() - g_t0, GetCurrentProcessId()); }

static void hexdump(const char *title, const unsigned char *p, DWORD n) {
  DWORD i, lim = n > g_maxdump ? g_maxdump : n;
  if (!p) { logf_("  %s: <null>\n", title); return; }
  logf_("  %s (%lu bytes%s):\n", title, n, n > lim ? ", truncated" : "");
  char line[128];
  for (i = 0; i < lim; i += 16) {
    int k = 0; DWORD j;
    k += sprintf(line + k, "    %06lx ", i);
    for (j = 0; j < 16; j++) k += (i + j < lim) ? sprintf(line + k, "%02x ", p[i + j]) : sprintf(line + k, "   ");
    k += sprintf(line + k, " ");
    for (j = 0; j < 16 && i + j < lim; j++) { unsigned char c = p[i + j]; line[k++] = (c >= 32 && c < 127) ? c : '.'; }
    line[k++] = '\n';
    logw(line, k);
  }
}

static int is_bad_ptr(const void *p, DWORD n) { return IsBadReadPtr(p, n); }

static void dump_spt(const char *when, DWORD code, const void *buf, DWORD len, int after) {
  const SPT *s = (const SPT *)buf;
  if (!buf || len < 0x2c || is_bad_ptr(buf, 0x2c)) { logf_("  %s: buffer too small/invalid (%lu)\n", when, len); return; }
  logf_("  %s: Length=%u ScsiStatus=%02x Path=%u Target=%u Lun=%u CdbLen=%u SenseLen=%u DataIn=%u XferLen=%lu Timeout=%lu\n",
        when, s->Length, s->ScsiStatus, s->PathId, s->TargetId, s->Lun, s->CdbLength, s->SenseInfoLength, s->DataIn,
        s->DataTransferLength, s->TimeOutValue);
  {
    char cdb[64]; int k = 0, i; for (i = 0; i < 16 && i < s->CdbLength; i++) k += sprintf(cdb + k, "%02x ", s->Cdb[i]);
    logf_("  CDB: %s\n", cdb);
  }
  const unsigned char *data = NULL;
  if (code == IOCTL_SCSI_PASS_THROUGH_DIRECT) data = (const unsigned char *)s->DataBufferOffset;
  else if (s->DataBufferOffset && s->DataBufferOffset + s->DataTransferLength <= len) data = (const unsigned char *)buf + s->DataBufferOffset;
  /* DataIn: 0 = out (write, data valid before), 1 = in (read, data valid after), 2 = unspecified */
  if (s->DataTransferLength) {
    if ((s->DataIn == 0 && !after) || (s->DataIn == 1 && after) || s->DataIn == 2) {
      if (data && !is_bad_ptr(data, s->DataTransferLength)) hexdump(after ? "DATA IN" : "DATA OUT", data, s->DataTransferLength);
      else logf_("  data pointer invalid\n");
    }
  }
  if (after && s->SenseInfoLength && s->SenseInfoOffset + s->SenseInfoLength <= len)
    hexdump("SENSE", (const unsigned char *)buf + s->SenseInfoOffset, s->SenseInfoLength);
}


/* ---- Adaptec ASPI32 (wnaspi32.dll -> aspi32.sys) ----
 * IOCTL 0x9090E080, buffered, 182-byte wrapper; the SRB_ExecSCSICmd sits at offset 0x68 and its
 * SRB_BufPointer points into the caller's memory. The call returns ERROR_IO_PENDING and the
 * kernel writes the completed SRB back into the output buffer; we poll SRB_Status there. */
#define IOCTL_ASPI32 0x9090E080
#define ASPI_SRB_OFF 0x68
#define ASPI_SRB_MIN 64   /* fixed part of SRB_ExecSCSICmd up to and including the CDB */
#pragma pack(push,1)
typedef struct { BYTE Cmd, Status, HaId, Flags; DWORD Rsvd; BYTE Target, Lun; WORD Rsvd1; DWORD BufLen; BYTE *BufPtr;
  BYTE SenseLen, CDBLen, HaStat, TargStat; DWORD PostProc; BYTE Rsvd2[20]; BYTE CDB[16]; BYTE Sense[18]; } ASPI_SRB;
#pragma pack(pop)
static DWORD g_aspi_poll_ms = 1800000; /* give up polling after 30 min */

static BOOL aspi_ioctl(HANDLE h, DWORD code, LPVOID in, DWORD inlen, LPVOID out, DWORD outlen, LPDWORD ret, LPOVERLAPPED ov) {
  const ASPI_SRB *srb = (const ASPI_SRB *)((const BYTE *)in + ASPI_SRB_OFF);
  int exec = (srb->Cmd == 2);
  int dir_in = srb->Flags & 0x08, dir_out = srb->Flags & 0x10;
  EnterCriticalSection(&g_cs);
  stamp(); logf_("DeviceIoControl h=%p code=0x%lx in=%lu out=%lu (ASPI32 SRB cmd %u)\n", h, code, inlen, outlen, srb->Cmd);
  if (exec) {
    char cdb[64]; int k = 0, i; for (i = 0; i < 16 && i < srb->CDBLen; i++) k += sprintf(cdb + k, "%02x ", srb->CDB[i]);
    logf_("  SPT before: ASPI Ha=%u Flags=%02x Path=0 Target=%u Lun=%u CdbLen=%u SenseLen=%u DataIn=%d XferLen=%lu Timeout=0\n",
          srb->HaId, srb->Flags, srb->Target, srb->Lun, srb->CDBLen, srb->SenseLen, dir_in ? 1 : (dir_out ? 0 : 2), srb->BufLen);
    logf_("  CDB: %s\n", cdb);
    if (dir_out && srb->BufLen) {
      if (srb->BufPtr && !is_bad_ptr(srb->BufPtr, srb->BufLen)) hexdump("DATA OUT", srb->BufPtr, srb->BufLen);
      else logf_("  data pointer invalid\n");
    }
  }
  LeaveCriticalSection(&g_cs);

  DWORD dummy = 0; if (!ret) ret = &dummy;
  BOOL ok = o_DeviceIoControl(h, code, in, inlen, out, outlen, ret, ov);
  DWORD err = ok ? 0 : GetLastError();

  const BYTE *res = (const BYTE *)(out ? out : in);
  const volatile BYTE *status = res + ASPI_SRB_OFF + 1;
  const ASPI_SRB *rsrb = (const ASPI_SRB *)(res + ASPI_SRB_OFF);
  DWORD waited = 0;
  if (exec && !ok && err == ERROR_IO_PENDING && !is_bad_ptr(res, ASPI_SRB_OFF + ASPI_SRB_MIN)) {
    DWORD t0 = GetTickCount();
    while (*status == 0 && (waited = GetTickCount() - t0) < g_aspi_poll_ms) Sleep(1);
  }
  EnterCriticalSection(&g_cs);
  stamp(); logf_("  -> %s returned=%lu%s", ok ? "OK" : (err == ERROR_IO_PENDING ? "PENDING" : "FAIL"), *ret, (ok || err == ERROR_IO_PENDING) ? "" : " GetLastError=");
  if (!ok && err != ERROR_IO_PENDING) logf_("%lu", err);
  if (waited) logf_(" (completed after %lu ms)", waited);
  logf_("\n");
  if (exec && !is_bad_ptr(res, ASPI_SRB_OFF + ASPI_SRB_MIN)) {
    /* SRB_Status: 0 pending, 1 SS_COMP, 2 SS_ABORTED, 4 SS_ERR, 0x80+ ASPI errors. TargStat = SCSI status byte. */
    logf_("  SPT after: ASPI SrbStatus=%02x HaStat=%02x ScsiStatus=%02x Target=%u DataIn=%d XferLen=%lu\n",
          rsrb->Status, rsrb->HaStat, rsrb->TargStat, rsrb->Target, dir_in ? 1 : (dir_out ? 0 : 2), rsrb->BufLen);
    if (dir_in && srb->BufLen) {
      if (rsrb->Status == 0) logf_("  (still pending, DATA IN not available)\n");
      else if (srb->BufPtr && !is_bad_ptr(srb->BufPtr, srb->BufLen)) hexdump("DATA IN", srb->BufPtr, srb->BufLen);
      else logf_("  data pointer invalid\n");
    }
    if (rsrb->Status != 1 && rsrb->Status != 0 && rsrb->SenseLen) {
      DWORD avail = (out ? outlen : inlen) > ASPI_SRB_OFF + ASPI_SRB_MIN ? (out ? outlen : inlen) - ASPI_SRB_OFF - ASPI_SRB_MIN : 0;
      DWORD n = rsrb->SenseLen; if (n > avail) n = avail; if (n > 18) n = 18;
      if (n) hexdump("SENSE", rsrb->Sense, n);
    }
  }
  LeaveCriticalSection(&g_cs);
  SetLastError(err);
  return ok;
}

static BOOL WINAPI h_DeviceIoControl(HANDLE h, DWORD code, LPVOID in, DWORD inlen, LPVOID out, DWORD outlen, LPDWORD ret, LPOVERLAPPED ov) {
  int scsi = (code == IOCTL_SCSI_PASS_THROUGH || code == IOCTL_SCSI_PASS_THROUGH_DIRECT);
  if (code == IOCTL_ASPI32 && in && inlen >= ASPI_SRB_OFF + ASPI_SRB_MIN && !is_bad_ptr(in, ASPI_SRB_OFF + ASPI_SRB_MIN))
    return aspi_ioctl(h, code, in, inlen, out, outlen, ret, ov);
#ifdef APPINIT
  if (!scsi && (code >> 16) != 4) return o_DeviceIoControl(h, code, in, inlen, out, outlen, ret, ov); /* 4 = FILE_DEVICE_CONTROLLER (SCSI port) */
#endif
  EnterCriticalSection(&g_cs);
  stamp(); logf_("DeviceIoControl h=%p code=0x%lx in=%lu out=%lu\n", h, code, inlen, outlen);
  if (scsi) dump_spt("SPT before", code, in, inlen, 0);
  else if (in && inlen && inlen <= 4096 && !is_bad_ptr(in, inlen)) hexdump("IN", in, inlen);
  LeaveCriticalSection(&g_cs);

  DWORD dummy = 0; if (!ret) ret = &dummy;
  BOOL ok = o_DeviceIoControl(h, code, in, inlen, out, outlen, ret, ov);
  DWORD err = ok ? 0 : GetLastError();

  EnterCriticalSection(&g_cs);
  stamp(); logf_("  -> %s returned=%lu%s", ok ? "OK" : "FAIL", *ret, ok ? "" : " GetLastError=");
  if (!ok) logf_("%lu", err);
  logf_("\n");
  if (scsi) dump_spt("SPT after", code, out ? out : in, out ? outlen : inlen, 1);
  else if (out && *ret && *ret <= 4096 && !is_bad_ptr(out, *ret)) hexdump("OUT", out, *ret);
  LeaveCriticalSection(&g_cs);
  SetLastError(err);
  return ok;
}

static HANDLE WINAPI h_CreateFileA(LPCSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
  HANDLE h = o_CreateFileA(name, acc, share, sa, disp, flags, tmpl); DWORD err = GetLastError();
#ifdef APPINIT
  if (!name || strncmp(name, "\\\\.\\", 4) != 0) { SetLastError(err); return h; }
#endif
  EnterCriticalSection(&g_cs); stamp(); logf_("CreateFileA(\"%s\", access=0x%lx) -> h=%p%s\n", name ? name : "(null)", acc, h, h == INVALID_HANDLE_VALUE ? " FAILED" : ""); LeaveCriticalSection(&g_cs);
  SetLastError(err); return h;
}
static HANDLE WINAPI h_CreateFileW(LPCWSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
  HANDLE h = o_CreateFileW(name, acc, share, sa, disp, flags, tmpl); DWORD err = GetLastError();
#ifdef APPINIT
  if (!name || wcsncmp(name, L"\\\\.\\", 4) != 0) { SetLastError(err); return h; }
#endif
  EnterCriticalSection(&g_cs); stamp(); logf_("CreateFileW(\"%S\", access=0x%lx) -> h=%p%s\n", name ? name : L"(null)", acc, h, h == INVALID_HANDLE_VALUE ? " FAILED" : ""); LeaveCriticalSection(&g_cs);
  SetLastError(err); return h;
}
static BOOL WINAPI h_CloseHandle(HANDLE h) {
  BOOL ok = o_CloseHandle(h); DWORD err = GetLastError();
#ifndef APPINIT
  EnterCriticalSection(&g_cs); stamp(); logf_("CloseHandle(%p) -> %d\n", h, ok); LeaveCriticalSection(&g_cs);
#endif
  SetLastError(err); return ok;
}

static void hook_all_modules(void);
#ifdef APPINIT
#define LL_LOG(...) ((void)0)
#else
#define LL_LOG(...) do { EnterCriticalSection(&g_cs); stamp(); logf_(__VA_ARGS__); LeaveCriticalSection(&g_cs); } while (0)
#endif
static HMODULE WINAPI h_LoadLibraryA(LPCSTR n)                    { HMODULE m = o_LoadLibraryA(n);        DWORD e = GetLastError(); LL_LOG("LoadLibraryA(\"%s\") -> %p\n", n ? n : "(null)", m); hook_all_modules(); SetLastError(e); return m; }
static HMODULE WINAPI h_LoadLibraryW(LPCWSTR n)                   { HMODULE m = o_LoadLibraryW(n);        DWORD e = GetLastError(); LL_LOG("LoadLibraryW(\"%S\") -> %p\n", n ? n : L"(null)", m); hook_all_modules(); SetLastError(e); return m; }
static HMODULE WINAPI h_LoadLibraryExA(LPCSTR n, HANDLE f, DWORD fl){ HMODULE m = o_LoadLibraryExA(n, f, fl); DWORD e = GetLastError(); hook_all_modules(); SetLastError(e); return m; }
static HMODULE WINAPI h_LoadLibraryExW(LPCWSTR n, HANDLE f, DWORD fl){ HMODULE m = o_LoadLibraryExW(n, f, fl); DWORD e = GetLastError(); hook_all_modules(); SetLastError(e); return m; }

#ifndef APPINIT
/* Inject this DLL into a child process so helper processes are logged too. */
static void inject_child(HANDLE proc, DWORD pid) {
  char dll[MAX_PATH]; if (!GetModuleFileNameA(g_self, dll, sizeof dll)) return;
  SIZE_T len = strlen(dll) + 1;
  LPVOID mem = VirtualAllocEx(proc, NULL, len, MEM_COMMIT, PAGE_READWRITE);
  if (!mem || !WriteProcessMemory(proc, mem, dll, len, NULL)) return;
  HANDLE th = CreateRemoteThread(proc, NULL, 0, (LPTHREAD_START_ROUTINE)(void *)o_LoadLibraryA, mem, 0, NULL);
  if (th) { WaitForSingleObject(th, 10000); o_CloseHandle(th); }
  EnterCriticalSection(&g_cs); stamp(); logf_("injected into child pid %lu\n", pid); LeaveCriticalSection(&g_cs);
}
static BOOL WINAPI h_CreateProcessA(LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inh, DWORD flags, LPVOID env, LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi) {
  PROCESS_INFORMATION local; if (!pi) pi = &local;
  DWORD dbg = flags & (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS);
  BOOL ok = o_CreateProcessA(app, cmd, pa, ta, inh, dbg ? flags : (flags | CREATE_SUSPENDED), env, dir, si, pi); DWORD e = GetLastError();
  EnterCriticalSection(&g_cs); stamp(); logf_("CreateProcessA(app=\"%s\", cmd=\"%s\") -> %d pid %lu\n", app ? app : "(null)", cmd ? cmd : "(null)", ok, ok ? pi->dwProcessId : 0); LeaveCriticalSection(&g_cs);
  if (ok) { if (dbg) { EnterCriticalSection(&g_cs); stamp(); logf_("  child pid %lu runs under a debugger: NOT injected, use scsilog-run.exe -attach\n", pi->dwProcessId); LeaveCriticalSection(&g_cs); } else { inject_child(pi->hProcess, pi->dwProcessId); if (!(flags & CREATE_SUSPENDED)) ResumeThread(pi->hThread); } if (pi == &local) { o_CloseHandle(pi->hThread); o_CloseHandle(pi->hProcess); } }
  SetLastError(e); return ok;
}
static BOOL WINAPI h_CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inh, DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi) {
  PROCESS_INFORMATION local; if (!pi) pi = &local;
  DWORD dbg = flags & (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS);
  BOOL ok = o_CreateProcessW(app, cmd, pa, ta, inh, dbg ? flags : (flags | CREATE_SUSPENDED), env, dir, si, pi); DWORD e = GetLastError();
  EnterCriticalSection(&g_cs); stamp(); logf_("CreateProcessW(app=\"%S\", cmd=\"%S\") -> %d pid %lu\n", app ? app : L"(null)", cmd ? cmd : L"(null)", ok, ok ? pi->dwProcessId : 0); LeaveCriticalSection(&g_cs);
  if (ok) { if (dbg) { EnterCriticalSection(&g_cs); stamp(); logf_("  child pid %lu runs under a debugger: NOT injected, use scsilog-run.exe -attach\n", pi->dwProcessId); LeaveCriticalSection(&g_cs); } else { inject_child(pi->hProcess, pi->dwProcessId); if (!(flags & CREATE_SUSPENDED)) ResumeThread(pi->hThread); } if (pi == &local) { o_CloseHandle(pi->hThread); o_CloseHandle(pi->hProcess); } }
  SetLastError(e); return ok;
}

static UINT WINAPI h_WinExec(LPCSTR cmd, UINT show) {
  /* WinExec = CreateProcessA without a handle; do it ourselves so the child gets injected */
  STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = (WORD)show;
  char buf[2048]; strncpy(buf, cmd ? cmd : "", sizeof buf - 1); buf[sizeof buf - 1] = 0;
  BOOL ok = o_CreateProcessA(NULL, buf, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi); DWORD e = GetLastError();
  EnterCriticalSection(&g_cs); stamp(); logf_("WinExec(\"%s\") -> %d pid %lu\n", cmd ? cmd : "(null)", ok, ok ? pi.dwProcessId : 0); LeaveCriticalSection(&g_cs);
  if (!ok) { SetLastError(e); return e == ERROR_FILE_NOT_FOUND ? 2 : (e == ERROR_PATH_NOT_FOUND ? 3 : (e == ERROR_BAD_FORMAT ? 11 : 0)); }
  inject_child(pi.hProcess, pi.dwProcessId); ResumeThread(pi.hThread); o_CloseHandle(pi.hThread); o_CloseHandle(pi.hProcess);
  return 33;
}

#endif

struct hook { const char *name; void *orig; void *repl; };
static struct hook g_hooks[] = {
  { "DeviceIoControl", NULL, (void*)h_DeviceIoControl },
  { "CreateFileA",     NULL, (void*)h_CreateFileA },
  { "CreateFileW",     NULL, (void*)h_CreateFileW },
  { "CloseHandle",     NULL, (void*)h_CloseHandle },
  { "LoadLibraryA",    NULL, (void*)h_LoadLibraryA },
  { "LoadLibraryW",    NULL, (void*)h_LoadLibraryW },
  { "LoadLibraryExA",  NULL, (void*)h_LoadLibraryExA },
  { "LoadLibraryExW",  NULL, (void*)h_LoadLibraryExW },
#ifndef APPINIT
  { "CreateProcessA",  NULL, (void*)h_CreateProcessA },
  { "CreateProcessW",  NULL, (void*)h_CreateProcessW },
  { "WinExec",         NULL, (void*)h_WinExec },
#endif
};
#define NHOOKS (sizeof g_hooks / sizeof g_hooks[0])

/* Patch the import address table of one module. */
static void hook_module(HMODULE mod) {
  if (mod == g_self) return;
  const unsigned char *base = (const unsigned char *)mod;
  if (is_bad_ptr(base, 0x40)) return;
  const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
  const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
  if (is_bad_ptr(nt, sizeof *nt) || nt->Signature != IMAGE_NT_SIGNATURE) return;
  const IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir->VirtualAddress || !dir->Size) return;
  const IMAGE_IMPORT_DESCRIPTOR *imp = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress);
  for (; !is_bad_ptr(imp, sizeof *imp) && imp->Name; imp++) {
    const char *dll = (const char *)(base + imp->Name);
    if (is_bad_ptr(dll, 12) || _strnicmp(dll, "kernel32.dll", 12) != 0) continue;
    const IMAGE_THUNK_DATA *names = (const IMAGE_THUNK_DATA *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
    IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
    for (; !is_bad_ptr(names, sizeof *names) && names->u1.AddressOfData; names++, addrs++) {
      unsigned i;
      for (i = 0; i < NHOOKS; i++) {
        void *target = NULL;
        if (imp->OriginalFirstThunk) {
          if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
          const IMAGE_IMPORT_BY_NAME *ibn = (const IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
          if (is_bad_ptr(ibn, 2) || strcmp((const char *)ibn->Name, g_hooks[i].name) != 0) continue;
          target = g_hooks[i].repl;
        } else {
          if ((void *)addrs->u1.Function != g_hooks[i].orig) continue;
          target = g_hooks[i].repl;
        }
        if ((void *)addrs->u1.Function == target) break;
        DWORD old;
        if (VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) {
          addrs->u1.Function = (DWORD_PTR)target;
          VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
        }
        break;
      }
    }
  }
}

static void hook_all_modules(void) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
  if (snap == INVALID_HANDLE_VALUE) return;
  MODULEENTRY32 me; me.dwSize = sizeof me;
  if (Module32First(snap, &me)) do { hook_module(me.hModule); } while (Module32Next(snap, &me));
  o_CloseHandle(snap);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_self = inst;
    DisableThreadLibraryCalls(inst);
    InitializeCriticalSection(&g_cs);
    g_t0 = GetTickCount();
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    unsigned i; for (i = 0; i < NHOOKS; i++) g_hooks[i].orig = (void *)GetProcAddress(k32, g_hooks[i].name);
    o_DeviceIoControl = (DeviceIoControl_t)g_hooks[0].orig; o_CreateFileA = (CreateFileA_t)g_hooks[1].orig;
    o_CreateFileW = (CreateFileW_t)g_hooks[2].orig; o_CloseHandle = (CloseHandle_t)g_hooks[3].orig;
    o_LoadLibraryA = (LoadLibraryA_t)g_hooks[4].orig; o_LoadLibraryW = (LoadLibraryW_t)g_hooks[5].orig;
    o_LoadLibraryExA = (LoadLibraryExA_t)g_hooks[6].orig; o_LoadLibraryExW = (LoadLibraryExW_t)g_hooks[7].orig;
#ifndef APPINIT
    o_CreateProcessA = (CreateProcessA_t)g_hooks[8].orig; o_CreateProcessW = (CreateProcessW_t)g_hooks[9].orig;
    o_WinExec = (WinExec_t)g_hooks[10].orig;
#endif
    { char v[32]; if (GetEnvironmentVariableA("SCSILOG_MAX", v, sizeof v)) g_maxdump = (DWORD)atol(v);
      if (GetEnvironmentVariableA("SCSILOG_ASPIWAIT", v, sizeof v)) g_aspi_poll_ms = (DWORD)atol(v) * 1000; }
    /* log file: %SCSILOG%, else C:\scsilog.txt, else scsilog.txt next to this DLL, else %TEMP%\scsilog.txt */
    char path[MAX_PATH]; DWORD n = GetEnvironmentVariableA("SCSILOG", path, sizeof path);
    if (n && n < sizeof path) g_log = o_CreateFileA(path, FILE_APPEND_DATA | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_log == INVALID_HANDLE_VALUE) g_log = o_CreateFileA("C:\\scsilog.txt", FILE_APPEND_DATA | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_log == INVALID_HANDLE_VALUE && GetModuleFileNameA(inst, path, sizeof path)) {
      char *bs = strrchr(path, '\\'); if (bs) { strcpy(bs + 1, "scsilog.txt"); g_log = o_CreateFileA(path, FILE_APPEND_DATA | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); }
    }
    if (g_log == INVALID_HANDLE_VALUE && GetTempPathA(sizeof path, path)) {
      strncat(path, "scsilog.txt", sizeof path - strlen(path) - 1);
      g_log = o_CreateFileA(path, FILE_APPEND_DATA | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (g_log != INVALID_HANDLE_VALUE) SetFilePointer(g_log, 0, NULL, FILE_END);
#ifndef APPINIT
    else MessageBoxA(NULL, "scsilog.dll: could not open any log file (C:\\scsilog.txt, next to the DLL, %TEMP%).", "scsilog", MB_OK | MB_ICONERROR);
#endif
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, sizeof exe);
    stamp(); logf_("=== scsilog attached to %s (pid %lu) ===\n", exe, GetCurrentProcessId());
    hook_all_modules();
  } else if (reason == DLL_PROCESS_DETACH) {
    if (g_log != INVALID_HANDLE_VALUE) { stamp(); logf_("=== scsilog detached ===\n"); o_CloseHandle(g_log); }
  }
  return TRUE;
}
