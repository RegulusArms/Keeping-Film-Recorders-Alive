# scsilog — SCSI pass-through logger for Windows XP

[KFRA home](../README.md) · [Program guide](../lfrprint/README.md) · [Calibrating a new film](../lfrprint/CALIBRATION.md) · [Film testing plan](../lfrprint/FILM-TESTING-PLAN.md) · [Film tables](../lfrprint/lfc/README.md) · **SCSI logger** · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)

A small debugging aid: it records every SCSI command a Windows program sends to a device, with
the data that went each way, in a plain text file. Use it when a recorder does not answer, when
two programs behave differently on the same hardware, or when a bug report needs to show exactly
what went over the cable. `lfrprint` and `lfrgui` write the same format themselves with their
**trace** option, so the decoder below reads both.

## What it does

`scsilog.dll` is loaded into the program under test. It hooks the Windows calls that open a device
(`CreateFile`), send it a command (`DeviceIoControl`) and start helper processes, and appends a
line for each to `C:\scsilog.txt`. For SCSI pass-through requests (the standard
`IOCTL_SCSI_PASS_THROUGH` and `_DIRECT` codes) and for ASPI requests (`wnaspi32.dll`) it writes
the whole header (port, target, LUN, direction, length, timeout), the CDB and a hex dump of the
data sent or received. Nothing is altered: the program and the device behave exactly as before.
Child processes started by the program are logged too, into the same file, each line tagged with
its process id.

## Files

| File | What |
|------|------|
| `scsilog.c` | the hook DLL; built as `scsilog.dll` and, with `-DAPPINIT`, as the quieter `scsilog-appinit.dll` |
| `scsilog-run.c` | `scsilog-run.exe`: starts a program with the DLL loaded, attaches to a running one, or lists processes |
| `iotest.c` | a tiny self test that issues a fake pass-through and a fake ASPI request, to check the hook on a machine without the device |
| `decode_scsilog.py` | turns a log into one readable line per SCSI command (LFR protocol terms) with a histogram at the end |
| `Makefile` | `make` builds all four binaries into `build/` with mingw-w64 (`i686-w64-mingw32-gcc`) |

## Use

Copy `scsilog.dll` and `scsilog-run.exe` into one folder on the XP machine (they must sit side by
side). Then, in a command prompt:

    scsilog-run.exe "C:\path\program.exe" [arguments]   start the program with logging
    scsilog-run.exe -list                               show running processes (pid, name)
    scsilog-run.exe -attach NAME.exe [NAME2.exe | PID]  hook programs that are already running

`-attach` must print "scsilog.dll loaded" for each process. If it says "OpenProcess failed", log in
as Administrator. Programs that are single-instance (starting them again only wakes the running
copy) and programs that run under their own debugger need `-attach`; start them normally first.

Delete `C:\scsilog.txt` before a session if you want a clean file; it is appended to otherwise.
Environment variables, set in the same command prompt before `scsilog-run.exe`:

| Variable | Effect |
|----------|--------|
| `SCSILOG=D:\somewhere\log.txt` | write the log there instead of `C:\scsilog.txt` |
| `SCSILOG_MAX=512` | dump at most 512 bytes of each data transfer (small file, enough for the command flow, not for raster data; default 65536) |
| `SCSILOG_ASPIWAIT=60` | seconds to wait for an ASPI request to complete before giving up (default 1800) |

**Processes started by a service.** If the traffic comes from a process you cannot attach to (one
the print spooler or another service starts, often under a new pid each time), use the AppInit
mechanism: copy `scsilog-appinit.dll` to `C:\WINDOWS\`, set the registry value
`HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Windows\AppInit_DLLs` to
`C:\WINDOWS\scsilog-appinit.dll`, reboot, run the job, then clear the value, reboot and delete the
DLL. Every process on the machine loads the DLL while it is set, so use it briefly; this variant
logs only device opens and SCSI commands, nothing else.

## Reading the log

    [   12345 ms p1234] CreateFileA("\\.\SCSI2:", ...) -> h=...   the device's port opened
    [   12346 ms p1234] DeviceIoControl ... code=0x4d004         one pass-through command
      SPT before: Path=0 Target=4 ... DataIn=0 XferLen=N         header as sent
      CDB: 0a 00 00 LH LL CC                                     the SCSI command bytes
      DATA OUT (N bytes)                                         what was sent (writes)
      -> OK / FAIL GetLastError=N                                result
      SPT after:  ScsiStatus=00 ...                              header as returned
      DATA IN (N bytes)                                          what came back (reads)
      SENSE (N bytes)                                            sense data, if any

Lines with code 0x390008 are Windows' random-number generator and can be ignored. For an LFR
recorder the session begins with an INQUIRY that returns the identity string, followed by short
writes that set variables and short reads that answer them; the decoder names them all.

    python3 decode_scsilog.py C:\scsilog.txt            one line per command, histogram at the end
    python3 decode_scsilog.py log.txt --raw             also show the hex of every data transfer
    python3 decode_scsilog.py log.txt --max-lines 200   stop listing after 200 commands

A log of a full 4K frame is large (the raster data is dumped in full); `SCSILOG_MAX=512` keeps it
small when only the command flow matters. Logs can contain file names and paths from the machine;
look through one before posting it.

---

[KFRA home](../README.md) · [Program guide](../lfrprint/README.md) · [Calibrating a new film](../lfrprint/CALIBRATION.md) · [Film testing plan](../lfrprint/FILM-TESTING-PLAN.md) · [Film tables](../lfrprint/lfc/README.md) · **SCSI logger** · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)
